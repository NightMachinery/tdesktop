/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

#include <rpl/producer.h>

namespace MTP {
struct ProxyData;
} // namespace MTP

namespace Purple {

// The tunnel is the proxy marked low_data in proxy.toml: a narrow last resort,
// used only after a click and for half an hour at most. Nothing touches it
// otherwise. Main thread, as all of this file.
void SetTunnel(const MTP::ProxyData &proxy);

// What to connect through while TunnelActive().
[[nodiscard]] const MTP::ProxyData &TunnelProxy();

enum class TunnelUse {
	None,
	Offered, // Nothing else has connected for a while.
	On,
};
struct TunnelStatus {
	TunnelUse use = TunnelUse::None;
	int minutesLeft = 0; // While it is on.

	friend inline bool operator==(TunnelStatus, TunnelStatus) = default;
};
[[nodiscard]] rpl::producer<TunnelStatus> TunnelStatusValue();

void UseTunnel();
void LeaveTunnel();

} // namespace Purple
