#include "purple/purple_control_posts.h"

#include "api/api_common.h"
#include "api/api_editing.h"
#include "apiwrap.h"
#include "base/unixtime.h"
#include "core/application.h"
#include "data/data_channel.h"
#include "data/data_document.h"
#include "data/data_media_types.h"
#include "data/data_photo.h"
#include "data/data_photo_media.h"
#include "data/data_poll.h"
#include "data/data_session.h"
#include "data/data_todo_list.h"
#include "data/data_user.h"
#include "data/data_web_page.h"
#include "history/history.h"
#include "history/history_item.h"
#include "history/history_item_components.h"
#include "history/history_item_helpers.h"
#include "iv/iv_rich_page.h"
#include "main/main_session.h"
#include "purple/purple_transcripts.h"
#include "ui/text/text_html_tags.h"
#include <QtCore/QCoreApplication>
#include <QtCore/QDir>
#include <QtCore/QPointer>
#include <QtCore/QTemporaryFile>
#include <QtCore/QTimer>

namespace Purple {
namespace {

constexpr auto kConcurrentPosts = 8;
int ActivePosts = 0;

[[nodiscard]] qint64 MarkedPeerId(not_null<PeerData*> peer) {
	constexpr auto kChannelOffset = qint64(1000000000000);
	return peer->isChannel()
		? -kChannelOffset - qint64(peerToChannel(peer->id).bare)
		: peer->isChat()
		? -qint64(peerToChat(peer->id).bare)
		: qint64(peerToUser(peer->id).bare);
}

[[nodiscard]] QString DocumentType(not_null<DocumentData*> document) {
	return document->isVoiceMessage()
		? u"voice"_q
		: document->isVideoMessage()
		? u"round"_q
		: document->sticker()
		? u"sticker"_q
		: document->isAnimation()
		? u"gif"_q
		: document->isVideoFile()
		? u"video"_q
		: document->isSong()
		? u"music"_q
		: u"file"_q;
}

[[nodiscard]] QJsonObject DescribeMedia(not_null<Data::Media*> media) {
	auto result = QJsonObject();
	if (const auto document = media->document()) {
		result.insert(u"type"_q, DocumentType(document));
		if (const auto name = document->filename(); !name.isEmpty()) {
			result.insert(u"name"_q, name);
		}
		result.insert(u"size"_q, qint64(document->size));
		if (document->hasDuration()) {
			result.insert(u"seconds"_q, qint64(document->duration() / 1000));
		}
	} else if (media->photo()) {
		result.insert(u"type"_q, u"photo"_q);
	} else if (const auto todo = media->todolist()) {
		auto items = QJsonArray();
		for (const auto &item : todo->items) {
			items.append(QJsonObject{
				{ u"text"_q, item.text.text },
				{ u"done"_q, item.completionDate != 0 },
			});
		}
		result.insert(u"type"_q, u"checklist"_q);
		result.insert(u"title"_q, todo->title.text);
		result.insert(u"items"_q, items);
	} else if (const auto poll = media->poll()) {
		auto answers = QJsonArray();
		for (const auto &answer : poll->answers) {
			answers.append(answer.text.text);
		}
		result.insert(u"type"_q, u"poll"_q);
		result.insert(u"title"_q, poll->question.text);
		result.insert(u"answers"_q, answers);
	} else {
		result.insert(u"type"_q, u"other"_q);
	}
	return result;
}

// A channel with a public name, which anyone can read on Telegram. Groups are
// left out: people write there.
[[nodiscard]] bool IsPublicChannel(not_null<PeerData*> peer) {
	const auto channel = peer->asChannel();
	return channel && channel->isBroadcast() && channel->hasUsername();
}

[[nodiscard]] QJsonArray DescribeButtons(not_null<HistoryItem*> item) {
	auto result = QJsonArray();
	if (const auto markup = item->Get<HistoryMessageReplyMarkup>()) {
		for (const auto &row : markup->data.rows) {
			for (const auto &button : row) {
				if (button.type == HistoryMessageMarkupButton::Type::Url) {
					result.append(QJsonObject{
						{ u"text"_q, button.text },
						{ u"url"_q, QString::fromUtf8(button.data) },
					});
				}
			}
		}
	}
	return result;
}

[[nodiscard]] bool HasOwnMedia(not_null<HistoryItem*> item) {
	const auto media = item->media();
	return media && !media->webpage();
}

// Of a chat on no list only what Telegram shows to everyone.
[[nodiscard]] QJsonObject DescribePost(
		not_null<HistoryItem*> item,
		bool listed) {
	auto result = QJsonObject{
		{ u"id"_q, qint64(item->id.bare) },
		{ u"date"_q, qint64(item->date()) },
	};
	if (item->isService()) {
		result.insert(u"service"_q, true);
		result.insert(u"text"_q, item->notificationText().text);
		return result;
	}
	const auto rich = item->richPage();
	const auto text = rich
		? Iv::FlattenRichPageToSimpleText(*rich)
		: item->originalText();
	result.insert(u"text"_q, text.text);
	const auto tags = TextUtilities::ConvertEntitiesToTextTags(text.entities);
	if (rich) {
		result.insert(u"rich"_q, true);
	} else if (!tags.isEmpty()) {
		auto html = TextUtilities::TextWithTagsToHtml({ text.text, tags });
		const auto prefix = u"<html><body>"_q;
		const auto suffix = u"</body></html>"_q;
		if (html.startsWith(prefix) && html.endsWith(suffix)) {
			html = html.mid(
				prefix.size(),
				html.size() - prefix.size() - suffix.size());
		}
		if (!html.isEmpty()) {
			result.insert(u"html"_q, html);
		}
	}
	if (const auto edited = item->Get<HistoryMessageEdited>()) {
		result.insert(u"edited"_q, qint64(edited->date));
	}
	if (const auto forwarded = item->Get<HistoryMessageForwarded>()) {
		const auto &hidden = forwarded->originalHiddenSenderInfo;
		result.insert(u"forwarded_from"_q, forwarded->originalSender
			? forwarded->originalSender->name()
			: hidden
			? hidden->name
			: QString());
	}
	if (const auto group = item->groupId()) {
		result.insert(u"album"_q, QString::number(group.value));
	}
	if (item->isPinned()) {
		result.insert(u"pinned"_q, true);
	}
	if (HasOwnMedia(item)) {
		result.insert(u"media"_q, DescribeMedia(item->media()));
	} else if (const auto media = item->media()) {
		result.insert(u"preview"_q, media->webpage()->url);
	}
	if (const auto buttons = DescribeButtons(item); !buttons.isEmpty()) {
		result.insert(u"buttons"_q, buttons);
	}
	if (!listed) {
		return result;
	}
	if (const auto saved = SavedTranscriptText(item); !saved.isEmpty()) {
		result.insert(u"transcript"_q, saved);
	}
	result.insert(
		u"can_edit"_q,
		!rich && item->allowsEdit(base::unixtime::now()));
	result.insert(u"can_delete"_q, item->canDelete());
	return result;
}

[[nodiscard]] Data::WebPageDraft PreviewDraft(not_null<HistoryItem*> item) {
	const auto media = item->media();
	if (media && media->webpage()) {
		return {};
	}
	const auto linked = ranges::any_of(
		item->originalText().entities,
		[](const EntityInText &entity) {
			return entity.type() == EntityType::Url
				|| entity.type() == EntityType::CustomUrl;
		});
	return { .removed = linked };
}

[[nodiscard]] ControlResult TelegramError(const QString &type) {
	return type.startsWith(u"FLOOD_WAIT_"_q)
		? ControlError(u"flood-wait"_q, u"Telegram asks to wait %1 seconds."_q.arg(
			type.mid(u"FLOOD_WAIT_"_q.size())))
		: ControlError(u"telegram-error"_q, u"Telegram refused the request (%1)."_q.arg(type));
}

class PostsOperation final : public QObject {
public:
	PostsOperation(
		not_null<Main::Session*> session,
		ControlPostsArgs args,
		const ControlRequest &request,
		quint64 generation,
		std::function<ControlPolicy()> policy,
		ControlReply reply);
	~PostsOperation();

