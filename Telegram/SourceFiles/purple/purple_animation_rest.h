/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

namespace Purple {

// True once nobody has touched the computer for a few minutes. Animations that
// repeat without end then pause as they do in an inactive window, and go on
// within half a second of the next input anywhere.
[[nodiscard]] bool AnimationsResting();
[[nodiscard]] rpl::producer<bool> AnimationsRestingValue();

} // namespace Purple
