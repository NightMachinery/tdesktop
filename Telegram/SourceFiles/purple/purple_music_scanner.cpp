#include "purple/purple_music_scanner.h"

#include "apiwrap.h"
#include "base/timer.h"
#include "core/application.h"
#include "data/data_chat_filters.h"
#include "data/data_folder.h"
#include "data/data_peer.h"
#include "data/data_session.h"
#include "history/history.h"
#include "history/history_item.h"
#include "history/history_item_helpers.h"
#include "main/main_account.h"
#include "main/main_session.h"
#include "mtproto/facade.h"
#include "mtproto/mtp_instance.h"
#include "mtproto/sender.h"
#include "purple/purple_music_source_roster.h"
#include "storage/storage_account.h"

#include <QtCore/QDateTime>
#include <deque>
#include <set>

namespace Purple {
namespace {

constexpr auto kScanRetryPref = "purple.music.scan-retry";
constexpr auto kSearchPageSize = 100;
constexpr auto kRefreshDelay = crl::time(180);
constexpr auto kConnectionPollDelay = crl::time(1500);
constexpr auto kStartDelay = crl::time(2000);

bool IsOfflineState(const Main::Session &session) {
	const auto state = session.account().mtp().dcstate();
	return state == MTP::ConnectingState
		|| state == MTP::DisconnectedState
		|| state < 0;
}

struct Scan {
	MusicSourceCursor saved;
	qint64 offset = 0;
	qint64 newest = 0;
	bool head = false;
};

class MusicScanner final : public QObject {
public:
	explicit MusicScanner(Main::Session &owner);
	void refresh(bool force = false);
	MusicScanState state;
	rpl::event_stream<bool> changes;

private:
	Main::Session &session() const { return _session; }
	bool current() const {
		return !Core::App().passcodeLocked()
			&& !session().account().loggingOut()
			&& session().account().maybeSession() == &session();
	}
	FilterId folder() const { return MusicSourceFolder(&session()); }
	bool inRoster(quint64 peer) const;
	bool rosterCurrent() const;
	void reset();
	void updateStatus();
	void requestMissingDialogs();
	void pollConnection();
	void addBackfill(MusicSourceCursor cursor);
	void scan();
	void advance(Scan next, const MTPmessages_Messages &result);

