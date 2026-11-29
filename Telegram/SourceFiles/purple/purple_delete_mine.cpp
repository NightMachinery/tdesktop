#include "purple/purple_delete_mine.h"

#include "apiwrap.h"
#include "base/timer.h"
#include "data/data_channel.h"
#include "data/data_chat.h"
#include "data/data_forum_topic.h"
#include "data/data_search_controller.h"
#include "data/data_session.h"
#include "data/data_user.h"
#include "history/history.h"
#include "history/history_item.h"
#include "main/main_session.h"
#include "storage/storage_shared_media.h"

#include <deque>
#include <map>

namespace Purple {
namespace {

constexpr auto kResultTime = crl::time(5000);

[[nodiscard]] MTPMessagesFilter SearchFilter(std::uint32_t content) {
	using Type = Storage::SharedMediaType;
	switch (DeleteMineServerKind(content).value_or(DeleteMineKind::Text)) {
	case DeleteMineKind::Photo: return Api::PrepareSearchFilter(Type::Photo);
	case DeleteMineKind::Video: return Api::PrepareSearchFilter(Type::Video);
	case DeleteMineKind::Round: return Api::PrepareSearchFilter(Type::RoundFile);
	case DeleteMineKind::Voice: return Api::PrepareSearchFilter(Type::VoiceFile);
	case DeleteMineKind::Music: return Api::PrepareSearchFilter(Type::MusicFile);
	case DeleteMineKind::File: return Api::PrepareSearchFilter(Type::File);
	case DeleteMineKind::Gif: return Api::PrepareSearchFilter(Type::GIF);
	case DeleteMineKind::Link: return Api::PrepareSearchFilter(Type::Link);
	default: return MTP_inputMessagesFilterEmpty();
	}
}

[[nodiscard]] MTPmessages_Search SearchMine(
		const DeleteMineRequest &request,
		int cursor,
		int limit) {
	using Flag = MTPmessages_Search::Flag;
	auto flags = MTPmessages_Search::Flags(Flag::f_from_id);
	if (request.topicRoot) {
		flags |= Flag::f_top_msg_id;
	}
	return MTPmessages_Search(
		MTP_flags(flags),
		request.peer->input(),
		MTP_string(QString()),
		MTP_inputPeerSelf(),
		MTP_inputPeerEmpty(),
		MTP_vector<MTPReaction>(),
		MTP_int(request.topicRoot),
		request.localFilter ? MTP_inputMessagesFilterEmpty() : SearchFilter(request.rules.content),
		MTP_int(request.range.after),
		MTP_int(request.range.before),
		MTP_int(cursor),
		MTP_int(0), // add_offset
		MTP_int(limit),
		MTP_int(request.newestId < std::numeric_limits<int>::max()
			&& request.newestId ? request.newestId + 1 : 0),
		MTP_int(0), // min_id
		MTP_long(0));
}

[[nodiscard]] DeleteMineKind DocumentKind(const MTPDmessageMediaDocument &media) {
	const auto document = media.vdocument();
	if (media.is_round()) {
		return DeleteMineKind::Round;
	} else if (media.is_voice()) {
		return DeleteMineKind::Voice;
	} else if (!document || document->type() != mtpc_document) {
		return media.is_video() ? DeleteMineKind::Video : DeleteMineKind::File;
	}
	auto animated = false;
	auto video = media.is_video();
	for (const auto &attribute : document->c_document().vattributes().v) {
		switch (attribute.type()) {
		case mtpc_documentAttributeSticker:
		case mtpc_documentAttributeCustomEmoji:
			return DeleteMineKind::Sticker;
		case mtpc_documentAttributeAudio:
			return attribute.c_documentAttributeAudio().is_voice()
				? DeleteMineKind::Voice
				: DeleteMineKind::Music;
		case mtpc_documentAttributeAnimated:
			animated = true;
			break;
		case mtpc_documentAttributeVideo:
			if (attribute.c_documentAttributeVideo().is_round_message()) {
				return DeleteMineKind::Round;
			}
			video = true;
			break;
		}
	}
	return (animated || document->c_document().vmime_type().v == "image/gif")
		? DeleteMineKind::Gif
		: video ? DeleteMineKind::Video : DeleteMineKind::File;
}

[[nodiscard]] std::optional<DeleteMineKind> MessageKind(const MTPDmessage &entry) {
	const auto media = entry.vmedia();
	if (!media) {
		return DeleteMineKind::Text;
	}
	switch (media->type()) {
	case mtpc_messageMediaEmpty:
	case mtpc_messageMediaWebPage: return DeleteMineKind::Text;
	case mtpc_messageMediaPhoto: return DeleteMineKind::Photo;
	case mtpc_messageMediaDocument: return DocumentKind(media->c_messageMediaDocument());
	case mtpc_messageMediaGeo:
	case mtpc_messageMediaGeoLive:
	case mtpc_messageMediaVenue: return DeleteMineKind::Location;
	case mtpc_messageMediaContact: return DeleteMineKind::Contact;
	case mtpc_messageMediaPoll: return DeleteMineKind::Poll;
	default: return std::nullopt;
	}
}

[[nodiscard]] bool HasLink(const MTPDmessage &entry) {
	if (const auto media = entry.vmedia(); media && media->type() == mtpc_messageMediaWebPage) {
		return true;
	}
	const auto entities = entry.ventities();
	return entities && ranges::any_of(entities->v, [](const MTPMessageEntity &entity) {
		return entity.type() == mtpc_messageEntityUrl
			|| entity.type() == mtpc_messageEntityTextUrl;
	});
}

struct ForwardSource {
	DeleteMineOrigin origin = DeleteMineOrigin::Written;
	QString name;
};

[[nodiscard]] ForwardSource MessageForward(
		not_null<Main::Session*> session,
		const MTPDmessage &entry) {
	const auto forward = entry.vfwd_from();
	if (!forward) {
		return {};
	}
	using Peer = DeleteMineForwardPeer;
	const auto &info = forward->data();
	const auto from = info.vfrom_id();
	const auto hidden = info.vfrom_name();
	const auto peer = from ? session->data().peerLoaded(peerFromMTP(*from)) : nullptr;
	const auto type = [&] {
		if (!from) {
			return Peer::Unknown;
		} else if (from->type() == mtpc_peerUser) {
			return Peer::User;
		} else if (from->type() == mtpc_peerChat || (peer && peer->isMegagroup())) {
			return Peer::Group;
		}
		return (peer && peer->isBroadcast()) ? Peer::Broadcast : Peer::Unknown;
	}();
	return {
		DeleteMineClassifyOrigin(true, type, !from && hidden && !hidden->v.isEmpty()),
		peer ? peer->name() : hidden ? qs(*hidden) : QString(),
	};
}

struct ReplyScope {
	int topic = Data::ForumTopic::kGeneralId;
	bool reply = false;
};

[[nodiscard]] ReplyScope MessageReply(const MTPDmessage &entry) {
	const auto reply = entry.vreply_to();
	if (!reply) {
		return {};
	} else if (reply->type() != mtpc_messageReplyHeader) {
		return { .reply = true };
	}
	const auto &data = reply->c_messageReplyHeader();
	const auto id = data.vreply_to_msg_id().value_or_empty();
	const auto top = data.vreply_to_top_id().value_or(id);
	return data.is_forum_topic()
		? ReplyScope{ .topic = int(top), .reply = id && id != top }
		: ReplyScope{ .reply = id != 0 };
}

[[nodiscard]] QString MessageSnippet(const MTPDmessage &entry) {
	const auto text = qs(entry.vmessage()).simplified();
	const auto media = entry.vmedia();
	if (text.isEmpty() && media && media->type() == mtpc_messageMediaPoll) {
		return qs(media->c_messageMediaPoll().vpoll().data().vquestion().data().vtext()).simplified();
	}
	return text;
}

[[nodiscard]] int VoiceDuration(const MTPDmessage &entry) {
	const auto media = entry.vmedia();
	if (!media || media->type() != mtpc_messageMediaDocument) {
		return 0;
	}
	const auto document = media->c_messageMediaDocument().vdocument();
	if (!document || document->type() != mtpc_document) {
		return 0;
	}
	for (const auto &attribute : document->c_document().vattributes().v) {
		if (attribute.type() == mtpc_documentAttributeAudio) {
			return attribute.c_documentAttributeAudio().vduration().v;
		}
	}
	return 0;
}

struct SearchPage {
	int cursor = 0;
	std::vector<int> ids;
	std::vector<DeleteMineExample> examples;
};

[[nodiscard]] SearchPage ReadPage(
		const MTPmessages_Messages &result,
		const DeleteMineRequest &request,
		int cursor,
		bool examples = false) {
	auto page = SearchPage();
	const auto session = &request.peer->session();
	const auto self = session->userPeerId();
	result.match([](const MTPDmessages_messagesNotModified &) {
	}, [&](const auto &data) {
		if (examples || request.rules.origin) {
			session->data().processUsers(data.vusers());
			session->data().processChats(data.vchats());
		}
		for (const auto &message : data.vmessages().v) {
			message.match([&](const auto &entry) {
				const auto id = entry.vid().v;
				if (id > 0 && (!cursor || id < cursor)) {
					page.cursor = page.cursor ? std::min(page.cursor, id) : id;
				}
			});
			if (message.type() != mtpc_message) {
				continue;
			}
			const auto &entry = message.c_message();
			const auto id = entry.vid().v;
			const auto from = entry.vfrom_id();
			if (id <= 0 || (cursor && id >= cursor)
				|| (request.newestId && id > request.newestId)
				|| peerFromMTP(entry.vpeer_id()) != request.peer->id
				|| !from || peerFromMTP(*from) != self
				|| !request.range.contains(entry.vdate().v)) {
				continue;
			}
			const auto reply = MessageReply(entry);
			if (request.topicRoot && request.topicRoot != reply.topic) {
				continue;
			}
			const auto kind = MessageKind(entry);
			const auto forward = MessageForward(session, entry);
			const auto link = HasLink(entry);
			const auto traits = DeleteMineTraits{
				.content = (kind ? DeleteMineBit(*kind) : 0)
					| (link ? DeleteMineBit(DeleteMineKind::Link) : 0),
				.origin = forward.origin,
				.media = kind != DeleteMineKind::Text,
				.caption = !entry.vmessage().v.isEmpty(),
				.reply = reply.reply,
				.pinned = entry.is_pinned(),
			};
			if (!DeleteMineMatches(request.rules, traits)) {
				continue;
			}
			page.ids.push_back(id);
			if (examples) {
				page.examples.push_back({
					.id = id,
					.date = entry.vdate().v,
					.album = entry.vgrouped_id().value_or_empty(),
					.duration = (kind == DeleteMineKind::Voice) ? VoiceDuration(entry) : 0,
					.kind = (kind == DeleteMineKind::Text && link) ? DeleteMineKind::Link : kind,
					.origin = forward.origin,
					.text = MessageSnippet(entry),
					.source = forward.name,
				});
			}
		}
	});
	ranges::sort(page.ids);
	page.ids.erase(std::unique(page.ids.begin(), page.ids.end()), page.ids.end());
	ranges::sort(page.examples, std::greater<>(), &DeleteMineExample::id);
	return page;
}

class MineScanner final : public QObject {
public:
	MineScanner(
		not_null<QObject*> owner,
		DeleteMineRequest filter,
		bool stopAtFirst,
		bool collectExamples,
		Fn<void(const DeleteMineScan &, bool)> update,
		Fn<void()> fail);

private:
	void next();

