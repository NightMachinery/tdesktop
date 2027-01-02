/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

#include <QtCore/QByteArray>
#include <QtCore/QString>

#include <optional>

namespace Purple {

struct LowDataFile {
	std::optional<bool> enabled; // Empty when the file does not say.
	QString warning; // Safe to log.
};

[[nodiscard]] LowDataFile ParseLowDataFile(const QByteArray &bytes);

// The file with the switch changed and everything else as it was.
[[nodiscard]] QByteArray SerializeLowDataFile(
	const QByteArray &now,
	bool enabled);

} // namespace Purple
