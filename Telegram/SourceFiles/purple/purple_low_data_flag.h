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

// Header only, because the network library reads it without linking Purple.
inline std::atomic<bool> LowDataFlag = false;

} // namespace details

// Text only, for a connection of a few KB/s. Any thread may ask.
// See docs/purple/low_data.md.
[[nodiscard]] inline bool LowDataMode() {
	return details::LowDataFlag.load(std::memory_order_relaxed);
}

template <typename Value>
[[nodiscard]] inline Value LowDataOr(Value low, Value usual) {
	return LowDataMode() ? low : usual;
}

} // namespace Purple
