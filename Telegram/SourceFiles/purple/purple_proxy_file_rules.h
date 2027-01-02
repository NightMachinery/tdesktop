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
#include <vector>

namespace Purple {

struct ProxyFileEntry {
	// Other is a proxy the file cannot name, such as a WEB proxy. It only
	// describes what the app uses now.
	enum class Type { Socks5, Http, Mtproto, Other };

	Type type = Type::Socks5;
	QString host;
	int port = 0;
	QString user;
	QString password; // The secret of an MTProto proxy.

	friend bool operator==(
		const ProxyFileEntry &,
		const ProxyFileEntry &) = default;
};

struct ProxyFile {
	bool enabled = true;
	std::optional<bool> autoSwitch;
	std::optional<int> autoSwitchAfter; // Seconds.
	std::vector<ProxyFileEntry> proxies;

	// The proxy for the low data mode only. It is not one of proxies, so
	// neither the person's list nor automatic switching ever has it.
	std::optional<ProxyFileEntry> lowData;
	bool lowDataAlways = false; // Otherwise only while nothing else connects.
};

struct ProxyFileParsed {
	std::optional<ProxyFile> file; // Empty when the TOML does not parse.

	// Safe to log: they name keys and lines, never a host or a password.
	std::vector<QString> warnings;
};

[[nodiscard]] ProxyFileParsed ParseProxyFile(const QByteArray &bytes);

struct ProxyFileCurrent {
	enum class Mode { System, Enabled, Disabled };

	Mode mode = Mode::System;
	std::optional<ProxyFileEntry> selected;
	bool listEmpty = true;
};

struct ProxyFilePlan {
	enum class Action { Keep, Use, TurnOff };

	Action action = Action::Keep;
	int use = -1; // Index in ProxyFile::proxies.
	bool applyAutoSwitch = false;

	friend bool operator==(
		const ProxyFilePlan &,
		const ProxyFilePlan &) = default;
};

// What a changed file may do to the connection in use. previous is the file
// applied before this one. A proxy, or no proxy, that the person chose in
// Settings is kept; only what an earlier file set, or nothing at all, is
// replaced.
[[nodiscard]] ProxyFilePlan PlanProxyFile(
	const ProxyFile &file,
	const std::optional<ProxyFile> &previous,
	const ProxyFileCurrent &current);

} // namespace Purple
