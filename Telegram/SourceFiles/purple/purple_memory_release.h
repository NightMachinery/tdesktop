/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

namespace Purple {

// While no window can be seen, frees pictures that Telegram can make again:
// the emoji sheets and the rendered chat backgrounds.
void StartMemoryRelease();
void FinishMemoryRelease();

} // namespace Purple