	Main::Session &_session;
	MusicScanPacer _pacer;
	quint64 _retryPeer = 0;
	uint64_t _route = 0;
	MTP::Sender _api;
	base::Timer _refreshTimer;
	base::Timer _connectionTimer;
	base::Timer _scanTimer;
	mtpRequestId _request = 0;
	FilterId _folder = 0;
	QString _folderName;
	std::optional<MusicIndexScope> _scope;
	std::vector<quint64> _peers;
	std::deque<Scan> _pending;
	bool _scanIncomplete = false;
	bool _configuring = false;
	bool _waitingMainDialogs = false;
	bool _waitingArchiveDialogs = false;
	bool _savingPage = false;
	bool _offline = false;
	int _loadedMainDialogs = 0;
	int _loadedArchiveDialogs = 0;
	int _dialogStallTicks = 0;
	int _chatsToScan = 0;
	std::set<quint64> _completedPeers;
	std::set<quint64> _failedPeers;
	int _serverSearchErrors = 0;
	QString _lastServerError;
	int _localWriteErrors = 0;
	QString _indexError;
	int _messagesInspected = 0;
	int _tracksIndexedInScan = 0;
	int _skippedProtected = 0;
	int _skippedUnsupported = 0;
	int _skippedInvalid = 0;

};

MusicScanner::MusicScanner(Main::Session &owner)
: _session(owner)
, _api(&owner.mtp())
, _refreshTimer([=] { refresh(); })
, _connectionTimer([=] { pollConnection(); })
, _scanTimer([=] { scan(); }) {
	const auto saved = owner.local().readPref<QString>(kScanRetryPref);
	const auto until = saved.section(u' ', 0, 0).toLongLong();
	_pacer.restore(crl::now(), until - QDateTime::currentMSecsSinceEpoch());
	_retryPeer = saved.section(u' ', 1, 1).toULongLong();
	const auto &data = owner.data();
	const auto schedule = [=] {
		if (folder() > 0 && !_refreshTimer.isActive()) {
			_refreshTimer.callOnce(kRefreshDelay);
		}
	};
	rpl::merge(
		data.chatsFilters().changed(),
		data.chatsListChanges() | rpl::to_empty,
		data.chatsListLoadedEvents() | rpl::to_empty
	) | rpl::on_next(schedule, owner.lifetime());
	Core::App().passcodeLockChanges() | rpl::on_next([=](bool locked) {
		if (locked) {
			reset();
			updateStatus();
		} else {
			schedule();
		}
	}, owner.lifetime());
	if (folder() > 0) _refreshTimer.callOnce(kStartDelay);
}

bool MusicScanner::inRoster(quint64 peer) const {
	return ranges::contains(_peers, peer);
}

bool MusicScanner::rosterCurrent() const {
	if (!current() || folder() != _folder) return false;
	auto &data = session().data();
	const auto &filters = data.chatsFilters().list();
	const auto filter = std::ranges::find(filters, _folder, &Data::ChatFilter::id);
	if (filter == filters.end()) return false;
	const auto peers = CaptureMusicSourceRoster(data, *filter);
	return peers && *peers == _peers;
}

void MusicScanner::reset() {
	++_route;
	_connectionTimer.cancel();
	_scanTimer.cancel();
	_savingPage = false;
	_scope.reset();
	_pending.clear();
	_scanIncomplete = false;
	_configuring = false;
	_waitingMainDialogs = false;
	_waitingArchiveDialogs = false;
	_loadedMainDialogs = 0;
	_loadedArchiveDialogs = 0;
	_dialogStallTicks = 0;
	_chatsToScan = 0;
	_completedPeers.clear();
	_failedPeers.clear();
	_serverSearchErrors = 0;
	_lastServerError.clear();
	_localWriteErrors = 0;
	_indexError.clear();
	_messagesInspected = 0;
	_tracksIndexedInScan = 0;
	_skippedProtected = 0;
	_skippedUnsupported = 0;
	_skippedInvalid = 0;
	if (_request) _api.request(base::take(_request)).cancel();
}

void MusicScanner::refresh(bool force) {
	if (!current()) {
		reset();
		updateStatus();
		return;
	}
	_offline = IsOfflineState(session());
	auto &data = session().data();
	auto &filters = data.chatsFilters();
	const auto selected = folder();
	const auto &list = filters.list();
	const auto filter = std::ranges::find(list, selected, &Data::ChatFilter::id);
	if (selected > 0 && !filters.loaded()) filters.load();
	if (!filters.loaded() || selected <= 0
		|| Data::IsPurpleView(selected) || filter == list.end()) {
		reset();
		_folder = 0;
		_folderName.clear();
		_peers.clear();
		updateStatus();
		return;
	}
	_folderName = filter->titleText().text;
	auto roster = InspectMusicSourceRoster(data, *filter);
	if (!roster.ready) {
		reset();
		_folder = selected;
		_peers.clear();
		_waitingMainDialogs = roster.waitingMainDialogs;
		_waitingArchiveDialogs = roster.waitingArchiveDialogs;
		_loadedMainDialogs = roster.loadedMainDialogs;
		_loadedArchiveDialogs = roster.loadedArchiveDialogs;
		updateStatus();
		requestMissingDialogs();
		return;
	}
	const auto sameSource = _folder == selected && _peers == roster.peers
		&& !_waitingMainDialogs && !_waitingArchiveDialogs;
	if (sameSource && (_configuring || (!force && _scope))) {
		updateStatus();
		return;
	}
	reset();
	_folder = selected;
	_peers = roster.peers;
	_configuring = true;
	updateStatus();
	const auto route = _route;
	ConfigureMusicIndex(&session(), selected, std::move(roster.peers),
		crl::guard(this, [=](MusicIndexConfigureResult result) {
			if (!current() || _route != route || folder() != selected) return;
			_configuring = false;
			if (!result.roster) {
				_indexError = result.error.isEmpty()
					? u"could not open local index"_q
					: result.error;
				updateStatus();
				return;
			}
			_indexError.clear();
			_scope = result.roster->scope;
			updateStatus();
			auto queuedPeers = std::set<quint64>();
			for (const auto &cursor : result.roster->sources) {
				if (!inRoster(cursor.peer)) continue;
				if (cursor.latest) {
					_pending.push_back({
						.saved = cursor,
						.offset = cursor.headBefore.value_or(0),
						.newest = cursor.headNewest.value_or(0),
						.head = true,
					});
					queuedPeers.insert(cursor.peer);
				} else if (!cursor.complete) {
					addBackfill(cursor);
					queuedPeers.insert(cursor.peer);
				}
			}
			_chatsToScan = int(queuedPeers.size());
			const auto retry = std::ranges::find_if(_pending, [&](const Scan &scan) {
				return scan.saved.peer == _retryPeer;
			});
			if (retry != _pending.end()) {
				std::rotate(_pending.begin(), retry, std::next(retry));
			}
			scan();
		}));
}

void MusicScanner::addBackfill(MusicSourceCursor cursor) {
	if (!cursor.complete) {
		_pending.push_back({ .saved = cursor, .offset = cursor.before.value_or(0) });
	}
}

void MusicScanner::scan() {
	if (!current() || !_scope || _request || _savingPage) {
		return;
	}
	if (!rosterCurrent()) {
		refresh();
		return;
	}
	while (!_pending.empty() && !inRoster(_pending.front().saved.peer)) {
		_pending.pop_front();
	}
	_offline = IsOfflineState(session());
	if (_pending.empty()) {
		updateStatus();
		return;
	}
	if (_offline) {
		updateStatus();
		return;
	}
	const auto now = crl::now();
	if (const auto delay = _pacer.delay(now)) {
		_scanTimer.callOnce(std::min(delay, qint64(60000)));
		updateStatus();
		return;
	}
	_pacer.sent(now);
	const auto next = _pending.front();
	_pending.pop_front();
	const auto peer = session().data().peer(PeerId(uint64(next.saved.peer)));
	const auto route = _route;
	_request = _api.request(MTPmessages_Search(
		MTP_flags(0),
		peer->input(),
		MTP_string(),
		MTP_inputPeerEmpty(),
		MTPInputPeer(),
		MTPVector<MTPReaction>(),
		MTP_int(0),
		MTP_inputMessagesFilterMusic(),
		MTP_int(0),
		MTP_int(0),
		MTP_int(next.offset),
		MTP_int(0),
		MTP_int(kSearchPageSize),
		MTP_int(0),
		MTP_int(next.head ? next.saved.latest.value_or(0) : 0),
		MTP_long(0)
	)).done([=](const MTPmessages_Messages &result) {
		if (_route != route) return;
		_request = 0;
		_offline = IsOfflineState(session());
		_pacer.succeeded();
		if (rosterCurrent() && inRoster(next.saved.peer)) {
			advance(next, result);
		} else {
			refresh();
		}
	}).fail([=](const MTP::Error &error) {
		if (_route != route) return;
		_request = 0;
		_offline = IsOfflineState(session());
		if (const auto delay = _pacer.retry(
				crl::now(), error.code(), error.type())) {
			_pending.push_front(next);
			_retryPeer = next.saved.peer;
			const auto until = QDateTime::currentMSecsSinceEpoch() + delay;
			session().local().writePref<QString>(kScanRetryPref,
				QString::number(until) + u' ' + QString::number(next.saved.peer));
			scan();
			return;
		}
		_scanIncomplete = true;
		_failedPeers.insert(next.saved.peer);
		++_serverSearchErrors;
		if (!error.type().isEmpty()) {
			_lastServerError = error.type();
		}
		if (next.head) addBackfill(next.saved);
		scan();
	}).handleAllErrors().send();
	updateStatus();
}

void MusicScanner::advance(Scan next, const MTPmessages_Messages &result) {
	const auto route = _route;
	auto &data = session().data();
	const auto peer = PeerId(uint64(next.saved.peer));
	auto rows = std::vector<MusicIndexEntry>();
	auto oldest = qint64(0);
	auto anyMessages = false;
	auto boundary = false;
	const auto floor = next.head ? next.saved.latest.value_or(0) : 0;
	result.match([&](const MTPDmessages_messagesNotModified &) {
		anyMessages = true;
	}, [&](const auto &page) {
		data.processUsers(page.vusers());
		data.processChats(page.vchats());
		data.processMessages(page.vmessages().v, NewMessageType::Existing);
		anyMessages = !page.vmessages().v.empty();
		for (const auto &message : page.vmessages().v) {
			const auto id = IdFromMessage(message);
			if (PeerFromMessage(message) != peer || !id) continue;
			if (id.bare <= floor) {
				boundary = true;
				continue;
			}
			if (next.offset && id.bare >= next.offset) continue;
			if (!oldest || id.bare < oldest) oldest = id.bare;
			next.newest = std::max(next.newest, qint64(id.bare));
			if (const auto item = data.message(FullMsgId(peer, id))) {
				++_messagesInspected;
				auto inspected = InspectMusicIndexEntry(item);
				if (inspected.entry) {
					rows.push_back(std::move(*inspected.entry));
				} else {
					switch (inspected.skip) {
					case MusicSkipReason::ProtectedContent:
						++_skippedProtected;
						break;
					case MusicSkipReason::InvalidMetadata:
						++_skippedInvalid;
						break;
					default:
						++_skippedUnsupported;
						break;
					}
				}
			}
		}
	});
	if (_route != route || !_scope) return;
	if (!rosterCurrent()) {
		refresh();
		return;
	}
	if (!oldest && anyMessages && !boundary) {
		_scanIncomplete = true;
		_failedPeers.insert(next.saved.peer);
		++_serverSearchErrors;
		if (_lastServerError.isEmpty()) {
			_lastServerError = u"unrecognized search response"_q;
		}
		scan();
		return;
	}
	const auto finished = boundary || !anyMessages;
	auto saved = next.saved;
	if (next.head) {
		if (finished) {
			if (next.newest) saved.latest = next.newest;
			saved.headBefore.reset();
			saved.headNewest.reset();
		} else {
			saved.headBefore = oldest;
			saved.headNewest = next.newest;
		}
	} else {
		if (oldest) saved.before = oldest;
		if (next.newest && !saved.latest) saved.latest = next.newest;
		saved.complete = finished;
	}
	const auto hasTracks = !rows.empty();
	const auto savedCount = int(rows.size());
	_savingPage = true;
	SaveMusicIndexPage(&session(), *_scope, next.saved, saved, std::move(rows),
		crl::guard(this, [=](MusicIndexSaveResult saveResult) mutable {
			if (_route != route || !current() || folder() != _folder) return;
			_savingPage = false;
			if (!saveResult.ok) {
				_scanIncomplete = true;
				_failedPeers.insert(next.saved.peer);
				++_localWriteErrors;
				if (!saveResult.error.isEmpty()) {
					_lastServerError = saveResult.error;
				}
			} else {
				if (_retryPeer == saved.peer) {
					_retryPeer = 0;
					session().local().clearPref(kScanRetryPref);
				}
				_tracksIndexedInScan += savedCount;
				if (!finished) {
					next.saved = saved;
					next.offset = oldest;
					_pending.push_back(next);
				} else if (next.head) {
					addBackfill(saved);
					if (saved.complete) {
						_completedPeers.insert(next.saved.peer);
					}
				} else {
					_completedPeers.insert(next.saved.peer);
				}
			}
			if (saveResult.ok && hasTracks) changes.fire(true);
			scan();
		}));
}

void MusicScanner::updateStatus() {
	const auto &filters = session().data().chatsFilters();
	const auto selected = folder();
	const auto &list = filters.list();
	const auto filter = std::ranges::find(list, selected, &Data::ChatFilter::id);
	auto snapshot = MusicDiagnosticsSnapshot{
		.filtersLoaded = filters.loaded(),
		.folderSelected = selected > 0 && !Data::IsPurpleView(selected),
		.folderExists = filter != list.end(),
		.folderName = (filter != list.end()) ? filter->titleText().text : _folderName,
		.waitingMainDialogs = _waitingMainDialogs,
		.waitingArchiveDialogs = _waitingArchiveDialogs,
		.loadedMainDialogs = _loadedMainDialogs,
		.loadedArchiveDialogs = _loadedArchiveDialogs,
		.offline = _offline,
		.totalChatsInFolder = int(_peers.size()),
		.configuring = _configuring,
		.scanning = _request != 0 || _savingPage || !_pending.empty(),
		.chatsToScan = _chatsToScan,
		.chatsScanned = int(_completedPeers.size()),
		.retrySeconds = _pacer.retrySeconds(crl::now()),
		.chatsFailed = int(_failedPeers.size()),
		.serverSearchErrors = _serverSearchErrors,
		.lastServerError = _lastServerError,
		.localWriteErrors = _localWriteErrors,
		.indexError = _indexError,
		.messagesInspected = _messagesInspected,
		.tracksIndexedInScan = _tracksIndexedInScan,
		.skippedProtected = _skippedProtected,
		.skippedUnsupported = _skippedUnsupported,
		.skippedInvalid = _skippedInvalid,
		.scanIncomplete = _scanIncomplete,
	};
	state.diagnostics = snapshot;
	state.scope = _scope;
	if (state.route != _route) {
		state.route = _route;
		state.peers = _peers;
		state.folder = _folder;
	}
	changes.fire(false);
	const auto shouldPollConnection = (current() && selected > 0 && !snapshot.filtersLoaded)
		|| snapshot.waitingMainDialogs
		|| snapshot.waitingArchiveDialogs
		|| snapshot.configuring
		|| snapshot.scanning
		|| (snapshot.offline && selected > 0 && current());
	if (shouldPollConnection) {
		if (!_connectionTimer.isActive()) {
			_connectionTimer.callEach(kConnectionPollDelay);
		}
	} else {
		_connectionTimer.cancel();
	}
}

void MusicScanner::requestMissingDialogs() {
	auto &data = session().data();
	if (_waitingMainDialogs && !data.chatsListLoaded()) {
		session().api().requestDialogs(nullptr);
	}
	if (_waitingArchiveDialogs) {
		if (const auto archive = data.folderLoaded(Data::Folder::kId)
			; archive && !data.chatsListLoaded(archive)) {
			session().api().requestDialogs(archive);
		}
	}
}

void MusicScanner::pollConnection() {
	if (!current()) {
		_connectionTimer.cancel();
		return;
	}
	const auto offline = IsOfflineState(session());
	const auto offlineChanged = (offline != _offline);
	_offline = offline;
	if (offlineChanged || _pacer.retrySeconds(crl::now()) > 0) {
		updateStatus();
	}
	if (_offline) {
		_dialogStallTicks = 0;
		return;
	}
	if (offlineChanged) scan();
	auto &data = session().data();
	if (!data.chatsFilters().loaded()) {
		if (++_dialogStallTicks >= 3) {
			_dialogStallTicks = 0;
			data.chatsFilters().load();
		}
		return;
	}
	if (!_waitingMainDialogs && !_waitingArchiveDialogs) {
		_dialogStallTicks = 0;
		return;
	}
	const auto archive = data.folderLoaded(Data::Folder::kId);
	const auto mainDone = !_waitingMainDialogs || data.chatsListLoaded();
	const auto archiveDone = !_waitingArchiveDialogs
		|| !archive
		|| data.chatsListLoaded(archive);
	if (mainDone && archiveDone) {
		_dialogStallTicks = 0;
		refresh();
		return;
	}
	const auto mainCount = int(data.chatsList(nullptr)->indexed()->size());
	const auto archiveCount = archive
		? int(data.chatsList(archive)->indexed()->size())
		: 0;
	if (mainCount != _loadedMainDialogs || archiveCount != _loadedArchiveDialogs) {
		_loadedMainDialogs = mainCount;
		_loadedArchiveDialogs = archiveCount;
		_dialogStallTicks = 0;
		updateStatus();
		requestMissingDialogs();
	} else if (++_dialogStallTicks >= 3) {
		_dialogStallTicks = 0;
		requestMissingDialogs();
	}
}

std::map<Main::Session*, MusicScanner*> Scanners;

MusicScanner &Scanner(Main::Session &session) {
	auto &scanner = Scanners[&session];
	if (!scanner) {
		scanner = session.lifetime().make_state<MusicScanner>(session);
		session.lifetime().add([key = &session] { Scanners.erase(key); });
	}
	return *scanner;
}

} // namespace

void StartMusicScan(Main::Session &session) {
	Scanner(session);
}

void RefreshMusicScan(Main::Session &session, bool force) {
	Scanner(session).refresh(force);
}

const MusicScanState &MusicScan(Main::Session &session) {
	return Scanner(session).state;
}

rpl::producer<bool> MusicScanChanges(Main::Session &session) {
	return Scanner(session).changes.events();
}

} // namespace Purple
