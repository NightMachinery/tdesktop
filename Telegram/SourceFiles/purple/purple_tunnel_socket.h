/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

#include "mtproto/details/mtproto_abstract_socket.h"

#include <QtCore/QStringList>

namespace Purple {

// The command of low_data.toml's [tunnel], ready to run. Any thread.
void SetTunnelCommand(QStringList command);

// A connection that talks to a helper program through its standard input and
// output, like ssh's ProxyCommand, so that no other app can use the tunnel.
// One at a time in the whole app, at about 3 KB/s in each direction.
class TunnelSocket final : public MTP::details::AbstractSocket {
public:
	explicit TunnelSocket(not_null<QThread*> thread);
	~TunnelSocket();

	void connectToHost(const QString &address, int port) override;
	bool isGoodStartNonce(bytes::const_span nonce) override;
	void timedOut() override;
	bool isConnected() override;
	bool hasBytesAvailable() override;
	int64 read(bytes::span buffer) override;
	void write(bytes::const_span prefix, bytes::const_span buffer) override;

	int32 debugState() override;
	QString debugPostfix() const override;

private:
	struct Private;
	const std::unique_ptr<Private> _private;

};

} // namespace Purple
