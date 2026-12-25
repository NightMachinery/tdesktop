#include "purple/purple_forward_copies.h"

#include "api/api_common.h"
#include "api/api_sending.h"
#include "apiwrap.h"
#include "base/weak_ptr.h"
#include "core/application.h"
#include "core/mime_type.h"
#include "data/data_document.h"
#include "data/data_document_media.h"
#include "data/data_drafts.h"
#include "data/data_file_origin.h"
#include "data/data_media_types.h"
#include "data/data_peer.h"
#include "data/data_photo.h"
#include "data/data_photo_media.h"
#include "data/data_premium_limits.h"
#include "data/data_session.h"
#include "data/data_streaming.h"
#include "data/stickers/data_stickers.h"
#include "history/history.h"
#include "history/history_item.h"
#include "history/history_item_components.h"
#include "history/history_item_helpers.h"
#include "iv/editor/iv_editor_session.h"
#include "iv/iv_instance.h"
#include "iv/iv_rich_message_serializer.h"
#include "iv/iv_rich_page.h"
#include "lang/lang_keys.h"
#include "main/main_session.h"
#include "media/media_video_encode.h"
#include "purple/purple_forward_copy_plan.h"
#include "storage/localimageloader.h"
#include "storage/streamed_file_downloader.h"
#include "ui/chat/attach/attach_prepare.h"
#include "ui/text/text_utilities.h"
#include "window/window_session_controller.h"

#include <QtCore/QBuffer>
#include <QtCore/QFile>
#include <QtCore/QTemporaryFile>

namespace Purple {
namespace {

using ForwardCopyPlan::Kind;

constexpr auto kMaxExtensionLength = 5;
constexpr auto kTextLimit = 4096;

// The file behind one message, and all else the copy needs. The message can
// be deleted while its file downloads.
struct Source {
	Kind kind = Kind::Unsupported;
	FullMsgId id;
	TextWithEntities text;
	QString author;
	Data::WebPageDraft webpage;
	std::shared_ptr<const Iv::RichPage> page;
	std::optional<Data::SharedContact> contact;
	DocumentData *sticker = nullptr;
	DocumentData *document = nullptr;
	PhotoData *photo = nullptr;
	bool spoiler = false;
	bool invert = false;

	std::shared_ptr<Data::DocumentMedia> documentMedia;
	std::shared_ptr<Data::PhotoMedia> photoMedia;
	std::unique_ptr<FileLoader> loader;
	std::shared_ptr<const QString> temporary;
	QString path;
	QByteArray bytes;
	bool started = false;
	bool ready = false;
	bool failed = false;
	rpl::lifetime loading;

	[[nodiscard]] bool hasFile() const {
		return document || photo;
	}
};

// One message or one album to copy, or a run that is forwarded normally.
struct Unit {
	std::vector<std::unique_ptr<Source>> sources;
	MessageIdsList stock;

