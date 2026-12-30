/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

namespace Purple {

// Telegram's News feed, which its server turns on per account. Purple leaves
// it out, as an account without News has it: no menu entry, no News section,
// and the usual Join and Mute buttons in channels.
[[nodiscard]] constexpr bool NewsOffered() {
	return false;
}

} // namespace Purple
