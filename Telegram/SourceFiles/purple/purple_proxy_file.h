/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

#include "mtproto/mtproto_proxy_data.h"

namespace Purple {

// Reads proxy.toml beside settings.toml and merges it into Telegram's own
// proxy list. Runs once per launch, after the app settings are read and before
// any connection starts, so it works on the login screen too. A file that was
// already applied is skipped: what is chosen in Settings afterwards stays.
void ApplyProxyFile();

// The proxy marked low_data, which is never in the list. None when the file
// has no such proxy.
[[nodiscard]] MTP::ProxyData ReadLowDataProxy();

[[nodiscard]] QString ProxyFilePath();

} // namespace Purple