	[[nodiscard]] bool ready() const {
		return ranges::all_of(sources, [](const auto &source) {
			return source->ready || source->failed;
		});
	}
};

[[nodiscard]] Kind KindOf(not_null<const HistoryItem*> item) {
	if (item->isService() || !item->isRegular()) {
		return Kind::Unsupported;
	} else if (item->richPage()) {
		return Kind::Rich;
	}
	const auto media = item->media();
	if (!media || media->webpage()) {
		return item->originalText().empty() ? Kind::Unsupported : Kind::Text;
	} else if (!media->allowsForward()
		|| media->invoice()
		|| media->game()
		|| media->paper()
		|| media->storyId()
		|| media->poll()
		|| media->todolist()) {
		return Kind::Unsupported;
	} else if (const auto document = media->document()) {
		return (document->sticker() || document->isVideoMessage())
			? Kind::Bare
			: Kind::Caption;
	} else if (const auto photo = media->photo()) {
		return photo->isNull() ? Kind::Unsupported : Kind::Caption;
	} else if (media->sharedContact()) {
		return Kind::Bare;
	} else if (media->location()) {
		return Kind::Text; // As its title, address and map link.
	}
	return Kind::Unsupported;
}

// Whose words these are, as a stock forward would credit them. Empty for the
// user's own messages, since the copy comes from them anyway.
[[nodiscard]] QString AuthorOf(not_null<const HistoryItem*> item) {
	if (const auto from = item->originalSender()) {
		return from->isSelf() ? QString() : from->name();
	} else if (const auto hidden = item->originalHiddenSenderInfo()) {
		return hidden->name;
	}
	return QString();
}

[[nodiscard]] bool HasMedia(const std::vector<Iv::RichPage::Block> &blocks) {
	return ranges::any_of(blocks, [](const Iv::RichPage::Block &block) {
		return block.photoId
			|| block.documentId
			|| block.photo
			|| block.document
			|| !block.mediaItems.empty()
			|| HasMedia(block.blocks)
			|| ranges::any_of(block.listItems, [](const auto &item) {
				return HasMedia(item.blocks);
			});
	});
}

[[nodiscard]] std::shared_ptr<const QString> MakeTemporary(
		not_null<DocumentData*> document) {
	const auto extension = Core::FileExtension(document->filename());
	const auto valid = !extension.isEmpty()
		&& (extension.size() <= kMaxExtensionLength)
		&& ranges::all_of(extension, [](QChar ch) {
			return ch.isLetterOrNumber();
		});
	const auto fileTemplate = Media::Encode::TempFileTemplate(valid
		? extension
		: document->isVoiceMessage()
		? u"ogg"_q
		: (document->isVideoFile() || document->isAnimation())
		? u"mp4"_q
		: u"bin"_q);
	auto file = QTemporaryFile(fileTemplate);
	if (fileTemplate.isEmpty() || !file.open()) {
		return nullptr;
	}
	file.setAutoRemove(false);
	return std::shared_ptr<const QString>(
		new QString(file.fileName()),
		[](const QString *path) {
			QFile::remove(*path);
			delete path;
		});
}

// What the uploader reads from the file, corrected by what the original says.
[[nodiscard]] std::unique_ptr<Ui::PreparedFileInformation> ReadInformation(
		const QString &path,
		const QByteArray &bytes,
		const QString &mime,
		bool gif,
		const QString &title,
		const QString &performer) {
	auto result = FileLoadTask::ReadMediaInformation(path, bytes, mime);
	if (!result) {
		return result;
	}
	using Information = Ui::PreparedFileInformation;
	if (const auto video = std::get_if<Information::Video>(&result->media)) {
		video->modifications.gif = gif;
	} else if (const auto song = std::get_if<Information::Song>(
			&result->media)) {
		if (!title.isEmpty() || !performer.isEmpty()) {
			song->title = title;
			song->performer = performer;
		}
	}
	return result;
}

[[nodiscard]] TextWithTags ToTags(TextWithEntities text) {
	return {
		text.text,
		TextUtilities::ConvertEntitiesToTextTags(text.entities),
	};
}

[[nodiscard]] TextWithEntities WithName(
		const QString &name,
		TextWithEntities text) {
	if (name.isEmpty()) {
		return text;
	}
	auto result = tr::bold(name);
	result.append(text.empty() ? u":"_q : QString::fromLatin1(
		ForwardCopyPlan::kNameEnd));
	return result.append(std::move(text));
}

class Job;

[[nodiscard]] std::vector<std::unique_ptr<Job>> &Jobs() {
	static auto result = std::vector<std::unique_ptr<Job>>();
	return result;
}

class Job final : public base::has_weak_ptr {
public:
	Job(Data::ResolvedForwardDraft &&draft, const Api::SendAction &action);

	void start();

private:
	void split(const HistoryItemsList &items);
	[[nodiscard]] std::unique_ptr<Source> makeSource(
		not_null<HistoryItem*> item,
		Kind kind) const;

	void load(Unit &unit);
	void load(Source &source);
	void loadDocument(Source &source);
	void loadPhoto(Source &source);
	void waitFor(Source &source, Fn<void()> check);
	void done(Source &source, bool success);

	void pump();
	void forward(const MessageIdsList &ids);
	void send(Unit &unit);
	void sendFiles(
		std::vector<Source*> sources,
		std::vector<TextWithEntities> captions,
		bool album);
	void sent();
	void sendText(TextWithEntities text, Data::WebPageDraft webpage);
	void sendRich(std::shared_ptr<const Iv::RichPage> page, QString name);
	void finish();

