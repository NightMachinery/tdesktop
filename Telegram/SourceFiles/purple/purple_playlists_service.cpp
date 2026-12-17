#include "purple/purple_playlists_service.h"

#include "purple/purple_config.h"
#include "purple/purple_playlist_player.h"
#include "purple/purple_playlist_download_registry.h"
#include "base/weak_ptr.h"
#include "crl/crl_object_on_thread.h"
#include "main/main_account.h"
#include "main/main_session.h"

#include <QtCore/QCoreApplication>
#include <QtCore/QThread>

namespace Purple {
namespace {

struct AccountService {
	PlaylistStoreRoute route;
	std::shared_ptr<std::atomic<bool>> authority =
		std::make_shared<std::atomic<bool>>(true);
	crl::object_on_thread<PlaylistAccountWorker> worker;

	explicit AccountService(PlaylistStoreRoute route)
	: route(std::move(route))
	, worker(PlaylistStoreRoute(this->route), std::shared_ptr<std::atomic<bool>>(authority)) {
	}

	~AccountService() {
		authority->store(false, std::memory_order_release);
	}
};

std::map<Main::Session*, std::unique_ptr<AccountService>> Services;

void RequireMainThread() {
	Expects(QThread::currentThread() == QCoreApplication::instance()->thread());
}

AccountService *For(not_null<Main::Session*> session) {
	RequireMainThread();
	const auto routing = CaptureAccountSyncRouting(session);
	auto i = Services.find(session.get());
	if (i != Services.end()
		&& (!routing || i->second->route.account != SessionAccountKey(session)
			|| !SameAccountRoutingSnapshot(i->second->route.routing, *routing))) {
		StopAccountPlaylistDownloads(session);
		Services.erase(i);
		i = Services.end();
	}
	if (!routing) {
		return nullptr;
	} else if (i == Services.end()) {
		auto value = std::make_unique<AccountService>(PlaylistStoreRoute{
			.routing = *routing,
			.account = SessionAccountKey(session),
		});
		i = Services.emplace(session.get(), std::move(value)).first;
		const auto key = session.get();
		session->lifetime().add([key] {
			StopAccountPlaylistDownloads(key);
			Services.erase(key);
		});
	}
	return i->second.get();
}

rpl::event_stream<not_null<Main::Session*>> PlaylistEdits;

void Request(
		not_null<Main::Session*> session,
		std::optional<PlaylistAccountEdit> request,
		std::optional<PlaylistAccountUse> use,
		std::optional<PlaylistAccountDownloadRequest> download,
		PlaylistAccountDone done) {
	const auto service = For(session);
	if (!service) {
		done({ .snapshot = { .status = PlaylistStoreStatus::Changed } });
		return;
	}
	const auto weak = base::make_weak(session.get());
	const auto route = service->route;
	const auto authority = service->authority;
	service->worker.with([
		weak, route, authority, request = std::move(request), use = std::move(use),
		download = std::move(download), done = std::move(done)
	](PlaylistAccountWorker &worker) mutable {
		auto result = request ? worker.edit(*request)
			: use ? worker.recordUse(*use)
			: download ? worker.download(*download) : worker.read();
		crl::on_main([
			weak, route, authority, result = std::move(result), done = std::move(done)
		]() mutable {
			const auto session = weak.get();
			if (!session) {
				return;
			} else if (!authority->load(std::memory_order_acquire)
				|| SessionAccountKey(session) != route.account
				|| !AccountSyncRoutingCurrent(session, route.routing)) {
				result.snapshot = { .status = PlaylistStoreStatus::Changed };
				if (result.downloads) result.downloads->status = PlaylistDownloadStatus::Changed;
			}
			done(std::move(result));
		});
	});
}

} // namespace

void ReadAccountPlaylists(
		not_null<Main::Session*> session,
		PlaylistAccountDone done) {
	Request(session, std::nullopt, std::nullopt, std::nullopt, std::move(done));
}

void EditAccountPlaylists(
		not_null<Main::Session*> session,
		PlaylistAccountEdit request,
		PlaylistAccountDone done) {
	Request(session, std::move(request), std::nullopt, std::nullopt, [
		session,
		done = std::move(done)
	](PlaylistAccountResult result) {
		const auto changed = result && result.edit && result.edit->changed;
		done(std::move(result));
		if (changed) {
			PlaylistEdits.fire_copy(session);
		}
	});
}

rpl::producer<not_null<Main::Session*>> AccountPlaylistEdits() {
	return PlaylistEdits.events();
}

void RecordAccountPlaylistUse(
		not_null<Main::Session*> session,
		PlaylistAccountUse request,
		PlaylistAccountDone done) {
	Request(session, std::nullopt, std::move(request), std::nullopt, std::move(done));
}

void RequestAccountPlaylistDownloads(
		not_null<Main::Session*> session,
		PlaylistAccountDownloadRequest request,
		PlaylistAccountDone done) {
	if (request.kind == PlaylistDownloadRequestKind::Preference
		|| request.kind == PlaylistDownloadRequestKind::RemoveNow
		|| request.kind == PlaylistDownloadRequestKind::DiscardTransfer) {
		StopAccountPlaylistDownloads(session, request.playlistId);
	} else if (request.kind == PlaylistDownloadRequestKind::Prune) {
		StopAccountPlaylistDownloads(session);
	}
	Request(session, std::nullopt, std::nullopt, std::move(request), std::move(done));
}

void InvalidatePlaylistServices() {
	RequireMainThread();
	InvalidatePlaylistPlayback();
	InvalidatePlaylistDownloads();
	Services.clear();
}

void StopAccountPlaylists(Main::Account &account) {
	RequireMainThread();
	if (const auto session = account.maybeSession()) {
		StopAccountPlaylistPlayback(session);
		StopAccountPlaylistDownloads(session);
		Services.erase(session);
	}
}

} // namespace Purple
