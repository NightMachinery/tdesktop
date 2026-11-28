#include "purple/purple_delete_mine.h"

#include "apiwrap.h"
#include "base/timer.h"
#include "data/data_channel.h"
#include "data/data_chat.h"
#include "data/data_session.h"
#include "data/data_user.h"
#include "history/history.h"
#include "history/history_item.h"
#include "main/main_session.h"

#include <deque>
#include <map>

namespace Purple {
namespace {

constexpr auto kResultTime = crl::time(5000);

[[nodiscard]] MTPmessages_Search SearchMine(
		not_null<PeerData*> peer,
		DeleteMineRange range,
		int cursor,
		int limit) {
	return MTPmessages_Search(
		MTP_flags(MTPmessages_Search::Flag::f_from_id),
		peer->input(),
		MTP_string(QString()),
		MTP_inputPeerSelf(),
		MTP_inputPeerEmpty(),
		MTP_vector<MTPReaction>(),
		MTP_int(0), // top_msg_id
		MTP_inputMessagesFilterEmpty(),
		MTP_int(range.after),
		MTP_int(range.before),
		MTP_int(cursor),
		MTP_int(0), // add_offset
		MTP_int(limit),
		MTP_int(0), // max_id
		MTP_int(0), // min_id
		MTP_long(0));
}

struct SearchPage {
	int cursor = 0;
	std::vector<int> ids;
};

[[nodiscard]] SearchPage ReadPage(
		const MTPmessages_Messages &result,
		const DeleteMineRequest &request,
		int cursor) {
	auto page = SearchPage();
	const auto self = request.peer->session().userPeerId();
	result.match([](const MTPDmessages_messagesNotModified &) {
	}, [&](const auto &data) {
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
			if (id > 0 && (!cursor || id < cursor)
				&& peerFromMTP(entry.vpeer_id()) == request.peer->id
				&& from && peerFromMTP(*from) == self
				&& request.range.contains(entry.vdate().v)) {
				page.ids.push_back(id);
			}
		}
	});
	ranges::sort(page.ids);
	page.ids.erase(std::unique(page.ids.begin(), page.ids.end()), page.ids.end());
	return page;
}

class MineCounter final : public QObject {
public:
	MineCounter(
		not_null<QObject*> owner,
		not_null<PeerData*> peer,
		DeleteMineRange range,
		bool stopAtFirst,
		Fn<void(int)> done,
		Fn<void()> fail);

private:
	void next();

	const DeleteMineRequest _filter;
	const bool _stopAtFirst;
	MTP::Sender _api;
	Fn<void(int)> _done;
	Fn<void()> _fail;
	int _cursor = 0;
	int _count = 0;
};

MineCounter::MineCounter(
		not_null<QObject*> owner,
		not_null<PeerData*> peer,
		DeleteMineRange range,
		bool stopAtFirst,
		Fn<void(int)> done,
		Fn<void()> fail)
: QObject(owner)
, _filter{ peer, range }
, _stopAtFirst(stopAtFirst)
, _api(&peer->session().mtp())
, _done(std::move(done))
, _fail(std::move(fail)) {
	next();
}

void MineCounter::next() {
	_api.request(SearchMine(
		_filter.peer,
		_filter.range,
		_cursor,
		_stopAtFirst ? 1 : kDeleteMineBatchSize
	)).done([=](const MTPmessages_Messages &result) {
		const auto page = ReadPage(result, _filter, _cursor);
		_count += int(page.ids.size());
		if (page.cursor && (!_stopAtFirst || !_count)) {
			_cursor = page.cursor;
			next();
		} else {
			const auto count = _count;
			auto done = std::move(_done);
			deleteLater();
			done(count);
		}
	}).fail([=] {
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
	if (!CanDeleteMine(request.peer) || request.count <= 0) {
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
	_failed = !CanDeleteMine(request.peer)
		|| request.path != DeleteMineMethod(request.peer, request.range);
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
		request.peer,
		request.range,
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
		onError(Step::Search, error);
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
	return _running->removeReactions ? Step::Reactions : Step::Count;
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
		_running->peer,
		_running->range,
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

DeleteMinePath DeleteMineMethod(
		not_null<PeerData*> peer,
		DeleteMineRange range) {
	return ChooseDeleteMinePath(
		peer->isMegagroup(),
		CanDeleteMineReactions(peer),
		range);
}

void CountDeleteMine(
		not_null<QObject*> owner,
		not_null<PeerData*> peer,
		DeleteMineRange range,
		bool stopAtFirst,
		Fn<void(int)> done,
		Fn<void()> fail) {
	new MineCounter(
		owner, peer, range, stopAtFirst, std::move(done), std::move(fail));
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