	DeleteMineRequest _filter;
	const bool _stopAtFirst;
	const bool _collectExamples;
	MTP::Sender _api;
	Fn<void(const DeleteMineScan &, bool)> _update;
	Fn<void()> _fail;
	int _cursor = 0;
	DeleteMineScan _scan;
};

MineScanner::MineScanner(
		not_null<QObject*> owner,
		DeleteMineRequest filter,
		bool stopAtFirst,
		bool collectExamples,
		Fn<void(const DeleteMineScan &, bool)> update,
		Fn<void()> fail)
: QObject(owner)
, _filter(filter)
, _stopAtFirst(stopAtFirst)
, _collectExamples(collectExamples)
, _api(&filter.peer->session().mtp())
, _update(std::move(update))
, _fail(std::move(fail))
, _scan{ .localFilter = filter.localFilter } {
	next();
}

void MineScanner::next() {
	_api.request(SearchMine(
		_filter,
		_cursor,
		_stopAtFirst ? 1 : kDeleteMineBatchSize
	)).done([=](const MTPmessages_Messages &result) {
		const auto collect = _collectExamples
			&& _scan.examples.size() < kDeleteMineBatchSize;
		auto page = ReadPage(result, _filter, _cursor, collect);
		_scan.count += int(page.ids.size());
		if (!page.ids.empty()) {
			_scan.newestId = std::max(_scan.newestId, page.ids.back());
		}
		for (auto &example : page.examples) {
			if (_scan.examples.size() >= kDeleteMineBatchSize) {
				break;
			} else if (_scan.examples.empty() || _scan.examples.back().id != example.id) {
				_scan.examples.push_back(std::move(example));
			}
		}
		if (page.cursor && (!_stopAtFirst || !_scan.count)) {
			_cursor = page.cursor;
			const auto alive = QPointer(this);
			_update(_scan, false);
			if (alive) {
				next();
			}
		} else {
			auto scan = std::move(_scan);
			auto update = std::move(_update);
			deleteLater();
			update(scan, true);
		}
	}).fail([=](const MTP::Error &error) {
		if (RetryDeleteMineLocally(_filter.rules.content, _filter.localFilter, error.type())) {
			_filter.localFilter = _scan.localFilter = true;
			next();
			return;
		}
		auto fail = std::move(_fail);
		deleteLater();
		fail();
	}).send();
}

[[nodiscard]] crl::time FloodDelay(const MTP::Error &error) {
	if (!MTP::IsFloodError(error)) {
		return 0;
	}
	const auto text = error.type();
	auto valid = false;
	const auto seconds = text.mid(text.lastIndexOf('_') + 1).toInt(&valid);
	return valid && seconds >= 0 ? (crl::time(seconds) + 1) * 1000 : 0;
}

class DeleteMineService final {
public:
	explicit DeleteMineService(not_null<Main::Session*> session);

