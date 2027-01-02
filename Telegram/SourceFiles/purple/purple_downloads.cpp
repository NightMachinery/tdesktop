#include "purple/purple_downloads.h"

#include "purple/purple_low_data_flag.h"
#include "purple/hooks/downloads.h"
#include "purple/purple_download_pick.h"

#include "apiwrap.h"
#include "main/main_session.h"
#include "media/streaming/media_streaming_loader_mtproto.h"
#include "mtproto/facade.h"
#include "mtproto/mtp_instance.h"
#include "storage/download_manager_mtproto.h"
#include "storage/file_download_mtproto.h"

#include <map>
#include <set>

namespace Purple {
namespace {

constexpr auto kFairShare = 4;
constexpr auto kStarvedAfter = crl::time(2000);
constexpr auto kWatchInterval = crl::time(10000);
constexpr auto kStalledAfter = crl::time(30000);

// A part of 128 KB at 2 KB/s takes a minute.
constexpr auto kStalledAfterLow = crl::time(180000);

using Manager = Storage::DownloadManagerMtproto;
using Task = Storage::DownloadMtprotoTask;

struct DcWatch {
	crl::time lastSend = 0;
	int sends = 0;
};

struct ManagerWatch {
	explicit ManagerWatch(not_null<Manager*> manager)
	: timer([=] { DownloadScheduler::Watch(manager); }) {
	}

