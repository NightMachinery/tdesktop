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
LowDataFile ParseLowDataFile(const QByteArray &bytes) {
	const auto parsed = toml::parse(
		std::string_view(bytes.constData(), bytes.size()));
	if (!parsed) {
		return { .warning = u"does not parse at line %1"_q
			.arg(parsed.error().source().begin.line) };
	}
	auto result = LowDataFile();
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