	void start();

private:
	void resolved(PeerData *peer);
	void proceed();
	void load();
	void loaded(const MTPmessages_Messages &result);
	void replyWith(const std::vector<not_null<HistoryItem*>> &items);
	void photo(not_null<HistoryItem*> item);
	void savePhoto();
	void edit(not_null<HistoryItem*> item);
	void remove(const std::vector<not_null<HistoryItem*>> &items);
	void finish(ControlResult result);
	[[nodiscard]] PeerData *peer() const;
	[[nodiscard]] bool changing() const;
	[[nodiscard]] ControlResult authorization() const;
	[[nodiscard]] bool authorized();
	[[nodiscard]] Fn<void(const MTP::Error &)> failHandler();

	base::weak_ptr<Main::Session> _session;
	ControlPostsArgs _args;
	QString _command;
	std::function<bool()> _active;
	quint64 _generation = 0;
	std::function<ControlPolicy()> _policy;
	ControlReply _reply;
	PeerId _peerId = 0;
	QTimer _watch{ this };
	rpl::lifetime _lifetime;
	int _oldest = 0;
	QJsonArray _missing;
	std::shared_ptr<Data::PhotoMedia> _photo;
	bool _asking = false;
	bool _finished = false;

};

PostsOperation::PostsOperation(
	not_null<Main::Session*> session,
	ControlPostsArgs args,
	const ControlRequest &request,
	quint64 generation,
	std::function<ControlPolicy()> policy,
	ControlReply reply)
: QObject(QCoreApplication::instance())
, _session(base::make_weak(session))
, _args(std::move(args))
, _command(request.command)
, _active(request.active)
, _generation(generation)
, _policy(std::move(policy))
, _reply(std::move(reply)) {
	++ActivePosts;
	_watch.setInterval(100);
	connect(&_watch, &QTimer::timeout, this, [=] {
		if (!_active()) {
			finish(ControlError(u"timeout"_q, u"The request is no longer active."_q));
		} else if (_generation != _policy().generation) {
			(void)authorized();
		}
	});
	_watch.start();
	session->data().sessionDataAboutToBeCleared() | rpl::on_next([=] {
		finish(ControlError(u"not-found"_q, u"The selected account is no longer available."_q));
	}, _lifetime);
}

PostsOperation::~PostsOperation() {
	--ActivePosts;
}

void PostsOperation::start() {
	const auto session = _session.get();
	const auto &chat = _args.chat;
	if (chat.kind == ControlDestinationKind::Saved) {
		resolved(session->user());
	} else if (chat.kind == ControlDestinationKind::PeerId) {
		resolved(session->data().peerLoaded(PeerId(chat.peerId)));
	} else {
		ResolveControlSendUsername(session, chat.username, [weak = QPointer(this)](PeerData *peer) {
			if (weak && !weak->_finished) {
				weak->resolved(peer);
			}
		});
	}
}

PeerData *PostsOperation::peer() const {
	const auto session = _session.get();
	return (session && _peerId) ? session->data().peerLoaded(_peerId) : nullptr;
}

bool PostsOperation::changing() const {
	return (_command == u"posts.edit"_q) || (_command == u"posts.delete"_q);
}

ControlResult PostsOperation::authorization() const {
	const auto policy = _policy();
	const auto current = peer();
	if (!current) {
		return ControlError(u"not-found"_q, u"The selected chat or account is no longer available."_q);
	}
	const auto key = ControlSendExceptionKey(current);
	auto error = AuthorizeControlPosts(_command, policy, {
		.key = key,
		.change = changing(),
		.approved = (ControlPostApprovedUntil(
			key,
			changing(),
			policy.locked) != 0),
		.publicChannel = IsPublicChannel(current),
	});
	if ((error.code.isEmpty() || error.code == u"approval-needed"_q)
		&& _generation != policy.generation) {
		return ControlError(u"busy"_q, u"Automation settings changed; retry."_q);
	}
	return error;
}

bool PostsOperation::authorized() {
	if (_finished) {
		return false;
	}
	auto error = authorization();
	if (!error.code.isEmpty()) {
		finish(std::move(error));
		return false;
	}
	return true;
}

Fn<void(const MTP::Error &)> PostsOperation::failHandler() {
	return [weak = QPointer(this)](const MTP::Error &error) {
		if (weak) {
			weak->finish(TelegramError(error.type()));
		}
	};
}

void PostsOperation::resolved(PeerData *value) {
	if (!value) {
		finish(ControlError(u"not-found"_q, u"Could not find this chat in the selected account."_q));
		return;
	}
	_peerId = value->id;
	proceed();
}

void PostsOperation::proceed() {
	auto error = authorization();
	if (error.code == u"approval-needed"_q && !_asking) {
		_asking = true;
		AskControlPosts(peer(), changing(), [weak = QPointer(this)](bool approved) {
			if (!weak || weak->_finished) {
				return;
			} else if (approved) {
				weak->proceed();
			} else {
				weak->finish(ControlError(u"denied"_q, u"The request was not approved in Purple."_q));
			}
		});
	} else if (!error.code.isEmpty()) {
		finish(std::move(error));
	} else {
		load();
	}
}

void PostsOperation::load() {
	const auto session = _session.get();
	const auto current = peer();
	const auto done = [weak = QPointer(this)](const MTPmessages_Messages &result) {
		if (weak && weak->authorized()) {
			weak->loaded(result);
		}
	};
	if (_command != u"posts.list"_q) {
		const auto ids = MTP_vector_from_range(_args.ids | ranges::views::transform([](int id) {
			return MTPInputMessage(MTP_inputMessageID(MTP_int(id)));
		}));
		if (const auto channel = current->asChannel()) {
			session->api().request(MTPchannels_GetMessages(channel->inputChannel(), ids))
				.done(done).fail(failHandler()).handleFloodErrors().send();
		} else {
			session->api().request(MTPmessages_GetMessages(ids))
				.done(done).fail(failHandler()).handleFloodErrors().send();
		}
	} else if (_args.search.isEmpty()) {
		session->api().request(MTPmessages_GetHistory(
			current->input(),
			MTP_int(_args.before),
			MTP_int(0), // offset_date
			MTP_int(0), // add_offset
			MTP_int(_args.limit),
			MTP_int(0), // max_id
			MTP_int(0), // min_id
			MTP_long(0)
		)).done(done).fail(failHandler()).handleFloodErrors().send();
	} else {
		session->api().request(MTPmessages_Search(
			MTP_flags(0),
			current->input(),
			MTP_string(_args.search),
			MTP_inputPeerEmpty(),
			MTP_inputPeerEmpty(),
			MTP_vector<MTPReaction>(),
			MTP_int(0), // top_msg_id
			MTP_inputMessagesFilterEmpty(),
			MTP_int(0), // min_date
			MTP_int(0), // max_date
			MTP_int(_args.before),
			MTP_int(0), // add_offset
			MTP_int(_args.limit),
			MTP_int(0), // max_id
			MTP_int(0), // min_id
			MTP_long(0)
		)).done(done).fail(failHandler()).handleFloodErrors().send();
	}
}

void PostsOperation::loaded(const MTPmessages_Messages &result) {
	auto &owner = _session.get()->data();
	auto received = std::vector<MsgId>();
	result.match([](const MTPDmessages_messagesNotModified &) {
	}, [&](const auto &data) {
		owner.processUsers(data.vusers());
		owner.processChats(data.vchats());
		owner.processMessages(data.vmessages(), NewMessageType::Existing);
		for (const auto &message : data.vmessages().v) {
			if (message.type() != mtpc_messageEmpty
				&& PeerFromMessage(message) == _peerId) {
				received.push_back(IdFromMessage(message));
			}
		}
	});
	auto items = std::vector<not_null<HistoryItem*>>();
	for (const auto id : received) {
		if (const auto item = owner.message(_peerId, id)) {
			items.push_back(item);
		}
		const auto bare = int(id.bare);
		_oldest = _oldest ? std::min(_oldest, bare) : bare;
	}
	for (const auto id : _args.ids) {
		if (!ranges::contains(items, MsgId(id), &HistoryItem::id)) {
			_missing.append(id);
		}
	}
	const auto photos = (_command == u"posts.photo"_q);
	if (!changing() && !photos) {
		replyWith(items);
	} else if (items.empty()) {
		finish(ControlError(u"not-found"_q, u"None of these posts exist in this chat."_q));
	} else if (photos) {
		photo(items.front());
	} else if (_command == u"posts.edit"_q) {
		edit(items.front());
	} else {
		remove(items);
	}
}

void PostsOperation::replyWith(const std::vector<not_null<HistoryItem*>> &items) {
	const auto policy = _policy();
	const auto listed = policy.groups[kControlPostsGroup]
		&& policy.postChats.contains(ControlSendExceptionKey(peer()));
	auto posts = QJsonArray();
	for (const auto &item : items) {
		posts.append(DescribePost(item, listed));
	}
	const auto count = FitControlPosts(posts, kControlPostsBytes);
	auto rest = QJsonArray();
	while (posts.size() > count) {
		rest.prepend(posts.last().toObject().value(u"id"_q));
		posts.removeLast();
	}
	auto value = QJsonObject{ { u"posts"_q, posts } };
	if (_command == u"posts.get"_q) {
		value.insert(u"missing"_q, _missing);
		value.insert(u"remaining"_q, rest);
	} else if (_oldest) {
		value.insert(u"next_before"_q, rest.isEmpty()
			? QJsonValue(_oldest)
			: posts.last().toObject().value(u"id"_q));
	}
	finish({ value });
}

void PostsOperation::photo(not_null<HistoryItem*> item) {
	const auto photo = HasOwnMedia(item) ? item->media()->photo() : nullptr;
	if (!photo || photo->extendedMediaPreview()) {
		finish(ControlError(u"no-photo"_q, u"This post has no photo."_q));
		return;
	}
	_photo = photo->createMediaView();
	_photo->wanted(Data::PhotoSize::Large, item->fullId());
	_session->downloaderTaskFinished() | rpl::on_next([=] {
		savePhoto();
	}, _lifetime);
	savePhoto();
}

void PostsOperation::savePhoto() {
	if (_finished) {
		return;
	} else if (!_photo->loaded()) {
		if (_photo->owner()->failed(Data::PhotoSize::Large)) {
			finish(ControlError(u"telegram-error"_q, u"The photo could not be downloaded."_q));
		}
		return;
	} else if (!authorized()) {
		return;
	}
	// Only this user can read the folder. The caller moves the file away.
	auto file = QTemporaryFile(QDir::tempPath() + u"/purple-post-XXXXXX.jpg"_q);
	file.setAutoRemove(false);
	if (!file.open() || !_photo->saveToFile(file.fileName())) {
		file.remove();
		finish(ControlError(u"not-saved"_q, u"The photo could not be written to a temporary file."_q));
		return;
	}
	finish({ QJsonObject{ { u"path"_q, file.fileName() } } });
}

void PostsOperation::edit(not_null<HistoryItem*> item) {
	const auto id = qint64(item->id.bare);
	if (item->richPage() || !item->allowsEdit(base::unixtime::now())) {
		finish(ControlError(u"cannot-edit"_q, u"Telegram does not let this account edit this post."_q));
		return;
	}
	const auto text = ControlMessageText(_args.text, _args.mode, item->history());
	if (text.text.trimmed().isEmpty()) {
		finish(ControlError(u"bad-request"_q, u"The new text is empty."_q));
		return;
	}
	const auto reply = [=](bool changed) {
		return ControlResult{ QJsonObject{
			{ u"id"_q, id },
			{ u"changed"_q, changed },
		} };
	};
	Api::EditTextMessage(
		item,
		text,
		PreviewDraft(item),
		Api::SendOptions(),
		[=, weak = QPointer(this)](mtpRequestId) {
			if (weak) {
				weak->finish(reply(true));
			}
		},
		[=, weak = QPointer(this)](const QString &error, mtpRequestId) {
			if (weak) {
				weak->finish((error == u"MESSAGE_NOT_MODIFIED"_q)
					? reply(false)
					: TelegramError(error));
			}
		},
		item->media() && item->media()->hasSpoiler());
}

void PostsOperation::remove(const std::vector<not_null<HistoryItem*>> &items) {
	const auto current = peer();
	if (current->isUser() && !current->isSelf()) {
		finish(ControlError(u"unsupported"_q, u"Deleting is available in channels, groups and Saved Messages."_q));
		return;
	}
	auto ids = QVector<MTPint>();
	auto deleted = QJsonArray();
	for (const auto &item : items) {
		const auto id = qint64(item->id.bare);
		if (!item->canDelete()) {
			finish(ControlError(u"cannot-delete"_q, u"Post %1 cannot be deleted by this account. Nothing was deleted."_q.arg(id)));
			return;
		} else if (HasOwnMedia(item) && !_args.withMedia) {
			finish(ControlError(u"has-media"_q, u"Post %1 has media, which no saved copy keeps. Nothing was deleted."_q.arg(id)));
			return;
		}
		ids.push_back(MTP_int(id));
		deleted.append(id);
	}
	const auto done = [=, weak = QPointer(this), weakSession = _session, peerId = _peerId](
			const MTPmessages_AffectedMessages &result) {
		if (const auto session = weakSession.get()) {
			session->api().applyAffectedMessages(
				session->data().peer(peerId),
				result);
			if (peerIsChannel(peerId)) {
				session->data().processMessagesDeleted(peerId, ids);
			} else {
				session->data().processNonChannelMessagesDeleted(ids);
			}
		}
		if (weak) {
			weak->finish({ QJsonObject{
				{ u"deleted"_q, deleted },
				{ u"missing"_q, weak->_missing },
			} });
		}
	};
	auto &api = _session.get()->api();
	const auto list = MTP_vector<MTPint>(ids);
	if (const auto channel = current->asChannel()) {
		api.request(MTPchannels_DeleteMessages(channel->inputChannel(), list))
			.done(done).fail(failHandler()).handleFloodErrors().send();
	} else {
		api.request(MTPmessages_DeleteMessages(
			MTP_flags(MTPmessages_DeleteMessages::Flag::f_revoke),
			list
		)).done(done).fail(failHandler()).handleFloodErrors().send();
	}
}

void PostsOperation::finish(ControlResult result) {
	if (std::exchange(_finished, true)) {
		return;
	}
	_watch.stop();
	_lifetime.destroy();
	_reply(std::move(result));
	deleteLater();
}

[[nodiscard]] QJsonArray ListChats(
		not_null<Main::Session*> session,
		const ControlPolicy &policy) {
	const auto prefix = QString::number(quint64(session->uniqueId())) + u'/';
	auto result = QJsonArray();
	for (const auto &[key, chat] : policy.postChats) {
		if (!key.startsWith(prefix)) {
			continue;
		}
		const auto asks = (chat.list == ControlPostList::Ask);
		const auto readUntil = asks
			? ControlPostApprovedUntil(key, false, policy.locked)
			: 0;
		if (policy.locked
			&& chat.list != ControlPostList::Locked
			&& !readUntil) {
			continue;
		}
		const auto id = PeerId(key.mid(prefix.size()).toULongLong());
		const auto peer = session->data().peerLoaded(id);
		if (!peer) {
			continue;
		}
		auto entry = QJsonObject{
			{ u"id"_q, MarkedPeerId(peer) },
			{ u"title"_q, peer->name().left(128) },
			{ u"list"_q, asks
				? u"ask"_q
				: (chat.list == ControlPostList::Locked)
				? u"locked"_q
				: u"unlocked"_q },
			{ u"change"_q, chat.change },
		};
		if (asks) {
			entry.insert(u"read_until"_q, readUntil);
			entry.insert(u"change_until"_q, ControlPostApprovedUntil(
				key,
				true,
				policy.locked));
		}
		result.append(entry);
	}
	return result;
}

} // namespace

void RunControlPosts(
		const ControlRequest &request,
		quint64 generation,
		std::function<ControlPolicy()> policy,
		ControlReply reply) {
	auto args = ParseControlPosts(request);
	if (!args) {
		reply(ControlError(u"bad-request"_q, u"Expected a chat (me, @username or peer ID) and valid posts options."_q));
		return;
	}
	const auto session = ControlSession(args->account);
	if (!session) {
		reply(ControlError(u"not-found"_q, u"No signed-in account matches the selected index."_q));
	} else if (request.command == u"posts.chats"_q) {
		reply({ QJsonObject{ { u"chats"_q, ListChats(session, policy()) } } });
	} else if (ActivePosts >= kConcurrentPosts) {
		reply(ControlError(u"busy"_q, u"Too many posts requests in progress."_q));
	} else {
		(new PostsOperation(
			session,
			std::move(*args),
			request,
			generation,
			std::move(policy),
			std::move(reply)))->start();
	}
}

}
