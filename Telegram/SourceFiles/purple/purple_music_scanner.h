#pragma once

#include "purple/purple_music_index_service.h"

namespace Purple {

struct MusicScanState {
	MusicDiagnosticsSnapshot diagnostics;
	std::optional<MusicIndexScope> scope;
	std::vector<quint64> peers;
	FilterId folder = 0;
	uint64_t route = 0;
};

void StartMusicScan(Main::Session &session);
void RefreshMusicScan(Main::Session &session, bool force);
[[nodiscard]] const MusicScanState &MusicScan(Main::Session &session);
[[nodiscard]] rpl::producer<bool> MusicScanChanges(Main::Session &session);

} // namespace Purple