	[[nodiscard]] Api::SendAction action(int messages);
	void notice(const QString &text) const;

	const not_null<Main::Session*> _session;
	const not_null<PeerData*> _peer;
	const Data::ForwardOptions _options;
	Api::SendAction _action;
	const int _starsPerMessage = 0;
	const bool _extras = false;
	int _starsLeft = 0;

	std::vector<std::unique_ptr<Unit>> _units;
	int _next = 0;
	int _skipped = 0;
	int _failures = 0;
	bool _sending = false;
	bool _pumping = false;

	rpl::lifetime _lifetime;

};

Job::Job(Data::ResolvedForwardDraft &&draft, const Api::SendAction &action)
: _session(&action.history->session())
, _peer(action.history->peer)
, _options(draft.options)
, _action(action)
, _starsPerMessage(_peer->starsPerMessageChecked())
, _extras(!_starsPerMessage && !_peer->slowmodeApplied())
, _starsLeft(action.options.starsApproved) {
	_action.clearDraft = false;
	_action.generateLocal = true;
	_action.replyTo = FullReplyTo{
		.topicRootId = action.replyTo.topicRootId,
		.monoforumPeerId = action.replyTo.monoforumPeerId,
	};
	split(draft.items);
}

void Job::split(const HistoryItemsList &items) {
	auto copies = HistoryItemsList();
	auto kinds = std::vector<Kind>();
	auto groups = std::vector<std::uint64_t>();
	const auto flush = [&] {
		const auto starts = ForwardCopyPlan::Starts(groups, kinds);
		for (auto i = 0; i != int(starts.size()); ++i) {
			const auto till = (i + 1 != int(starts.size()))
				? starts[i + 1]
				: int(copies.size());
			auto unit = std::make_unique<Unit>();
			for (auto j = starts[i]; j != till; ++j) {
				unit->sources.push_back(makeSource(copies[j], kinds[j]));
			}
			_units.push_back(std::move(unit));
		}
		copies.clear();
		kinds.clear();
		groups.clear();
	};
	for (const auto &item : items) {
		if (!ForwardRestricted(item)) {
			flush();
			if (_units.empty() || _units.back()->stock.empty()) {
				_units.push_back(std::make_unique<Unit>());
			}
			_units.back()->stock.push_back(item->fullId());
			continue;
		}
		const auto kind = KindOf(item);
		if (kind == Kind::Unsupported) {
			++_skipped;
			continue;
		}
		copies.push_back(item);
		kinds.push_back(kind);
		groups.push_back(item->groupId().raw());
	}
	flush();
}

std::unique_ptr<Source> Job::makeSource(
		not_null<HistoryItem*> item,
		Kind kind) const {
	auto result = std::make_unique<Source>();
	result->kind = kind;
	result->id = item->fullId();
	result->text = item->originalText();
	result->invert = item->invertMedia();
	if (_options == Data::ForwardOptions::PreserveInfo) {
		result->author = AuthorOf(item);
	}
	const auto media = item->media();
	if (kind == Kind::Text) {
		if (media && media->location()) {
			result->text = media->clipboardText().rich;
		}
		result->webpage = Data::WebPageDraft::FromItem(item);
	} else if (kind != Kind::Rich) {
		if (kind == Kind::Bare
			|| _options == Data::ForwardOptions::NoNamesAndCaptions) {
			result->text = TextWithEntities();
		}
		if (const auto contact = media->sharedContact()) {
			result->contact = *contact;
		} else if (const auto document = media->document()) {
			const auto sticker = document->sticker();
			if (sticker && sticker->set) {
				result->sticker = document;
			} else {
				result->document = document;
			}
		} else {
			result->photo = media->photo();
		}
		result->spoiler = media->hasSpoiler();
	}
	return result;
}

void Job::start() {
	_session->data().sessionDataAboutToBeCleared(
	) | rpl::on_next([=] {
		// The media views must not outlive their session.
		_units.clear();
		finish();
	}, _lifetime);

	if (_units.empty()) {
		notice(tr::lng_purple_forward_copies_none(
			tr::now,
			lt_count,
			_skipped));
		finish();
		return;
	}
	auto downloads = 0;
	for (const auto &unit : _units) {
		for (const auto &source : unit->sources) {
			if (const auto document = source->document) {
				source->documentMedia = document->createMediaView();
				downloads += source->documentMedia->loaded(true) ? 0 : 1;
			} else if (const auto photo = source->photo) {
				source->photoMedia = photo->createMediaView();
				downloads += source->photoMedia->loaded() ? 0 : 1;
			}
		}
	}
	auto text = tr::lng_purple_forward_copies_sent(tr::now);
	if (downloads) {
		text += ' ' + tr::lng_purple_forward_copies_downloading(
			tr::now,
			lt_count,
			downloads);
	}
	if (_skipped) {
		text += ' ' + tr::lng_purple_forward_copies_skipped(
			tr::now,
			lt_count,
			_skipped);
	}
	notice(text);
	pump();
}

void Job::load(Unit &unit) {
	for (const auto &source : unit.sources) {
		if (!source->started) {
			source->started = true;
			load(*source);
		}
	}
}

void Job::load(Source &source) {
	if (source.kind == Kind::Rich) {
		const auto item = _session->data().message(source.id);
		if (!item) {
			done(source, false);
			return;
		}
		const auto raw = &source;
		Core::App().iv().resolveRichMessage(_session, item, crl::guard(this, [=](
				std::shared_ptr<const Iv::RichPage> page) {
			raw->page = std::move(page);
			done(*raw, raw->page != nullptr);
		}));
	} else if (source.document) {
		loadDocument(source);
	} else if (source.photo) {
		loadPhoto(source);
	} else {
		done(source, true);
	}
}

void Job::loadDocument(Source &source) {
	const auto raw = &source;
	const auto document = not_null(source.document);
	if (source.documentMedia->loaded(true)) {
		source.path = document->filepath(true);
		if (source.path.isEmpty()) {
			source.bytes = source.documentMedia->bytes();
		}
		done(source, !source.path.isEmpty() || !source.bytes.isEmpty());
		return;
	} else if (document->loading()) {
		waitFor(source, [=] {
			if (!document->loading()) {
				raw->loading.destroy();
				loadDocument(*raw);
			}
		});
		return;
	}
	auto reader = document->owner().streaming().sharedReader(
		document,
		source.id,
		true);
	source.temporary = reader ? MakeTemporary(document) : nullptr;
	if (!source.temporary) {
		done(source, false);
		return;
	}
	source.loader = document->createStreamedDownloader(
		std::move(reader),
		source.id,
		std::nullopt,
		*source.temporary,
		LoadToFileOnly,
		LoadFromCloudOrLocal,
		false);
	const auto finished = [=](bool success) {
		// Not from inside the loader's own event.
		crl::on_main(this, [=] {
			raw->loader = nullptr;
			if (success) {
				raw->path = *raw->temporary;
			}
			done(*raw, success);
		});
	};
	source.loader->updates(
	) | rpl::on_error_done(
		[=](FileLoader::Error) { finished(false); },
		[=] { finished(true); },
		source.loading);
	source.loader->start();
}

void Job::loadPhoto(Source &source) {
	const auto raw = &source;
	const auto photo = not_null(source.photo);
	const auto check = [=] {
		constexpr auto kLarge = Data::PhotoSize::Large;
		if (raw->photoMedia->loaded()) {
			raw->bytes = raw->photoMedia->imageBytes(kLarge);
			if (raw->bytes.isEmpty()) {
				if (const auto image = raw->photoMedia->image(kLarge)) {
					auto buffer = QBuffer(&raw->bytes);
					image->original().save(&buffer, "JPG", 95);
				}
			}
			done(*raw, !raw->bytes.isEmpty());
		} else if (photo->failed(kLarge)) {
			done(*raw, false);
		} else {
			return false;
		}
		return true;
	};
	if (check()) {
		return;
	}
	waitFor(source, [=] {
		// The photo view is filled after the event.
		crl::on_main(this, [=] {
			if (!raw->ready && !raw->failed) {
				check();
			}
		});
	});
	photo->load(source.id);
}

void Job::waitFor(Source &source, Fn<void()> check) {
	_session->downloaderTaskFinished(
	) | rpl::on_next([=] {
		crl::on_main(this, check);
	}, source.loading);
}

void Job::done(Source &source, bool success) {
	source.ready = success;
	source.failed = !success;
	source.loading.destroy();
	pump();
}

// Sends every unit whose files are here, in order, and stops at the first
// that waits for a download or for the upload before it.
void Job::pump() {
	if (_pumping) {
		return;
	}
	_pumping = true;
	while (!_sending && _next != int(_units.size())) {
		const auto unit = _units[_next].get();
		load(*unit);
		if (_next + 1 != int(_units.size())) {
			load(*_units[_next + 1]);
		}
		if (!unit->ready()) {
			break;
		}
		++_next;
		if (!unit->stock.empty()) {
			forward(unit->stock);
		} else {
			send(*unit);
		}
	}
	_pumping = false;
	if (!_sending && _next == int(_units.size())) {
		if (_failures) {
			notice(tr::lng_purple_forward_copies_failed(
				tr::now,
				lt_count,
				_failures));
		}
		finish();
	}
}

void Job::forward(const MessageIdsList &ids) {
	auto items = _session->data().idsToItems(ids);
	if (items.empty()) {
		return;
	}
	const auto count = int(items.size());
	_session->api().forwardMessages({
		.items = std::move(items),
		.options = _options,
	}, action(count));
}

void Job::send(Unit &unit) {
	auto sources = std::vector<Source*>();
	for (const auto &source : unit.sources) {
		if (source->failed) {
			++_failures;
			continue;
		}
		if (source->kind == Kind::Rich
			&& (!Iv::Editor::CanAuthorRichMessages(_session)
				|| !_session->premium()
				|| source->page->part
				|| HasMedia(source->page->blocks))) {
			// Formatted articles need Premium, and their media goes by
			// reference, which the server refuses here.
			source->text = Iv::FlattenRichPageToSimpleText(*source->page);
			source->webpage.removed = true;
			source->kind = Kind::Text;
			if (source->text.empty()) {
				++_failures;
				continue;
			}
		}
		source->text = DropDisallowedCustomEmoji(
			_peer,
			std::move(source->text));
		sources.push_back(source.get());
	}
	if (sources.empty()) {
		return;
	}
	auto items = std::vector<ForwardCopyPlan::Item>();
	for (const auto source : sources) {
		items.push_back({ source->kind, int(source->text.text.size()) });
	}
	const auto name = sources.front()->author;
	const auto placed = ForwardCopyPlan::Place(
		items,
		int(name.size()),
		kTextLimit,
		Data::PremiumLimits(_session).captionLengthCurrent(),
		_extras);

	auto files = std::vector<Source*>();
	auto captions = std::vector<TextWithEntities>();
	auto after = std::vector<TextWithEntities>();
	if (placed.nameBefore) {
		sendText(WithName(name, {}), { .removed = true });
	}
	for (auto i = 0; i != int(sources.size()); ++i) {
		if (placed.dropped[i]) {
			++_failures;
			continue;
		}
		const auto source = sources[i];
		const auto prefix = (placed.nameAt == i) ? name : QString();
		if (source->hasFile()) {
			if (placed.textAfter[i]) {
				after.push_back(base::take(source->text));
			}
			files.push_back(source);
			captions.push_back(WithName(prefix, source->text));
		} else if (source->sticker) {
			Api::SendExistingDocument(
				Api::MessageToSend(action(1)),
				source->sticker);
		} else if (source->contact) {
			_session->api().shareContact(*source->contact, action(1), {});
		} else if (source->kind == Kind::Rich) {
			sendRich(source->page, prefix);
		} else {
			sendText(WithName(prefix, source->text), source->webpage);
		}
	}
	if (!files.empty()) {
		const auto album = (files.size() > 1);
		sendFiles(std::move(files), std::move(captions), album);
	}
	if (!after.empty()) {
		// They wait for the files too.
		auto unit = std::make_unique<Unit>();
		for (auto &text : after) {
			auto source = std::make_unique<Source>();
			source->kind = Kind::Text;
			source->text = std::move(text);
			source->webpage.removed = true;
			unit->sources.push_back(std::move(source));
		}
		_units.insert(begin(_units) + _next, std::move(unit));
	}
}

void Job::sendFiles(
		std::vector<Source*> sources,
		std::vector<TextWithEntities> captions,
		bool album) {
	using Type = Ui::PreparedFile::Type;

	struct Input {
		QString path;
		QByteArray bytes;
		QString mime;
		QString title;
		QString performer;
		bool gif = false;
		bool read = false;
	};
	auto type = SendMediaType::Photo;
	auto list = Ui::PreparedList();
	auto inputs = std::vector<Input>();
	auto invert = false;
	for (auto i = 0; i != int(sources.size()); ++i) {
		const auto source = sources[i];
		auto file = Ui::PreparedFile(source->path);
		auto input = Input();
		file.caption = ToTags(std::move(captions[i]));
		file.spoiler = source->spoiler;
		file.content = source->bytes;
		file.temporaryPath = source->temporary;
		invert |= source->invert;
		if (const auto photo = source->photo) {
			file.type = Type::Photo;
			const auto side = std::max(photo->width(), photo->height());
			file.sendLargePhotos = (side > PhotoSideLimit(false));
			input.read = true;
			input.mime = u"image/jpeg"_q;
		} else if (const auto document = source->document) {
			const auto video = document->isVideoFile()
				|| document->isAnimation();
			file.displayName = !document->filename().isEmpty()
				? document->filename()
				: video
				? u"video.mp4"_q
				: u"file"_q;
			file.type = (video || document->mimeString().startsWith(u"video/"_q))
				? Type::Video
				: Type::File;
			if (document->isVoiceMessage()) {
				file.sendAsVoice = true;
			} else if (document->isVideoMessage()) {
				type = SendMediaType::Round;
			} else {
				if (!video) {
					type = SendMediaType::File;
				}
				input.read = true;
				input.mime = document->mimeString();
				input.gif = document->isGifv();
				if (const auto song = document->song()) {
					input.title = song->title;
					input.performer = song->performer;
				}
			}
			const auto needsPath = file.sendAsVoice
				|| (album && type == SendMediaType::File);
			if (needsPath && file.path.isEmpty()) {
				// A voice message is read from a path, and an album's plain
				// file given as bytes would be saved to Downloads.
				source->temporary = MakeTemporary(document);
				auto target = QFile(source->temporary
					? *source->temporary
					: QString());
				if (!source->temporary
					|| !target.open(QIODevice::WriteOnly)
					|| target.write(source->bytes) != source->bytes.size()) {
					++_failures;
					continue;
				}
				target.close();
				file.path = *source->temporary;
				file.temporaryPath = source->temporary;
				file.content = QByteArray();
			} else if (type == SendMediaType::Round
				&& file.content.isEmpty()) {
				// A round video is read from memory.
				auto from = QFile(file.path);
				if (!from.open(QIODevice::ReadOnly)) {
					++_failures;
					continue;
				}
				file.content = from.readAll();
				file.path = QString();
			}
		}
		input.path = file.path;
		input.bytes = file.content;
		inputs.push_back(std::move(input));
		list.files.push_back(std::move(file));
	}
	if (list.files.empty()) {
		return;
	}
	album = album && (list.files.size() > 1);
	auto action = this->action(int(list.files.size()));
	action.options.invertCaption = invert;
	_sending = true;
	const auto weak = base::make_weak(this);
	const auto launch = [=](
			Ui::PreparedList &&list) {
		const auto finished = [=] {
			crl::on_main(weak, [=] { sent(); });
		};
		// The album lives until it is sent, refused or cancelled.
		auto group = !album
			? nullptr
			: std::shared_ptr<SendingAlbum>(
				new SendingAlbum(),
				[=](SendingAlbum *raw) {
					delete raw;
					finished();
				});
		_session->api().sendFiles(
			std::move(list),
			type,
			std::move(group),
			action,
			(album
				? Fn<void(std::optional<MsgId>)>()
				: [=](std::optional<MsgId>) { finished(); }));
	};
	const auto shared = std::make_shared<Ui::PreparedList>(std::move(list));
	crl::async([=, inputs = std::move(inputs)] {
		for (auto i = 0; i != int(inputs.size()); ++i) {
			const auto &input = inputs[i];
			if (input.read) {
				shared->files[i].information = ReadInformation(
					input.path,
					input.bytes,
					input.mime,
					input.gif,
					input.title,
					input.performer);
			}
		}
		crl::on_main(weak, [=] {
			launch(std::move(*shared));
		});
	});
}

void Job::sent() {
	_sending = false;
	pump();
}

void Job::sendText(TextWithEntities text, Data::WebPageDraft webpage) {
	auto message = Api::MessageToSend(action(1));
	message.textWithTags = ToTags(std::move(text));
	message.webPage = std::move(webpage);
	_session->api().sendMessage(std::move(message));
}

void Job::sendRich(std::shared_ptr<const Iv::RichPage> page, QString name) {
	if (!name.isEmpty()) {
		auto copy = std::make_shared<Iv::RichPage>();
		copy->rtl = page->rtl;
		copy->blocks.push_back({
			.kind = Iv::RichPage::BlockKind::Paragraph,
			.text = { .text = WithName(name, {}) },
		});
		copy->blocks.insert(
			end(copy->blocks),
			begin(page->blocks),
			end(page->blocks));
		page = std::move(copy);
	}
	const auto serialized = Iv::SerializeInputRichMessage(
		_session,
		*page,
		Iv::SerializeInputRichMessageMode::FinalSubmit);
	if (serialized.status != Iv::SerializeInputRichMessageStatus::Success
		|| !serialized.value) {
		++_failures;
		return;
	}
	_session->api().sendRichMessage(page, *serialized.value, action(1));
}

Api::SendAction Job::action(int messages) {
	auto result = _action;
	result.options.starsApproved = std::min(
		_starsLeft,
		messages * _starsPerMessage);
	_starsLeft -= result.options.starsApproved;
	return result;
}

void Job::notice(const QString &text) const {
	if (const auto window = _session->tryResolveWindow(_peer)) {
		window->showToast(text);
	}
}

void Job::finish() {
	// Callbacks already queued point into the units and the session.
	invalidate_weak_ptrs(this);
	_lifetime.destroy();
	auto &jobs = Jobs();
	const auto i = ranges::find(jobs, this, &std::unique_ptr<Job>::get);
	if (i == end(jobs)) {
		return;
	}
	// The caller may still be inside one of this job's methods.
	crl::on_main([job = std::shared_ptr<Job>(std::move(*i))] {});
	jobs.erase(i);
}

} // namespace

bool ForwardRestricted(not_null<const HistoryItem*> item) {
	return !item->isService()
		&& item->isRegular()
		&& (item->forbidsForward()
			|| !item->history()->peer->allowsForwarding());
}

bool HasForwardRestricted(const HistoryItemsList &items) {
	return ranges::any_of(items, [](not_null<HistoryItem*> item) {
		return ForwardRestricted(item);
	});
}

HistoryItemsList ForwardedNormally(const HistoryItemsList &items) {
	auto result = HistoryItemsList();
	for (const auto &item : items) {
		if (!ForwardRestricted(item)) {
			result.push_back(item);
		}
	}
	return result;
}

bool AllowsForward(not_null<const HistoryItem*> item) {
	return item->allowsForward()
		|| (ForwardRestricted(item) && KindOf(item) != Kind::Unsupported);
}

bool SelectableForForward(not_null<const HistoryItem*> item) {
	return item->allowsForward() || ForwardRestricted(item);
}

void SendForwardCopies(
		Data::ResolvedForwardDraft &&draft,
		const Api::SendAction &action) {
	auto &jobs = Jobs();
	jobs.push_back(std::make_unique<Job>(std::move(draft), action));
	jobs.back()->start();
}

QString ForwardCopiesFrom(
		const HistoryItemsList &items,
		bool keepNames,
		const QString &from) {
	return !HasForwardRestricted(items)
		? from
		: keepNames
		? tr::lng_purple_forward_copies_from(tr::now, lt_name, from)
		: tr::lng_purple_forward_copies_no_names(tr::now);
}

} // namespace Purple
