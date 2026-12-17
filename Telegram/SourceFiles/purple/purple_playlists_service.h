#pragma once

#include "purple/purple_playlists_worker.h"

namespace Main { class Account; class Session; }

namespace Purple {

using PlaylistAccountDone = Fn<void(PlaylistAccountResult)>;

void ReadAccountPlaylists(
	not_null<Main::Session*> session,
	PlaylistAccountDone done);
void EditAccountPlaylists(
	not_null<Main::Session*> session,
	PlaylistAccountEdit request,
	PlaylistAccountDone done);
void RecordAccountPlaylistUse(
	not_null<Main::Session*> session,
	PlaylistAccountUse request,
	PlaylistAccountDone done);
void RequestAccountPlaylistDownloads(
	not_null<Main::Session*> session,
	PlaylistAccountDownloadRequest request,
	PlaylistAccountDone done);
[[nodiscard]] rpl::producer<not_null<Main::Session*>> AccountPlaylistEdits();
void InvalidatePlaylistServices();
void StopAccountPlaylists(Main::Account &account);

} // namespace Purple
