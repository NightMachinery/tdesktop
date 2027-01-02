/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

#include <atomic>

namespace Purple {
namespace details {

// The one session that may use the tunnel; null while the tunnel is off.
inline std::atomic<const void*> TunnelInstance = nullptr;
inline std::atomic<int> TunnelDcId = 0;

} // namespace details

// Whether the tunnel replaces every other way to connect. Any thread may ask.
// See docs/purple/low_data.md.
[[nodiscard]] inline bool TunnelActive() {
	return details::TunnelInstance.load() != nullptr;
}

// The tunnel carries the main connection of one account. Others wait.
[[nodiscard]] inline bool TunnelServes(
		const void *instance,
		int shiftedDcId) {
	return (details::TunnelInstance.load() == instance)
		&& (details::TunnelDcId.load() == shiftedDcId);
}

} // namespace Purple
