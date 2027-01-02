/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "purple/purple_proxy_file.h"

#include "core/application.h"
#include "core/core_settings.h"
#include "purple/purple_config.h"
#include "purple/purple_config_file.h"
#include "purple/purple_proxy_file_rules.h"

#include <QtCore/QSaveFile>

namespace Purple {
namespace {

using Data = MTP::ProxyData;
using Entry = ProxyFileEntry;

// The file as it was last applied.
[[nodiscard]] QString AppliedPath() {
	return ProxyFilePath() + u".applied"_q;
}

[[nodiscard]] Data ToData(const Entry &entry) {
	auto result = Data();
	result.type = (entry.type == Entry::Type::Http)
		? Data::Type::Http
		: (entry.type == Entry::Type::Mtproto)
		? Data::Type::Mtproto
		: Data::Type::Socks5;
	result.host = entry.host;
	result.port = uint32(entry.port);
	result.user = entry.user;
	result.password = entry.password;
	return result;
}

[[nodiscard]] Entry FromData(const Data &data) {
	return {
		.type = (data.type == Data::Type::Socks5)
			? Entry::Type::Socks5
			: (data.type == Data::Type::Http)
			? Entry::Type::Http
			: (data.type == Data::Type::Mtproto)
			? Entry::Type::Mtproto
			: Entry::Type::Other,
		.host = data.host,
		.port = int(data.port),
		.user = data.user,
		.password = data.password,
	};
}

[[nodiscard]] ProxyFileCurrent Current(const Core::SettingsProxy &proxy) {
	using Mode = ProxyFileCurrent::Mode;
	const auto selected = proxy.selected();
	return {
		.mode = proxy.isEnabled()
			? Mode::Enabled
			: proxy.isDisabled()
			? Mode::Disabled
			: Mode::System,
		.selected = selected
			? std::make_optional(FromData(selected))
			: std::nullopt,
		.listEmpty = proxy.list().empty(),
	};
}

[[nodiscard]] bool WriteApplied(const QByteArray &bytes) {
	auto file = QSaveFile(AppliedPath());
	return file.open(QIODevice::WriteOnly)
		&& file.setPermissions(
			QFileDevice::ReadOwner | QFileDevice::WriteOwner)
		&& (file.write(bytes) == bytes.size())
		&& file.commit();
}

} // namespace

QString ProxyFilePath() {
	return ConfigDirectory() + u"/proxy.toml"_q;
}

LowDataProxy ReadLowDataProxy() {
	const auto input = ReadSettingsFileInput(ProxyFilePath());
	if (input.state != SettingsFileState::Readable) {
		return {};
	}
	const auto file = ParseProxyFile(input.bytes).file;
	return (file && file->lowData)
		? LowDataProxy{ ToData(*file->lowData), file->lowDataAlways }
		: LowDataProxy();
}

void ApplyProxyFile() {
	const auto input = ReadSettingsFileInput(ProxyFilePath());
	if (input.state == SettingsFileState::Missing) {
		return;
	} else if (input.state == SettingsFileState::ReadError) {
		LOG(("Purple Proxy: Error: proxy.toml could not be read."));
		return;
	}
	const auto applied = ReadSettingsFileInput(AppliedPath());
	if (applied == input) {
		return;
	}
	auto parsed = ParseProxyFile(input.bytes);
	for (const auto &warning : parsed.warnings) {
		LOG(("Purple Proxy: proxy.toml %1.").arg(warning));
	}
	if (!parsed.file) {
		return;
	}
	auto &file = *parsed.file;
	const auto unusable = std::erase_if(file.proxies, [](const Entry &entry) {
		return !ToData(entry).valid();
	});
	if (unusable) {
		LOG(("Purple Proxy: %1 mtproto secret(s) not usable.").arg(unusable));
	}
	const auto previous = (applied.state == SettingsFileState::Readable)
		? ParseProxyFile(applied.bytes).file
		: std::nullopt;

	auto &proxy = Core::App().settings().proxy();
	const auto plan = PlanProxyFile(file, previous, Current(proxy));
	auto added = 0;
	for (const auto &entry : file.proxies) {
		const auto data = ToData(entry);
		if (proxy.indexInList(data) < 0) {
			proxy.addToList(data);
			++added;
		}
	}
	using Action = ProxyFilePlan::Action;
	if (plan.action == Action::Use) {
		proxy.setSelected(ToData(file.proxies[plan.use]));
		proxy.setSettings(Data::Settings::Enabled);
	} else if (plan.action == Action::TurnOff) {
		proxy.setSettings(Data::Settings::System);
	}
	if (plan.applyAutoSwitch) {
		if (file.autoSwitch) {
			proxy.setProxyRotationEnabled(*file.autoSwitch);
		}
		if (file.autoSwitchAfter) {
			proxy.setProxyRotationTimeout(*file.autoSwitchAfter);
		}
	}
	LOG(("Purple Proxy: applied proxy.toml; proxies=%1 added=%2 connection=%3."
		).arg(file.proxies.size()
		).arg(added
		).arg((plan.action == Action::Use)
			? u"first proxy of the file"_q
			: (plan.action == Action::TurnOff)
			? u"proxy off"_q
			: u"kept as it was"_q));

	// This early the app only notes that its settings need saving. Mark the
	// file as applied once they are saved, or a crash in between would lose it.
	crl::on_main(&Core::App(), [bytes = input.bytes] {
		Core::App().saveSettings();
		if (!WriteApplied(bytes)) {
			LOG(("Purple Proxy: Error: could not write proxy.toml.applied."));
		}
	});
}

} // namespace Purple
