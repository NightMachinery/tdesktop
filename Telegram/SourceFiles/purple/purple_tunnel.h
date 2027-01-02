/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

namespace MTP {
struct ProxyData;
} // namespace MTP

namespace Purple {

struct LowDataProxy;

// The tunnel is the proxy marked low_data in proxy.toml. Takes it while low
// data mode is on, and none otherwise. Main thread, as all of this file.
void SetTunnel(const LowDataProxy &tunnel);

// What to connect through while TunnelActive().
[[nodiscard]] const MTP::ProxyData &TunnelProxy();

} // namespace Purple
