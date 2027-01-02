/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "purple/purple_proxy_file_rules.h"

#include <algorithm>
#include <array>
#include <string_view>

#define TOML_EXCEPTIONS 0
#include "tomlplusplus/toml.hpp"

namespace Purple {
namespace {

using Type = ProxyFileEntry::Type;

// The choices the proxy settings offer.
constexpr auto kAutoSwitchAfter = std::array{ 5, 10, 15, 30, 60 };

[[nodiscard]] QString Line(const toml::node &node) {
	return QString::number(node.source().begin.line);
}

class Reader final {
public:
	Reader(const toml::table &table, std::vector<QString> &warnings)
	: _table(table)
	, _warnings(warnings) {
	}

	[[nodiscard]] std::optional<QString> string(const char *key) {
		const auto node = find(key);
		if (!node) {
			return std::nullopt;
		} else if (const auto value = node->value_exact<std::string>()) {
			return QString::fromStdString(*value);
		}
		wrong(key, *node, "text in quotes");
		return std::nullopt;
	}

	[[nodiscard]] std::optional<bool> boolean(const char *key) {
		const auto node = find(key);
		if (!node) {
			return std::nullopt;
		} else if (const auto value = node->value_exact<bool>()) {
			return *value;
		}
		wrong(key, *node, "true or false");
		return std::nullopt;
	}

	[[nodiscard]] std::optional<int64_t> integer(const char *key) {
		const auto node = find(key);
		if (!node) {
			return std::nullopt;
		} else if (const auto value = node->value_exact<int64_t>()) {
			return *value;
		}
		wrong(key, *node, "a whole number");
		return std::nullopt;
	}

	const toml::node *find(const char *key) {
		_known.push_back(key);
		return _table.get(key);
	}

	void reportUnknown() {
		for (const auto &[key, node] : _table) {
			if (std::ranges::find(_known, key.str()) == _known.end()) {
				_warnings.push_back(QString("line %1: unknown key '%2'"
					).arg(Line(node), QString::fromUtf8(
						key.str().data(),
						qsizetype(key.str().size()))));
			}
		}
	}

private:
	void wrong(const char *key, const toml::node &node, const char *wanted) {
		_warnings.push_back(QString("line %1: '%2' should be %3").arg(
			Line(node),
			QString::fromUtf8(key),
			QString::fromUtf8(wanted)));
	}

