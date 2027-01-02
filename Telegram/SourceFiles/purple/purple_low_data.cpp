/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "purple/purple_low_data.h"

#include "base/timer.h"
#include "core/application.h"
#include "data/data_session.h"
#include "apiwrap.h"
#include "main/main_account.h"
#include "main/main_domain.h"
#include "main/main_session.h"
#include "purple/purple_config.h"
#include "purple/purple_config_file.h"
#include "purple/purple_low_data_file.h"
#include "purple/purple_low_data_requests.h"
#include "purple/purple_proxy_file.h"
#include "purple/purple_tunnel.h"
#include "settings/settings_builder.h"
#include "settings/settings_common.h"
#include "ui/text/text_plain_emoji.h"
#include "ui/widgets/buttons.h"
#include "ui/wrap/slide_wrap.h"
#include "ui/wrap/vertical_layout.h"
#include "styles/style_menu_icons.h"
#include "styles/style_window.h"

#include <QtCore/QDir>
#include <QtCore/QFileInfo>
#include <QtCore/QFileSystemWatcher>

namespace Purple {
namespace {

// Editors write a file in several steps.
constexpr auto kReloadDelay = crl::time(300);

[[nodiscard]] QString FilePath() {
	return ConfigDirectory() + u"/low_data.toml"_q;
}

class LowData final {
public:
	LowData();

	[[nodiscard]] rpl::producer<bool> value() const {
		return _enabled.value();
	}
	bool set(bool enabled);

private:
	void reload();
	void rearm();
	void apply(bool enabled);

	rpl::variable<bool> _enabled = false;
	SettingsFileInput _input;
	QFileSystemWatcher _watcher;
	base::Timer _reload;

};

LowData::LowData()
: _reload([=] { reload(); }) {
	const auto queue = [=] { _reload.callOnce(kReloadDelay); };
	QObject::connect(
		&_watcher,
		&QFileSystemWatcher::directoryChanged,
		&_watcher,
		queue);
	QObject::connect(
		&_watcher,
		&QFileSystemWatcher::fileChanged,
		&_watcher,
		queue);
	reload();
}

void LowData::rearm() {
	// A rename on save drops the file from the watch list.
	for (const auto &path : {
		ConfigDirectory(),
		FilePath(),
		ProxyFilePath(),
	}) {
		if (QFileInfo::exists(path)
			&& !_watcher.files().contains(path)
			&& !_watcher.directories().contains(path)) {
			_watcher.addPath(path);
		}
	}
}

void LowData::reload() {
	rearm();
	auto input = ReadSettingsFileInput(FilePath());
	if (input == _input) {
		SetTunnel(LowDataMode() ? ReadLowDataProxy() : LowDataProxy());
		return;
	}
	_input = std::move(input);
	if (_input.state == SettingsFileState::Missing) {
		apply(false);
		return;
	} else if (_input.state == SettingsFileState::ReadError) {
		LOG(("Purple Low Data: Error: low_data.toml could not be read."));
		return;
	}
	const auto file = ParseLowDataFile(_input.bytes);
	if (!file.warning.isEmpty()) {
		LOG(("Purple Low Data: low_data.toml %1.").arg(file.warning));
	}
	if (file.enabled) {
		apply(*file.enabled);
	}
}

bool LowData::set(bool enabled) {
	if (!QDir().mkpath(ConfigDirectory())
		|| !WriteConfigFile(
			FilePath(),
			QString::fromUtf8(SerializeLowDataFile(
				ReadSettingsFileInput(FilePath()).bytes,
				enabled)))) {
		return false;
	}
	reload();
	return (_enabled.current() == enabled);
}

void LowData::apply(bool enabled) {
	SetTunnel(enabled ? ReadLowDataProxy() : LowDataProxy());
	if (_enabled.current() == enabled) {
		return;
	}
	details::LowDataFlag = enabled;
	Ui::Text::SetPlainCustomEmoji(enabled);
	LOG(("Purple Low Data: %1.").arg(enabled ? "on" : "off"));
	if (!enabled) {
		LowDataTurnedOff().fire({});
		for (const auto &entry : Core::App().domain().accounts()) {
			const auto account = entry.account.get();
			if (const auto session = account->maybeSession()) {
				session->data().photoLoadSettingsChanged();
				session->data().documentLoadSettingsChanged();
				session->api().requestMoreDialogsIfNeeded();
			}
		}
	}
	_enabled = enabled;
}

// Never destroyed: nothing may be torn down after Qt is gone.
[[nodiscard]] LowData &Instance() {
	static const auto result = new LowData();
	return *result;
}

void FollowToggle(not_null<Ui::SettingsButton*> button) {
	button->toggledChanges() | rpl::filter([](bool value) {
		return (value != LowDataMode());
	}) | rpl::on_next([](bool value) {
		SetLowDataMode(value);
	}, button->lifetime());
}

} // namespace

void StartLowDataMode() {
	[[maybe_unused]] const auto &instance = Instance();
}

rpl::producer<bool> LowDataModeValue() {
	return Instance().value();
}

bool SetLowDataMode(bool enabled) {
	return Instance().set(enabled);
}

void BuildLowDataSetting(::Settings::Builder::SectionBuilder &builder) {
	const auto toggle = builder.addButton({
		.id = u"advanced/purple_low_data"_q,
		.title = rpl::single(u"Low data mode"_q),
		.icon = { &st::menuIconDownload },
		.toggled = LowDataModeValue(),
		.keywords = {
			u"low data"_q,
			u"slow"_q,
			u"text only"_q,
			u"traffic"_q,
			u"internet"_q,
		},
	});
	if (toggle) {
		FollowToggle(toggle);
	}
	builder.addSkip();
	builder.addDividerText(rpl::single(
		u"Text only, for a very slow connection. Photos, files and voice "
		"messages load when you open them. Avatars, stickers, reactions, "
		"stories and link previews do not load. Muted and archived chats "
		"update when you open them. This device only."_q));
}

void AddLowDataMenuRow(not_null<Ui::VerticalLayout*> menu) {
	const auto row = menu->add(object_ptr<Ui::SlideWrap<Ui::SettingsButton>>(
		menu,
		::Settings::CreateButtonWithIcon(
			menu,
			rpl::single(u"Low data mode"_q),
			st::mainMenuButton,
			{ &st::menuIconDownload })));
	row->entity()->toggleOn(LowDataModeValue());
	FollowToggle(row->entity());
	row->toggleOn(LowDataModeValue());
	row->finishAnimating();
}

} // namespace Purple
