#include "purple/purple_control_send.h"

#include "api/api_text_entities.h"
#include "apiwrap.h"
#include "base/random.h"
#include "crl/crl_on_main.h"
#include "core/application.h"
#include "data/data_chat_participant_status.h"
#include "data/data_peer.h"
#include "data/data_session.h"
#include "data/data_user.h"
#include "history/history.h"
#include "history/history_item_helpers.h"
#include "main/main_account.h"
#include "main/main_domain.h"
#include "main/main_session.h"
#include "storage/file_upload.h"
#include "storage/localimageloader.h"
#include "styles/style_widgets.h"
#include "ui/text/text_html_tags.h"
#include "ui/chat/attach/attach_prepare.h"
#include "ui/item_text_options.h"
#include "ui/text/text_options.h"
#include "ui/widgets/fields/input_field.h"
#include <QtCore/QCoreApplication>
#include <QtCore/QPointer>
#include <QtCore/QTimer>
#include <deque>

namespace Purple {
namespace {

constexpr auto kAlbumLimit = 10;
constexpr auto kConcurrentSends = 4;
constexpr auto kCaptionFallback = u"This message is too long, so it has been sent as a text file.";
int ActiveSends = 0;

using PreparedFiles = std::vector<std::shared_ptr<FilePrepareResult>>;

class PrepareSendFiles final : public Task {
public:
	PrepareSendFiles(
		std::vector<FileLoadTask::Args> files,
		qint64 limit,
		Fn<void(PreparedFiles, ControlResult)> done);
	void process() override;
	void finish() override;

private:
	QStringList _paths;
	std::vector<std::unique_ptr<FileLoadTask>> _tasks;
	qint64 _limit = 0;
	Fn<void(PreparedFiles, ControlResult)> _done;
	PreparedFiles _files;
	ControlResult _error;
};

PrepareSendFiles::PrepareSendFiles(
	std::vector<FileLoadTask::Args> files,
	qint64 limit,
	Fn<void(PreparedFiles, ControlResult)> done)
: _limit(limit)
, _done(std::move(done)) {
	for (auto &file : files) {
		_paths.push_back(file.filepath);
		_tasks.push_back(std::make_unique<FileLoadTask>(std::move(file)));
	}
}

void PrepareSendFiles::process() {
	for (const auto &path : _paths) {
		if (!path.isEmpty()) {
			_error = CheckControlSendFile(path, _limit);
			if (!_error.code.isEmpty()) {
				return;
			}
		}
	}
	for (const auto &task : _tasks) {
		task->process({ .generateGoodThumbnail = false, .allowVideoTranscode = false });
		const auto &file = task->peekResult();
		if (!file || file->filesize <= 0 || file->filesize > _limit) {
			_error = ControlError(u"invalid-file"_q, u"Could not prepare an attachment."_q);
			return;
		}
		_files.push_back(file);
	}
}

void PrepareSendFiles::finish() {
	_done(std::move(_files), std::move(_error));
}

TaskQueue &SendFileQueue() {
	static auto queue = QPointer<TaskQueue>();
	if (!queue) {
		queue = new TaskQueue(5000);
		queue->setParent(QCoreApplication::instance());
	}
	return *queue;
}

TextWithEntities SliceText(const TextWithEntities &text, const ControlTextPart &part) {
	auto result = TextWithEntities{ part.text(text.text) };
	for (const auto &entity : text.entities) {
		const auto from = std::max(qsizetype(entity.offset()), part.offset);
		const auto to = std::min(qsizetype(entity.offset() + entity.length()), part.offset + part.length);
		if (from < to) {
			result.entities.push_back(EntityInText(
				entity.type(), int(from - part.offset + part.prefix.size()), int(to - from), entity.data()));
		}
	}
	return result;
}

QString FallbackFilename(ControlParseMode mode) {
	switch (mode) {
	case ControlParseMode::Markdown:
	case ControlParseMode::Rich: return u"message.md"_q;
	case ControlParseMode::Html: return u"message.html"_q;
	case ControlParseMode::Plain: return u"message.txt"_q;
	}
	return u"message.txt"_q;
}

std::vector<MsgId> AcknowledgedIds(
		const MTPUpdates &updates,
		const std::vector<uint64> &randomIds) {
	auto result = std::vector<MsgId>(randomIds.size());
	const auto inspect = [&](const auto &all) {
		for (const auto &update : all.vupdates().v) {
			if (update.type() == mtpc_updateMessageID) {
				const auto &data = update.c_updateMessageID();
				const auto i = std::find(randomIds.begin(), randomIds.end(), data.vrandom_id().v);
				if (i != randomIds.end()) {
					result[i - randomIds.begin()] = MsgId(data.vid().v);
				}
			}
		}
	};
	updates.match([&](const MTPDupdates &data) {
		inspect(data);
	}, [&](const MTPDupdatesCombined &data) {
		inspect(data);
	}, [&](const MTPDupdateShortSentMessage &data) {
		if (result.size() == 1) {
			result.front() = MsgId(data.vid().v);
		}
	}, [](const auto &) {});
	return result;
}

MTPInputReplyTo ReplyTo(MsgId id) {
	return id ? MTPInputReplyTo(MTP_inputReplyToMessage(
		MTP_flags(0), MTP_int(id.bare), MTPint(), MTPInputPeer(), MTPstring(),
		MTPVector<MTPMessageEntity>(), MTPint(), MTPInputPeer(), MTPint(),
		MTPbytes(), MTPVector<MTPRichText>()))
		: MTPInputReplyTo();
}

MTPInputMedia UploadedMedia(
		const FilePrepareResult &file,
		const Api::RemoteFileInfo &info) {
	if (file.type == SendMediaType::Photo) {
		return MTP_inputMediaUploadedPhoto(
			MTP_flags(0), info.file, MTPVector<MTPInputDocument>(), MTPint(), MTPInputDocument());
	}
	using Flag = MTPDinputMediaUploadedDocument::Flag;
	const auto flags = (info.thumb ? Flag::f_thumb : Flag())
		| (file.forceFile ? Flag::f_force_file : Flag());
	return MTP_inputMediaUploadedDocument(
		MTP_flags(flags),
		info.file,
		info.thumb.value_or(MTPInputFile()),
		MTP_string(file.filemime),
		file.document.c_document().vattributes(),
		MTPVector<MTPInputDocument>(),
		MTPInputPhoto(),
		MTPint(),
		MTPint());
}

MTPInputMedia AlbumMedia(const MTPMessageMedia &result) {
	if (result.type() == mtpc_messageMediaPhoto) {
		const auto photo = result.c_messageMediaPhoto().vphoto();
		if (photo && photo->type() == mtpc_photo) {
			const auto &data = photo->c_photo();
			return MTP_inputMediaPhoto(
				MTP_flags(0),
				MTP_inputPhoto(data.vid(), data.vaccess_hash(), data.vfile_reference()),
				MTPint(),
				MTPInputDocument());
		}
	} else if (result.type() == mtpc_messageMediaDocument) {
		const auto document = result.c_messageMediaDocument().vdocument();
		if (document && document->type() == mtpc_document) {
			const auto &data = document->c_document();
			return MTP_inputMediaDocument(
				MTP_flags(0),
				MTP_inputDocument(data.vid(), data.vaccess_hash(), data.vfile_reference()),
				MTPInputPhoto(),
				MTPint(),
				MTPint(),
				MTPstring());
		}
	}
	return MTP_inputMediaEmpty();
}

ChatRestriction MediaKind(const FilePrepareResult &file) {
	if (file.type == SendMediaType::Photo) {
		return ChatRestriction::SendPhotos;
	}
	if (!file.forceFile) {
		for (const auto &attribute : file.document.c_document().vattributes().v) {
			if (attribute.type() == mtpc_documentAttributeAnimated) {
				return ChatRestriction::SendGifs;
			} else if (attribute.type() == mtpc_documentAttributeVideo) {
				return ChatRestriction::SendVideos;
			} else if (attribute.type() == mtpc_documentAttributeAudio) {
				return ChatRestriction::SendMusic;
			}
		}
	}
	return ChatRestriction::SendFiles;
}

bool CanGroup(const FilePrepareResult &a, const FilePrepareResult &b) {
	const auto first = MediaKind(a);
	const auto next = MediaKind(b);
	const auto visual = [](ChatRestriction kind) {
		return kind == ChatRestriction::SendPhotos || kind == ChatRestriction::SendVideos;
	};
	return (visual(first) && visual(next))
		|| (first == next && (first == ChatRestriction::SendFiles || first == ChatRestriction::SendMusic));
}

class SendOperation final : public QObject {
public:
	SendOperation(
		not_null<Main::Session*> session,
		ControlSendArgs args,
		const ControlRequest &request,
		quint64 generation,
		std::function<ControlPolicy()> policy,
		ControlReply reply);
	~SendOperation();
	void start();

private:
	void resolved(PeerData *peer);
	[[nodiscard]] PeerData *peer() const;
	[[nodiscard]] bool authorized();
	[[nodiscard]] bool sendSilent() const;
	void plan();
	void prepareFiles(bool fallback, bool includePaths);
	void watchUploads();
	void sendNext();
	void sendText();
	void retryRich(const MTP::Error &error);
	void uploadNext();
	void uploaded(const Storage::UploadedMedia &data);
	void sendMedia();
	void acknowledge(const MTPUpdates &updates, std::vector<uint64> randomIds, bool text);
	void failed(const MTP::Error &error);
	void finish(ControlResult result);

