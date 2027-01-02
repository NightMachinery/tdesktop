/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

namespace Purple {

struct LowDataTunnel;

// Takes [tunnel] of low_data.toml while low data mode is on, and an empty one
// otherwise. Main thread.
void SetTunnel(const LowDataTunnel &tunnel);

} // namespace Purple
