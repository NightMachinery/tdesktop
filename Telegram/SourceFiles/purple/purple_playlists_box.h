#pragma once

#include "purple/purple_playlists_menu.h"
#include "purple/purple_playlists_store.h"

#include <optional>
#include <set>

namespace Ui { class VerticalLayout; }

namespace Purple {

void AddPlaylistsMenuRow(
	not_null<Ui::VerticalLayout*> menu,
	not_null<Window::SessionController*> controller);
void ShowPlaylistsBox(not_null<Window::SessionController*> controller);
void ShowPlaylistBox(
	not_null<Window::SessionController*> controller,
	const QString &playlistId,
	std::optional<uint64_t> focusedDocumentId = std::nullopt);
void ShowPlaylistPicker(
	not_null<Window::SessionController*> controller,
	PlaylistMessage message);
void ShowPlaylistPicker(
	not_null<Window::SessionController*> controller,
	std::vector<PlaylistMessage> messages);

void ToggleLikedTracks(
	not_null<Window::SessionController*> controller,
	std::vector<PlaylistMessage> messages);
[[nodiscard]] std::optional<PlaylistMessage> NowPlayingSong(
	not_null<Window::SessionController*> controller);
void ToggleLikedNowPlaying(not_null<Window::SessionController*> controller);
[[nodiscard]] std::set<uint64_t> LikedSongs(const PlaylistStoreRead &snapshot);

} // namespace Purple