	const toml::table &_table;
	std::vector<QString> &_warnings;
	std::vector<std::string_view> _known;

};

[[nodiscard]] std::optional<ProxyFileEntry> ReadEntry(
		const toml::table &table,
		std::vector<QString> &warnings,
		std::optional<QString> &lowData) {
	const auto skip = [&](const char *reason) {
		warnings.push_back(QString("line %1: proxy skipped, %2").arg(
			Line(table),
			QString::fromUtf8(reason)));
		return std::nullopt;
	};
	auto reader = Reader(table, warnings);
	const auto type = reader.string("type");
	const auto host = reader.string("host");
	const auto port = reader.integer("port");
	const auto user = reader.string("user");
	const auto password = reader.string("password");
	const auto secret = reader.string("secret");
	const auto restricted = (reader.find("low_data") != nullptr);
	lowData = reader.string("low_data");
	reader.reportUnknown();

	auto result = ProxyFileEntry();
	if (!type) {
		return skip("it needs a type");
	} else if (*type == "socks5") {
		result.type = Type::Socks5;
	} else if (*type == "http") {
		result.type = Type::Http;
	} else if (*type == "mtproto") {
		result.type = Type::Mtproto;
	} else {
		return skip("its type should be socks5, http or mtproto");
	}
	result.host = host.value_or(QString()).trimmed();
	if (result.host.isEmpty()) {
		return skip("it needs a host");
	} else if (!port || *port < 1 || *port > 65535) {
		return skip("it needs a port from 1 to 65535");
	}
	result.port = int(*port);
	if (result.type == Type::Mtproto) {
		if (!secret || secret->isEmpty()) {
			return skip("an mtproto proxy needs a secret");
		} else if (user || password) {
			return skip("an mtproto proxy has a secret, no user or password");
		}
		result.password = *secret;
	} else if (secret) {
		return skip("only an mtproto proxy has a secret");
	} else {
		result.user = user.value_or(QString());
		result.password = password.value_or(QString());
	}
	if (restricted) {
		if (lowData != "fallback" && lowData != "always") {
			return skip("low_data should be \"fallback\" or \"always\"");
		} else if (result.type != Type::Socks5) {
			return skip("a low_data proxy should be socks5");
		}
	}
	return result;
}

// Whether the connection in use is the person's own choice rather than what
// the app starts with or what the previous file set.
[[nodiscard]] bool ChosenInSettings(
		const std::optional<ProxyFile> &previous,
		const ProxyFileCurrent &current) {
	using Mode = ProxyFileCurrent::Mode;
	switch (current.mode) {
	case Mode::Disabled: return true;
	case Mode::System:
		return previous
			? (previous->enabled && !previous->proxies.empty())
			: !current.listEmpty;
	case Mode::Enabled:
		return !previous
			|| !current.selected
			|| (std::ranges::find(previous->proxies, *current.selected)
				== previous->proxies.end());
	}
	return true;
}

} // namespace

ProxyFileParsed ParseProxyFile(const QByteArray &bytes) {
	auto result = ProxyFileParsed();
	const auto parsed = toml::parse(
		std::string_view(bytes.constData(), size_t(bytes.size())));
	if (!parsed) {
		const auto &error = parsed.error();
		result.warnings.push_back(QString("line %1, column %2: not valid TOML"
			).arg(error.source().begin.line
			).arg(error.source().begin.column));
		return result;
	}
	auto file = ProxyFile();
	auto reader = Reader(parsed.table(), result.warnings);
	file.enabled = reader.boolean("enabled_p").value_or(true);
	file.autoSwitch = reader.boolean("auto_switch_p");
	if (const auto after = reader.integer("auto_switch_after_s")) {
		if (std::ranges::find(kAutoSwitchAfter, *after)
			!= kAutoSwitchAfter.end()) {
			file.autoSwitchAfter = int(*after);
		} else {
			result.warnings.push_back(
				"'auto_switch_after_s' should be 5, 10, 15, 30 or 60");
		}
	}
	if (const auto node = reader.find("proxies")) {
		const auto array = node->as_array();
		if (!array) {
			result.warnings.push_back(QString(
				"line %1: write each proxy under its own [[proxies]] header"
				).arg(Line(*node)));
		} else {
			for (const auto &item : *array) {
				auto lowData = std::optional<QString>();
				const auto table = item.as_table();
				if (!table) {
					result.warnings.push_back(QString(
						"line %1: proxy skipped, it is not a table"
						).arg(Line(item)));
				} else if (const auto entry = ReadEntry(
						*table,
						result.warnings,
						lowData)) {
					if (lowData) {
						if (file.lowData) {
							result.warnings.push_back(QString(
								"line %1: proxy skipped, one low_data proxy "
								"is enough").arg(Line(item)));
						} else {
							file.lowData = *entry;
							file.lowDataAlways = (*lowData == "always");
						}
					} else if (std::ranges::find(file.proxies, *entry)
						== file.proxies.end()) {
						file.proxies.push_back(*entry);
					}
				}
			}
		}
	}
	reader.reportUnknown();
	result.file = std::move(file);
	return result;
}

ProxyFilePlan PlanProxyFile(
		const ProxyFile &file,
		const std::optional<ProxyFile> &previous,
		const ProxyFileCurrent &current) {
	using Mode = ProxyFileCurrent::Mode;
	using Action = ProxyFilePlan::Action;
	if (ChosenInSettings(previous, current)) {
		return {};
	}
	auto result = ProxyFilePlan{ .applyAutoSwitch = true };
	if (!file.enabled) {
		if (current.mode == Mode::Enabled) {
			result.action = Action::TurnOff;
		}
	} else if (!file.proxies.empty()) {
		// Automatic switching, or the person, may have moved to another proxy
		// of the file. Stay there while the file still has it.
		const auto kept = (current.mode == Mode::Enabled)
			&& (std::ranges::find(file.proxies, *current.selected)
				!= file.proxies.end());
		if (!kept) {
			result.action = Action::Use;
			result.use = 0;
		}
	}
	return result;
}

} // namespace Purple
