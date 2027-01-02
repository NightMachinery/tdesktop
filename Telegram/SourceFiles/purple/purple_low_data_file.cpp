/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "purple/purple_low_data_file.h"

#include <string>
#include <string_view>

#define TOML_EXCEPTIONS 0
#include "tomlplusplus/toml.hpp"

namespace Purple {

namespace {

// Returns what is wrong, empty when nothing is.
[[nodiscard]] QString ReadTunnel(
		const toml::node &node,
		LowDataTunnel &tunnel) {
	const auto table = node.as_table();
	if (!table) {
		return u"tunnel must be a table"_q;
	}
	auto result = LowDataTunnel();
	if (const auto use = table->get("use")) {
		const auto value = use->value_exact<std::string>();
		if (!value || (*value != "fallback" && *value != "always")) {
			return u"use must be \"fallback\" or \"always\""_q;
		}
		result.always = (*value == "always");
	}
	const auto command = table->get_as<toml::array>("command");
	if (!command || command->empty()) {
		return u"command must list the helper and its arguments"_q;
	}
	for (const auto &part : *command) {
		const auto value = part.value_exact<std::string>();
		if (!value) {
			return u"command must hold only strings"_q;
		}
		result.command.push_back(QString::fromStdString(*value));
	}
	if (!result.command.front().startsWith('/')) {
		return u"command must start with a full path"_q;
	}
	tunnel = std::move(result);
	return QString();
}

} // namespace

LowDataFile ParseLowDataFile(const QByteArray &bytes) {
	const auto parsed = toml::parse(
		std::string_view(bytes.constData(), bytes.size()));
	if (!parsed) {
		return { .warning = u"does not parse at line %1"_q
			.arg(parsed.error().source().begin.line) };
	}
	auto result = LowDataFile();
	if (const auto node = parsed.table().get("tunnel")) {
		const auto warning = ReadTunnel(*node, result.tunnel);
		if (!warning.isEmpty()) {
			result.warning = u"[tunnel]: "_q + warning;
		}
	}
	const auto node = parsed.table().get("enabled_p");
	if (!node) {
		result.warning = u"has no enabled_p"_q;
	} else if (const auto value = node->value_exact<bool>()) {
		result.enabled = *value;
	} else {
		result.warning = u"line %1: enabled_p must be true or false"_q
			.arg(node->source().begin.line);
	}
	return result;
}

QByteArray SerializeLowDataFile(const QByteArray &now, bool enabled) {
	const auto line = QByteArray("enabled_p = ")
		+ (enabled ? "true" : "false");
	const auto parsed = toml::parse(
		std::string_view(now.constData(), now.size()));
	if (!parsed || parsed.table().empty()) {
		return "# Purple Telegram's low data mode, on this device only.\n"
			"# The app applies a change as soon as you save, and its own switch\n"
			"# writes this file.\n" + line + "\n";
	}
	const auto node = parsed.table().get("enabled_p");
	if (!node) {
		return line + "\n" + now;
	}
	auto lines = now.split('\n');
	lines[node->source().begin.line - 1] = line;
	return lines.join('\n');
}

} // namespace Purple