	base::weak_ptr<Main::Session> _session;
	ControlSendArgs _args;
	std::function<bool()> _active;
	quint64 _generation = 0;
	std::function<ControlPolicy()> _policy;
	ControlReply _reply;
	PeerId _peerId = 0;
	std::optional<ControlSendTarget> _target;
	TaskId _preparing = kEmptyTaskId;
	FullMsgId _uploading;
	QTimer _watch{ this };
	rpl::lifetime _lifetime;
	PreparedFiles _files;
	TextWithEntities _caption;
	std::deque<TextWithEntities> _texts;
	std::vector<MTPInputMedia> _media;
	QJsonArray _ids;
	std::size_t _file = 0;
	MsgId _replyTo = 0;
	int _textSent = 0;
	bool _fallback = false;
	bool _finished = false;
};

SendOperation::SendOperation(
	not_null<Main::Session*> session,
	ControlSendArgs args,
	const ControlRequest &request,
	quint64 generation,
	std::function<ControlPolicy()> policy,
	ControlReply reply)
: QObject(QCoreApplication::instance())
, _session(base::make_weak(session))
, _args(std::move(args))
, _active(request.active)
, _generation(generation)
, _policy(std::move(policy))
, _reply(std::move(reply)) {
	++ActiveSends;
	_watch.setInterval(100);
	connect(&_watch, &QTimer::timeout, this, [=] {
		if (!authorized()) {
			_watch.stop();
		}
	});
	_watch.start();
	session->data().sessionDataAboutToBeCleared() | rpl::on_next([=] {
		finish(ControlError(u"not-found"_q, u"The selected account is no longer available."_q));
	}, _lifetime);
}

SendOperation::~SendOperation() {
	--ActiveSends;
}

void SendOperation::start() {
	const auto session = _session.get();
	const auto &destination = _args.destination;
	if (destination.kind == ControlDestinationKind::Saved) {
		resolved(session->user());
	} else if (destination.kind == ControlDestinationKind::PeerId) {
		resolved(session->data().peerLoaded(PeerId(destination.peerId)));
	} else {
		ResolveControlSendUsername(session, destination.username, [weak = QPointer(this)](PeerData *peer) {
			if (weak && !weak->_finished) {
				weak->resolved(peer);
			}
		});
	}
}

void SendOperation::resolved(PeerData *value) {
	if (!value) {
		_target = ControlSendTarget{};
		if (authorized()) {
			finish(ControlError(u"not-found"_q, u"Could not resolve the destination in the selected account."_q));
		}
		return;
	}
	_peerId = value->id;
	if (!authorized()) {
		return;
	}
	if (_args.mode == ControlParseMode::Rich && !_session.get()->premium()) {
		finish(ControlError(u"premium-required"_q, u"The selected account needs Telegram Premium to send rich messages."_q));
		return;
	}
	plan();
}

PeerData *SendOperation::peer() const {
	const auto session = _session.get();
	return (session && _peerId) ? session->data().peerLoaded(_peerId) : nullptr;
}

bool SendOperation::authorized() {
	if (_finished) {
		return false;
	}
	if (_active && !_active()) {
		finish(ControlError(u"timeout"_q, u"The send request is no longer active."_q));
		return false;
	}
	const auto session = _session.get();
	if (!session || (_peerId && !peer())) {
		finish(ControlError(u"not-found"_q, u"The selected chat or account is no longer available."_q));
		return false;
	}
	const auto policy = _policy();
	if (const auto current = peer()) {
		_target = ControlSendTarget{
			.saved = current->isSelf(),
			.hidden = !current->isSelf() && session->data().history(current)->purpleHiddenFromView(),
			.exceptionKey = ControlSendExceptionKey(current),
		};
	}
	auto error = AuthorizeControlCommand(u"message.send"_q, policy,
		ControlMediaKind::Unspecified, true, _target);
	if (error.code.isEmpty() && _generation != policy.generation) {
		error = ControlError(u"busy"_q, u"Automation settings changed. Check the destination before retrying."_q);
	}
	if (!error.code.isEmpty()) {
		finish(std::move(error));
		return false;
	}
	return true;
}

bool SendOperation::sendSilent() const {
	return ShouldSendSilent(peer(), Api::SendOptions{ .silent = _args.silent });
}

void SendOperation::plan() {
	const auto text = ControlMessageText(
		_args.text,
		_args.mode,
		_session.get()->data().history(peer()));
	const auto rich = _args.mode == ControlParseMode::Rich;
	if (!rich && !_args.paths.isEmpty()
		&& text.text.size() <= (_session.get()->premium() ? 4096 : 1024)) {
		_caption = text;
	} else if (!text.empty()) {
		auto spans = std::vector<ControlTextSpan>();
		for (const auto &entity : text.entities) {
			spans.push_back({
				.from = entity.offset(),
				.to = entity.offset() + entity.length(),
				.block = entity.type() == EntityType::Pre || entity.type() == EntityType::Blockquote,
			});
		}
		const auto parts = SplitControlSendText(text.text, _args.mode, spans, _args.maxParts);
		_fallback = parts.empty();
		for (const auto &part : parts) {
			_texts.push_back(SliceText(text, part));
		}
	}
	if (_texts.empty() && _args.paths.isEmpty() && !_fallback) {
		finish(ControlError(u"bad-request"_q, u"The message has no text to send."_q));
	} else if (!_texts.empty() && !Data::CanSendTexts(peer(), false)) {
		finish(ControlError(u"send-forbidden"_q, u"Text sending is unavailable in this chat."_q));
	} else if (_fallback || !_args.paths.isEmpty()) {
		watchUploads();
		prepareFiles(_fallback, true);
	} else {
		sendNext();
	}
}

void SendOperation::prepareFiles(bool fallback, bool includePaths) {
	const auto session = _session.get();
	auto tasks = std::vector<FileLoadTask::Args>();
	const auto to = FileLoadTo(_peerId, Api::SendOptions(), FullReplyTo(), MsgId());
	if (fallback) {
		auto post = to;
		post.receipt = std::make_shared<SendFileReceipt>();
		post.receipt->completed = true;
		tasks.push_back({
			.session = session,
			.content = _args.text.toUtf8(),
			.type = SendMediaType::File,
			.to = post,
			.forceFile = true,
			.displayName = FallbackFilename(_args.mode),
		});
	}
	if (includePaths) {
		for (const auto &path : _args.paths) {
			tasks.push_back({
				.session = session,
				.filepath = path,
				.type = _args.forceDocument ? SendMediaType::File : SendMediaType::Photo,
				.to = to,
				.forceFile = _args.forceDocument,
			});
		}
	}
	const auto limit = session->premium() ? kFileSizePremiumLimit : kFileSizeLimit;
	_preparing = SendFileQueue().addTask(std::make_unique<PrepareSendFiles>(
		std::move(tasks), limit, [weak = QPointer(this), fallback, includePaths](
				PreparedFiles files, ControlResult error) {
			if (!weak || weak->_finished) {
				return;
			}
			weak->_preparing = kEmptyTaskId;
			if (!weak->authorized()) {
				return;
			}
			if (!error.code.isEmpty()) {
				weak->finish(std::move(error));
				return;
			}
			for (const auto &file : files) {
				if (!Data::CanSend(weak->peer(), MediaKind(*file), false)) {
					weak->finish(ControlError(u"send-forbidden"_q, u"An attachment type is unavailable in this chat."_q));
					return;
				}
			}
			if (includePaths) {
				weak->_files = std::move(files);
			} else if (fallback) {
				weak->_files.insert(weak->_files.begin(), std::move(files.front()));
			}
			weak->sendNext();
		}));
}

void SendOperation::watchUploads() {
	auto &uploader = _session.get()->uploader();
	rpl::merge(uploader.photoReady(), uploader.documentReady()) | rpl::on_next(
		[=](const Storage::UploadedMedia &data) { uploaded(data); }, _lifetime);
	rpl::merge(uploader.photoFailed(), uploader.documentFailed()) | rpl::on_next([=](FullMsgId id) {
		if (_uploading == id) {
			_uploading = {};
			finish(ControlError(u"upload-failed"_q, u"Telegram could not upload the attachment."_q));
		}
	}, _lifetime);
}

void SendOperation::sendNext() {
	if (!authorized()) {
		return;
	}
	if (!_texts.empty()) {
		sendText();
	} else if (_file != _files.size()) {
		uploadNext();
	} else {
		finish({ QJsonObject{ { u"ids"_q, _ids } } });
	}
}

void SendOperation::sendText() {
	using Flag = MTPmessages_SendMessage::Flag;
	const auto session = _session.get();
	const auto rich = _args.mode == ControlParseMode::Rich;
	const auto &part = _texts.front();
	const auto entities = Api::EntitiesToMTP(session, part.entities, Api::ConvertOption::SkipLocal);
	const auto randomId = base::RandomValue<uint64>();
	const auto flags = (_replyTo ? Flag::f_reply_to : Flag())
		| (sendSilent() ? Flag::f_silent : Flag())
		| (entities.v.isEmpty() ? Flag() : Flag::f_entities)
		| (rich ? (Flag::f_rich_message | Flag::f_no_webpage) : Flag());
	session->api().request(MTPmessages_SendMessage(
		MTP_flags(flags),
		peer()->input(),
		ReplyTo(_replyTo),
		MTP_string(rich ? QString() : part.text),
		MTP_long(randomId),
		MTPReplyMarkup(),
		entities,
		MTPint(),
		MTPint(),
		MTPInputPeer(),
		MTPInputQuickReplyShortcut(),
		MTPlong(),
		MTPlong(),
		MTPSuggestedPost(),
		(rich ? MTPInputRichMessage(MTP_inputRichMessageMarkdown(
			MTP_flags(0), MTP_string(part.text), MTPVector<MTPInputRichFile>()))
			: MTPInputRichMessage())
	)).done([weak = QPointer(this), weakSession = _session, randomId](const MTPUpdates &updates) {
		if (const auto live = weakSession.get()) {
			live->api().applyUpdates(updates);
		}
		if (weak && !weak->_finished) {
			weak->acknowledge(updates, { randomId }, true);
		}
	}).fail([weak = QPointer(this), rich](const MTP::Error &error) {
		if (weak && !weak->_finished) {
			if (rich && ControlRichBlockError(error.type())) {
				weak->retryRich(error);
			} else {
				weak->failed(error);
			}
		}
	}).handleFloodErrors().send();
}

void SendOperation::retryRich(const MTP::Error &error) {
	if (!authorized()) {
		return;
	}
	const auto parts = SplitRejectedControlRichPart(_texts.front().text);
	if (parts.empty()) {
		failed(error);
		return;
	}
	const auto total = _textSent + _texts.size() - 1 + parts.size();
	if (_args.maxParts > 0 && total > size_t(_args.maxParts)) {
		_texts.clear();
		_fallback = true;
		if (_files.empty()) {
			watchUploads();
		}
		prepareFiles(true, false);
		return;
	}
	_texts.pop_front();
	for (auto i = parts.rbegin(); i != parts.rend(); ++i) {
		_texts.push_front(TextWithEntities{ *i });
	}
	sendNext();
}

void SendOperation::uploadNext() {
	const auto session = _session.get();
	const auto index = _file + _media.size();
	_uploading = FullMsgId(_peerId, session->data().nextLocalMessageId());
	session->uploader().upload(_uploading, _files[index]);
}

void SendOperation::uploaded(const Storage::UploadedMedia &data) {
	if (_uploading != data.fullId || _finished) {
		return;
	}
	_uploading = {};
	if (!authorized()) {
		return;
	}
	const auto index = _file + _media.size();
	const auto media = UploadedMedia(*_files[index], data.info);
	const auto first = _media.empty();
	const auto next = (index + 1 < _files.size()) && CanGroup(*_files[index], *_files[index + 1]);
	const auto album = _args.album && !(_fallback && _file == 0) && (!first || next);
	if (!album) {
		_media.push_back(media);
		sendMedia();
		return;
	}
	_session.get()->api().request(MTPmessages_UploadMedia(
		MTP_flags(0), MTPstring(), peer()->input(), media
	)).done([weak = QPointer(this), next](const MTPMessageMedia &result) {
		if (!weak || !weak->authorized()) {
			return;
		}
		const auto media = AlbumMedia(result);
		if (media.type() == mtpc_inputMediaEmpty) {
			weak->finish(ControlError(u"upload-failed"_q, u"Could not prepare the album on Telegram."_q));
			return;
		}
		weak->_media.push_back(media);
		if (next && weak->_media.size() < kAlbumLimit) {
			weak->uploadNext();
		} else {
			weak->sendMedia();
		}
	}).fail([weak = QPointer(this)](const MTP::Error &error) {
		if (weak && !weak->_finished) {
			weak->failed(error);
		}
	}).handleFloodErrors().send();
}

void SendOperation::sendMedia() {
	const auto session = _session.get();
	const auto firstFile = _fallback ? 1U : 0U;
	const auto caption = (_fallback && !_file) ? TextWithEntities{ QString(kCaptionFallback) }
		: (_file == firstFile) ? _caption : TextWithEntities();
	const auto entities = Api::EntitiesToMTP(session, caption.entities, Api::ConvertOption::SkipLocal);
	auto randomIds = std::vector<uint64>();
	for (auto i = size_t(0); i < _media.size(); ++i) {
		randomIds.push_back(base::RandomValue<uint64>());
	}
	const auto done = [weak = QPointer(this), weakSession = _session, randomIds](const MTPUpdates &updates) {
		if (const auto live = weakSession.get()) {
			live->api().applyUpdates(updates);
		}
		if (weak && !weak->_finished) {
			weak->acknowledge(updates, randomIds, false);
		}
	};
	const auto fail = [weak = QPointer(this)](const MTP::Error &error) {
		if (weak && !weak->_finished) {
			weak->failed(error);
		}
	};
	if (_media.size() == 1) {
		using Flag = MTPmessages_SendMedia::Flag;
		const auto flags = (_replyTo ? Flag::f_reply_to : Flag())
			| (sendSilent() ? Flag::f_silent : Flag())
			| (entities.v.isEmpty() ? Flag() : Flag::f_entities);
		session->api().request(MTPmessages_SendMedia(
			MTP_flags(flags), peer()->input(), ReplyTo(_replyTo), _media.front(),
			MTP_string(caption.text), MTP_long(randomIds.front()), MTPReplyMarkup(), entities,
			MTPint(), MTPint(), MTPInputPeer(), MTPInputQuickReplyShortcut(), MTPlong(),
			MTPlong(), MTPSuggestedPost()
		)).done(done).fail(fail).handleFloodErrors().send();
	} else {
		using Flag = MTPmessages_SendMultiMedia::Flag;
		using ItemFlag = MTPDinputSingleMedia::Flag;
		const auto flags = (_replyTo ? Flag::f_reply_to : Flag())
			| (sendSilent() ? Flag::f_silent : Flag());
		auto items = QVector<MTPInputSingleMedia>();
		for (auto i = size_t(0); i < _media.size(); ++i) {
			items.push_back(MTP_inputSingleMedia(
				MTP_flags((i == 0 && !entities.v.isEmpty()) ? ItemFlag::f_entities : ItemFlag()),
				_media[i], MTP_long(randomIds[i]), MTP_string(i == 0 ? caption.text : QString()),
				(i == 0) ? entities : MTPVector<MTPMessageEntity>()));
		}
		session->api().request(MTPmessages_SendMultiMedia(
			MTP_flags(flags), peer()->input(), ReplyTo(_replyTo),
			MTP_vector<MTPInputSingleMedia>(std::move(items)), MTPint(), MTPInputPeer(),
			MTPInputQuickReplyShortcut(), MTPlong(), MTPlong()
		)).done(done).fail(fail).handleFloodErrors().send();
	}
}

void SendOperation::acknowledge(
		const MTPUpdates &updates,
		std::vector<uint64> randomIds,
		bool text) {
	const auto ids = AcknowledgedIds(updates, randomIds);
	for (const auto id : ids) {
		if (!IsServerMsgId(id)) {
			finish(ControlError(u"missing-receipt"_q, u"Telegram acknowledged the send without a message ID. Check the destination before retrying."_q));
			return;
		}
		_ids.append(qint64(id.bare));
	}
	if (updates.type() == mtpc_updateShortSentMessage) {
		_session.get()->api().requestMessageData(peer(), ids.front(), nullptr);
	}
	if (text) {
		_replyTo = ids.front();
		++_textSent;
		_texts.pop_front();
	} else {
		if (_fallback && !_file) {
			_replyTo = ids.front();
		}
		_file += _media.size();
		_media.clear();
	}
	sendNext();
}

void SendOperation::failed(const MTP::Error &error) {
	const auto premium = error.type() == u"PREMIUM_ACCOUNT_REQUIRED"_q;
	finish(premium
		? ControlError(u"premium-required"_q, u"The selected account needs Telegram Premium for this send."_q)
		: ControlError(u"send-failed"_q, u"Telegram refused the send (%1)."_q.arg(error.type())));
}

void SendOperation::finish(ControlResult result) {
	if (std::exchange(_finished, true)) {
		return;
	}
	_watch.stop();
	_lifetime.destroy();
	if (_preparing) {
		SendFileQueue().cancelTask(std::exchange(_preparing, kEmptyTaskId));
	}
	if (const auto session = _session.get(); session && _uploading) {
		session->uploader().cancel(std::exchange(_uploading, FullMsgId()));
	}
	if (!result.code.isEmpty() && !_ids.isEmpty()) {
		result.message += u" Telegram confirmed %1 message(s) before this error."_q.arg(_ids.size());
		result.partialSendIds = _ids;
	}
	result.sendTarget = _target;
	_reply(std::move(result));
	deleteLater();
}

} // namespace

Main::Session *ControlSession(std::optional<int> index) {
	auto &domain = Core::App().domain();
	if (!domain.started()) {
		return nullptr;
	}
	if (!index) {
		auto &active = domain.active();
		return active.sessionExists() ? &active.session() : nullptr;
	}
	for (const auto &entry : domain.accounts()) {
		if (entry.index == *index && entry.account->sessionExists()) {
			return &entry.account->session();
		}
	}
	return nullptr;
}

TextWithEntities ControlMessageText(
		const QString &text,
		ControlParseMode mode,
		not_null<History*> history) {
	if (mode == ControlParseMode::Rich) {
		return { TrimControlRichText(text) };
	}
	auto tags = TextWithTags{ text };
	if (mode == ControlParseMode::Html) {
		tags = TextUtilities::TextWithTagsFromHtmlFragment(text);
	} else if (mode == ControlParseMode::Markdown) {
		auto field = Ui::InputField(
			nullptr,
			st::defaultInputField,
			Ui::InputField::Mode::MultiLine);
		field.setMarkdownReplacesEnabled(true);
		field.setTextWithTags(tags);
		tags = field.getTextWithAppliedMarkdown();
	}
	auto result = TextWithEntities{
		tags.text,
		TextUtilities::ConvertTextTagsToEntities(tags.tags),
	};
	const auto flags = mode == ControlParseMode::Plain
		? 0 : Ui::ItemTextOptions(history, history->session().user()).flags;
	TextUtilities::PrepareForSending(result, flags);
	return result;
}

QJsonArray ControlSendAccounts() {
	auto result = QJsonArray();
	auto &domain = Core::App().domain();
	if (!domain.started()) {
		return result;
	}
	const auto active = &domain.active();
	for (const auto &entry : domain.accounts()) {
		if (entry.account->sessionExists()) {
			result.append(QJsonObject{
				{ u"index"_q, entry.index },
				{ u"active"_q, entry.account.get() == active },
			});
		}
	}
	return result;
}

QString ControlSendExceptionKey(not_null<PeerData*> peer) {
	return QString::number(quint64(peer->session().uniqueId()))
		+ u'/' + QString::number(quint64(peer->id.value));
}

void ResolveControlSendUsername(
		not_null<Main::Session*> session,
		const QString &username,
		Fn<void(PeerData*)> done) {
	session->api().request(MTPcontacts_ResolveUsername(
		MTP_flags(0), MTP_string(username), MTPstring()
	)).done([weak = base::make_weak(session), done](const MTPcontacts_ResolvedPeer &result) {
		if (const auto live = weak.get()) {
			const auto &data = result.c_contacts_resolvedPeer();
			live->data().processUsers(data.vusers());
			live->data().processChats(data.vchats());
			done(live->data().peerLoaded(peerFromMTP(data.vpeer())));
		}
	}).fail([=] { done(nullptr); }).handleFloodErrors().send();
}

void SendControlMessage(
		const ControlRequest &request,
		quint64 generation,
		std::function<ControlPolicy()> policy,
		ControlReply reply) {
	auto args = ParseControlSend(request);
	if (!args) {
		reply(ControlError(u"bad-request"_q, u"Expected a destination (me, @username or peer ID) and valid send options."_q));
		return;
	}
	if (ActiveSends >= kConcurrentSends) {
		reply(ControlError(u"busy"_q, u"Too many sends in progress."_q));
		return;
	}
	const auto session = ControlSession(args->account);
	if (!session) {
		reply(ControlError(u"not-found"_q, u"No signed-in account matches the selected index."_q));
		return;
	}
	(new SendOperation(session, std::move(*args), request, generation, std::move(policy), std::move(reply)))->start();
}

}