	base::Timer timer;
	std::map<MTP::DcId, DcWatch> dcs;
	std::map<const Task*, crl::time> served;
};

std::map<const Manager*, std::unique_ptr<ManagerWatch>> Watches;

[[nodiscard]] bool IsCover(not_null<const Task*> task) {
	return v::is<AudioAlbumThumbLocation>(task->location().data);
}

ManagerWatch &WatchFor(not_null<Manager*> manager) {
	auto &watch = Watches[manager.get()];
	if (!watch) {
		watch = std::make_unique<ManagerWatch>(manager);
		watch->timer.callEach(kWatchInterval);
		manager->api().session().lifetime().add([key = manager.get()] {
			Watches.erase(key);
		});
	}
	return *watch;
}

} // namespace

int DownloadScheduler::CoversWaiting(
		not_null<Manager*> manager,
		MTP::DcId dcId) {
	return CoversInFlight(
		manager->_queues[dcId]._tasks,
		[](const auto &enqueued) { return IsCover(enqueued.task); },
		[](const auto &enqueued) { return enqueued.task->haveSentRequests(); });
}

Task *DownloadScheduler::Next(
		not_null<Manager*> manager,
		MTP::DcId dcId,
		bool onlyHighestPriority) {
	auto &queue = manager->_queues[dcId];
	auto &watch = WatchFor(manager);
	auto &dc = watch.dcs[dcId];
	const auto now = crl::now();
	const auto coversAllowed = (CoversWaiting(manager, dcId)
		< kMaxCoversInFlight);
	auto result = (Task*)nullptr;
	if (++dc.sends % kFairShare == 0) {
		auto longest = kStarvedAfter - 1;
		for (const auto &enqueued : queue._tasks) {
			const auto task = enqueued.task.get();
			const auto since = watch.served.try_emplace(task, now).first->second;
			if (now - since > longest
				&& (coversAllowed || !IsCover(task))
				&& task->readyToLoadPart()) {
				longest = now - since;
				result = task;
			}
		}
	}
	if (!result && coversAllowed) {
		result = queue.nextTask(onlyHighestPriority);
	} else if (!result) {
		const auto i = PickWithoutCovers(
			queue._tasks,
			onlyHighestPriority,
			[](const auto &enqueued) { return IsCover(enqueued.task); },
			[](const auto &enqueued) {
				return enqueued.task->readyToLoadPart();
			});
		result = (i != end(queue._tasks)) ? i->task.get() : nullptr;
	}
	if (result) {
		watch.served[result] = now;
		dc.lastSend = now;
	}
	return result;
}

void DownloadScheduler::Watch(not_null<Manager*> manager) {
	auto &watch = WatchFor(manager);
	auto queued = std::set<const Task*>();
	for (const auto &[dcId, queue] : manager->_queues) {
		for (const auto &enqueued : queue._tasks) {
			queued.emplace(enqueued.task.get());
		}
	}
	std::erase_if(watch.served, [&](const auto &entry) {
		return !queued.contains(entry.first);
	});
	auto &instance = manager->api().instance();
	const auto online = (instance.dcstate() == MTP::ConnectedState);
	const auto now = crl::now();
	for (auto &[dcId, queue] : manager->_queues) {
		auto &dc = watch.dcs[dcId];
		if (!dc.lastSend) dc.lastSend = now;
		const auto balance = manager->_balanceData.find(dcId);
		// Covers that wait for Telegram's limit are not a stuck connection.
		const auto covers = CoversWaiting(manager, dcId);
		const auto coversWait = (covers >= kMaxCoversInFlight);
		const auto inFlight = ((balance != end(manager->_balanceData))
			? balance->second.totalRequested
			: 0) - (coversWait ? (covers * Storage::kDownloadPartSize) : 0);
		auto ready = 0;
		for (const auto &enqueued : queue._tasks) {
			ready += ((!coversWait || !IsCover(enqueued.task))
				&& enqueued.task->readyToLoadPart()) ? 1 : 0;
		}
		if (!online || (!inFlight && !ready)) {
			dc.lastSend = now;
			continue;
		} else if (now - dc.lastSend < LowDataOr(kStalledAfterLow, kStalledAfter)) {
			continue;
		}
		LOG(("Purple Downloads: %1").arg(Describe(manager, dcId, now)));
		dc.lastSend = now;
		if (inFlight && balance != end(manager->_balanceData)) {
			const auto sessions = int(balance->second.sessions.size());
			for (auto i = 0; i != sessions; ++i) {
				instance.restart(MTP::downloadDcId(dcId, i));
			}
		}
		manager->checkSendNext(dcId, queue);
	}
}

QString DownloadScheduler::Describe(
		not_null<Manager*> manager,
		MTP::DcId dcId,
		crl::time now) {
	const auto &watch = WatchFor(manager);
	const auto &queue = manager->_queues[dcId];
	auto byPriority = std::map<int, int>();
	auto streams = 0;
	auto files = 0;
	auto ready = 0;
	auto oldest = crl::time(0);
	for (const auto &enqueued : queue._tasks) {
		const auto task = enqueued.task.get();
		++byPriority[enqueued.priority];
		if (dynamic_cast<Media::Streaming::LoaderMtproto*>(task)) {
			++streams;
		} else if (dynamic_cast<mtpFileLoader*>(task)) {
			++files;
		}
		ready += task->readyToLoadPart() ? 1 : 0;
		if (const auto i = watch.served.find(task); i != end(watch.served)) {
			oldest = std::max(oldest, now - i->second);
		}
	}
	auto priorities = QStringList();
	for (auto i = byPriority.rbegin(); i != byPriority.rend(); ++i) {
		priorities.push_back(u"p%1:%2"_q.arg(i->first).arg(i->second));
	}
	auto sessions = QStringList();
	auto inFlight = 0;
	if (const auto i = manager->_balanceData.find(dcId)
		; i != end(manager->_balanceData)) {
		inFlight = i->second.totalRequested;
		for (const auto &session : i->second.sessions) {
			sessions.push_back(u"%1/%2"_q
				.arg(session.requested / Storage::kDownloadPartSize)
				.arg(session.maxWaitedAmount / Storage::kDownloadPartSize));
		}
	}
	const auto dc = watch.dcs.find(dcId);
	const auto idle = (dc != end(watch.dcs)) ? (now - dc->second.lastSend) : 0;
	return u"dc %1 no part sent for %2 s, parts in flight %3, "
		"sessions [%4], queued %5 [%6], ready %7, streams %8, files %9, "
		"longest wait %10 s; restarting its download sessions"_q
		.arg(dcId)
		.arg(idle / 1000)
		.arg(inFlight / Storage::kDownloadPartSize)
		.arg(sessions.join(' '))
		.arg(queue._tasks.size())
		.arg(priorities.join(' '))
		.arg(ready)
		.arg(streams)
		.arg(files)
		.arg(oldest / 1000);
}

Task *NextDownloadTask(
		not_null<Manager*> manager,
		MTP::DcId dcId,
		bool onlyHighestPriority) {
	return DownloadScheduler::Next(manager, dcId, onlyHighestPriority);
}

} // namespace Purple