	[[nodiscard]] DeleteMineProgress current() const {
		return _progress.current();
	}
	[[nodiscard]] rpl::producer<DeleteMineProgress> updates() const {
		return _progress.value();
	}
	[[nodiscard]] bool queued() const {
		return _queued.has_value();
	}
	[[nodiscard]] bool submit(DeleteMineRequest request, bool canQueue);
	void cancel();

private:
	enum class Step {
		Search,
		Delete,
		Admin,
		Reactions,
		Count,
	};

	void start(DeleteMineRequest request);
	void advance(Step step);
	void search();
	void deleteBatch();
	void deleteAdmin();
	void removeReactions();
	void recount();
	void finish(int remaining);
	void retry();
	void onError(Step step, const MTP::Error &error);
	void applyBatch(const QVector<MTPint> &ids);
	void applyAdminCompletion();
	void publish(DeleteMinePhase phase);
	[[nodiscard]] Step afterMessages() const;

	const not_null<Main::Session*> _session;
	MTP::Sender _api;
	QObject _countScope;
	rpl::variable<DeleteMineProgress> _progress;
	std::optional<DeleteMineRequest> _running;
	std::optional<DeleteMineRequest> _queued;
	std::deque<std::vector<int>> _batches;
	base::Timer _retry;
	base::Timer _linger;
	Step _next = Step::Search;
	crl::time _retryUntil = 0;
	int _cursor = 0;
	int _deleted = 0;
	bool _stopping = false;
	bool _failed = false;
};

DeleteMineService::DeleteMineService(not_null<Main::Session*> session)
: _session(session)
, _api(&session->mtp())
, _retry([=] { retry(); })
, _linger([=] {
	if (auto queued = std::exchange(_queued, std::nullopt)) {
		start(*queued);
	} else {
		_progress = DeleteMineProgress();
	}
}) {
}

bool DeleteMineService::submit(DeleteMineRequest request, bool canQueue) {
	if (!CanDeleteMine(request.peer) || request.count <= 0 || request.newestId <= 0) {
		return false;
	} else if (_running || _queued) {
		if (!canQueue || _queued) {
			return false;
		}
		_queued = request;
	} else {
		start(request);
	}
	return true;
}

void DeleteMineService::start(DeleteMineRequest request) {
	_linger.cancel();
	_running = request;
	_batches.clear();
	_cursor = _deleted = 0;
	_stopping = false;
	_failed = !CanDeleteMine(request.peer) || request.path != DeleteMineMethod(request);
	if (_failed) {
		finish(-1);
		return;
	}
	advance(request.path == DeleteMinePath::ChannelAdmin
		? Step::Admin
		: Step::Search);
}

void DeleteMineService::cancel() {
	if (!_running || _stopping) {
		return;
	}
	_stopping = true;
	publish(DeleteMinePhase::Stopping);
	if (_retry.isActive() && _next != Step::Count) {
		_retry.cancel();
		advance(Step::Count);
	}
}

void DeleteMineService::publish(DeleteMinePhase phase) {
	_progress = DeleteMineProgress{
		.peer = _running->peer,
		.total = _running->count,
		.deleted = std::min(_deleted, _running->count),
		.phase = phase,
	};
}

void DeleteMineService::advance(Step step) {
	_next = _stopping ? Step::Count : step;
	publish(_stopping ? DeleteMinePhase::Stopping : DeleteMinePhase::Running);
	switch (_next) {
	case Step::Search: search(); break;
	case Step::Delete: deleteBatch(); break;
	case Step::Admin: deleteAdmin(); break;
	case Step::Reactions: removeReactions(); break;
	case Step::Count: recount(); break;
	}
}

void DeleteMineService::search() {
	const auto request = *_running;
	_api.request(SearchMine(
		request,
		_cursor,
		kDeleteMineBatchSize
	)).done([=](const MTPmessages_Messages &result) {
		auto page = ReadPage(result, request, _cursor);
		if (!page.cursor) {
			advance(afterMessages());
		} else {
			_cursor = page.cursor;
			if (page.ids.empty()) {
				advance(Step::Search);
			} else {
				for (auto &batch : DeleteMineBatches(page.ids)) {
					_batches.push_back(std::move(batch));
				}
				advance(Step::Delete);
			}
		}
	}).fail([=](const MTP::Error &error) {
		if (!_stopping && RetryDeleteMineLocally(
				request.rules.content, request.localFilter, error.type())) {
			_running->localFilter = true;
			search();
		} else {
			onError(Step::Search, error);
		}
	}).handleFloodErrors().send();
}

void DeleteMineService::deleteBatch() {
	const auto peer = _running->peer;
	const auto ids = MTP_vector_from_range(_batches.front() | ranges::views::transform(
		[](int id) { return MTP_int(id); }
	));
	const auto done = [=](const MTPmessages_AffectedMessages &result) {
		_session->api().applyAffectedMessages(peer, result);
		applyBatch(ids.v);
		_deleted += int(ids.v.size());
		_batches.pop_front();
		advance(_batches.empty() ? Step::Search : Step::Delete);
	};
	const auto fail = [=](const MTP::Error &error) {
		onError(Step::Delete, error);
	};
	if (const auto channel = peer->asChannel()) {
		_api.request(MTPchannels_DeleteMessages(
			channel->inputChannel(),
			ids
		)).done(done).fail(fail).handleFloodErrors().send();
	} else {
		_api.request(MTPmessages_DeleteMessages(
			MTP_flags(MTPmessages_DeleteMessages::Flag::f_revoke),
			ids
		)).done(done).fail(fail).handleFloodErrors().send();
	}
}

void DeleteMineService::applyBatch(const QVector<MTPint> &ids) {
	const auto peer = _running->peer;
	auto &data = _session->data();
	auto items = std::vector<not_null<HistoryItem*>>();
	for (const auto &id : ids) {
		if (const auto item = data.message(peer, id.v)) {
			items.push_back(item);
		}
	}
	data.destroyMessagesWithCacheCleanup(items);
	data.sendHistoryChangeNotifications();
}

void DeleteMineService::deleteAdmin() {
	const auto peer = _running->peer;
	const auto channel = peer->asChannel();
	_api.request(MTPchannels_DeleteParticipantHistory(
		channel->inputChannel(),
		MTP_inputPeerSelf()
	)).done([=](const MTPmessages_AffectedHistory &result) {
		const auto offset = _session->api().applyAffectedHistory(peer, result);
		if (offset > 0) {
			advance(Step::Admin);
		} else {
			_deleted = _running->count;
			applyAdminCompletion();
			advance(afterMessages());
		}
	}).fail([=](const MTP::Error &error) {
		onError(Step::Admin, error);
	}).handleFloodErrors().send();
}

void DeleteMineService::applyAdminCompletion() {
	const auto peer = _running->peer;
	auto &data = _session->data();
	if (const auto history = data.historyLoaded(peer)) {
		auto items = std::vector<not_null<HistoryItem*>>();
		for (const auto id : history->collectMessagesFromParticipantToDelete(
				_session->user())) {
			if (const auto item = data.message(peer, id); item && item->isRegular()) {
				items.push_back(item);
			}
		}
		data.destroyMessagesWithCacheCleanup(items);
		data.sendHistoryChangeNotifications();
		history->requestChatListMessage();
	}
}

DeleteMineService::Step DeleteMineService::afterMessages() const {
	return (_running->removeReactions && _running->rules.unfiltered()
		&& _running->range.all() && !_running->topicRoot)
		? Step::Reactions
		: Step::Count;
}

void DeleteMineService::removeReactions() {
	const auto peer = _running->peer;
	if (!CanDeleteMineReactions(peer)) {
		_failed = true;
		advance(Step::Count);
		return;
	}
	_api.request(MTPmessages_DeleteParticipantReactions(
		peer->input(),
		MTP_inputPeerSelf()
	)).done([=](const MTPBool &result) {
		if (mtpIsTrue(result)) {
			_session->data().removeReactionsFromParticipant(
				peer, {}, _session->user(), {}, {});
		} else {
			_failed = true;
		}
		advance(Step::Count);
	}).fail([=](const MTP::Error &error) {
		onError(Step::Reactions, error);
	}).handleFloodErrors().send();
}

void DeleteMineService::recount() {
	CountDeleteMine(
		&_countScope,
		*_running,
		false,
		[=](int count) { finish(count); },
		[=] { finish(-1); });
}

void DeleteMineService::onError(Step step, const MTP::Error &error) {
	if (_stopping && step != Step::Count) {
		advance(Step::Count);
	} else if (const auto delay = FloodDelay(error)) {
		_next = step;
		publish(_stopping ? DeleteMinePhase::Stopping : DeleteMinePhase::Waiting);
		_retryUntil = crl::now() + delay;
		retry();
	} else if (step == Step::Delete
		&& (error.type() == u"MESSAGE_DELETE_FORBIDDEN"_q
			|| error.type() == u"MSG_ID_INVALID"_q
			|| error.type() == u"MESSAGE_ID_INVALID"_q)) {
		auto batch = std::move(_batches.front());
		_batches.pop_front();
		if (batch.size() > 1) {
			auto [first, second] = SplitDeleteMineBatch(batch);
			_batches.push_front(std::move(second));
			_batches.push_front(std::move(first));
		}
		advance(_batches.empty() ? Step::Search : Step::Delete);
	} else {
		_failed = true;
		advance(Step::Count);
	}
}

void DeleteMineService::retry() {
	if (const auto slice = DeleteMineTimerSlice(_retryUntil - crl::now())) {
		_retry.callOnce(slice);
	} else {
		advance(_next);
	}
}

void DeleteMineService::finish(int remaining) {
	const auto request = *_running;
	const auto deleted = remaining >= 0
		? std::clamp(request.count - remaining, 0, request.count)
		: std::min(_deleted, request.count);
	_running.reset();
	_batches.clear();
	_progress = DeleteMineProgress{
		.peer = request.peer,
		.total = request.count,
		.deleted = deleted,
		.remaining = remaining,
		.phase = _stopping
			? DeleteMinePhase::Stopped
			: (_failed || remaining != 0)
			? DeleteMinePhase::Failed
			: DeleteMinePhase::Deleted,
	};
	_linger.callOnce(kResultTime);
}

std::map<Main::Session*, std::unique_ptr<DeleteMineService>> Sessions;

[[nodiscard]] DeleteMineService &Service(not_null<Main::Session*> session) {
	const auto key = session.get();
	auto &service = Sessions[key];
	if (!service) {
		service = std::make_unique<DeleteMineService>(session);
		session->lifetime().add([=] { Sessions.erase(key); });
	}
	return *service;
}

} // namespace

bool CanDeleteMine(PeerData *peer) {
	if (!peer) {
		return false;
	} else if (const auto chat = peer->asChat()) {
		return chat->amIn() && !chat->migrateTo();
	}
	const auto channel = peer->asMegagroup();
	return channel && channel->amIn();
}

bool CanDeleteMineReactions(not_null<PeerData*> peer) {
	if (const auto channel = peer->asMegagroup()) {
		return channel->canDeleteMessages();
	} else if (const auto chat = peer->asChat()) {
		return chat->canDeleteMessages();
	}
	return false;
}

DeleteMinePath DeleteMineMethod(const DeleteMineRequest &request) {
	return ChooseDeleteMinePath(
		request.peer->isMegagroup(),
		CanDeleteMineReactions(request.peer),
		request.range,
		!request.topicRoot && request.rules.unfiltered());
}

void CountDeleteMine(
		not_null<QObject*> owner,
		DeleteMineRequest filter,
		bool stopAtFirst,
		Fn<void(int)> done,
		Fn<void()> fail) {
	new MineScanner(owner, filter, stopAtFirst, false, [done = std::move(done)](
			const DeleteMineScan &scan,
			bool finished) {
		if (finished) {
			done(scan.count);
		}
	}, std::move(fail));
}

void PreviewDeleteMine(
		not_null<QObject*> owner,
		DeleteMineRequest filter,
		bool collectExamples,
		Fn<void(const DeleteMineScan &, bool)> update,
		Fn<void()> fail) {
	new MineScanner(owner, filter, false, collectExamples, std::move(update), std::move(fail));
}

DeleteMineProgress DeleteMineCurrent(not_null<Main::Session*> session) {
	return Service(session).current();
}

rpl::producer<DeleteMineProgress> DeleteMineUpdates(
		not_null<Main::Session*> session) {
	return Service(session).updates();
}

bool HasQueuedDeleteMine(not_null<Main::Session*> session) {
	return Service(session).queued();
}

bool SubmitDeleteMine(DeleteMineRequest request, bool canQueue) {
	return Service(&request.peer->session()).submit(request, canQueue);
}

void CancelDeleteMine(not_null<Main::Session*> session) {
	Service(session).cancel();
}

} // namespace Purple
