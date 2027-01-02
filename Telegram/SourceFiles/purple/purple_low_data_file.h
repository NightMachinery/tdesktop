/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

#include <QtCore/QByteArray>
#include <QtCore/QStringList>

#include <optional>

namespace Purple {

// A helper program that carries one connection, see docs/purple/low_data.md.
struct LowDataTunnel {
	QStringList command; // Empty when there is no tunnel.
	bool always = false; // Otherwise only while nothing else connects.

	friend inline bool operator==(
		const LowDataTunnel &,
		const LowDataTunnel &) = default;
};

struct LowDataFile {
	std::optional<bool> enabled; // Empty when the file does not say.
	LowDataTunnel tunnel;
	QString warning; // Safe to log.
};

[[nodiscard]] LowDataFile ParseLowDataFile(const QByteArray &bytes);

// The file with the switch changed and everything else as it was.
[[nodiscard]] QByteArray SerializeLowDataFile(
	const QByteArray &now,
	bool enabled);

} // namespace Purple
