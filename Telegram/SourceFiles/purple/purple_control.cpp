#include "purple/purple_control.h"

#include "base/unixtime.h"
#include "core/application.h"
#include "core/core_settings.h"
#include "media/audio/media_audio.h"
#include "media/player/media_player_instance.h"
#include "platform/platform_specific.h"
#include "purple/purple_control_posts.h"
#include "purple/purple_control_server.h"
#include "purple/purple_control_send.h"
#include "purple/purple_emoji_export.h"
#include "purple/purple_gate.h"
#include "purple/purple_music_section.h"
#include "purple/purple_version.h"
#include "window/window_controller.h"
#include "settings.h"
#include <QtCore/QCoreApplication>
#include <QtCore/QDir>
#include <QtCore/QJsonDocument>
#include <QtCore/QPointer>
#include <QtWidgets/QApplication>
#include <QtWidgets/QWidget>
#include <rpl/event_stream.h>
#include <rpl/variable.h>
#include <algorithm>

namespace Purple {
namespace {

constexpr auto kEnabledKey = std::string_view("automation.enabled");
constexpr auto kSendExceptionsKey = std::string_view("automation.send.exceptions");
constexpr auto kPostChatsKey = std::string_view("automation.posts.chats");
constexpr auto kApprovalsKey = std::string_view("automation.posts.approvals");
constexpr auto kApprovalHoursKey = std::string_view("automation.posts.approval-hours");
constexpr auto kPathKey = std::string_view("automation.socket-path");
constexpr auto kGroupKeys = std::array<std::string_view, kControlGroupCount>{
	"automation.window", "automation.media.control", "automation.media.info",
	"automation.lock", "automation.emoji", "automation.send",
	"automation.posts",
};
rpl::event_stream<> SettingsChanges;
rpl::variable<QString> SocketPath;
rpl::variable<QString> SocketStatus;
ControlConsent Consent;

struct WindowEntry {
	not_null<Window::Controller*> controller;
	QWidget *window = nullptr;
};

std::vector<WindowEntry> CollectControlWindows() {
	auto result = std::vector<WindowEntry>();
	for (const auto widget : QApplication::topLevelWidgets()) {
		const auto controller = Core::App().findWindow(widget);
		if (!controller || std::any_of(result.begin(), result.end(), [&](const auto &entry) {
			return entry.controller.get() == controller;
		})) continue;
		result.push_back({ controller, widget->window() });
		if (result.size() > 64) break;
	}
	std::sort(result.begin(), result.end(), [](const auto &a, const auto &b) {
		return a.controller->isPrimary() != b.controller->isPrimary()
			? a.controller->isPrimary() : std::less<Window::Controller*>()(
				a.controller.get(), b.controller.get());
	});
	return result;
}

ControlWindowAdapter WindowAdapter() {
	return {
		.list = [] {
			auto result = std::vector<ControlWindow>();
			const auto active = Core::App().activeWindow();
			for (const auto &entry : CollectControlWindows()) {
				result.push_back({ entry.window->windowTitle(), entry.controller->isPrimary(),
					entry.controller.get() == active });
				if (result.size() > 64) break;
			}
			return result;
		},
		.activate = [](int index) {
			const auto windows = CollectControlWindows();
			if (index < 0 || index >= windows.size()) return false;
			windows[index].controller->activate();
			return true;
		},
		.openMusic = [] {
			const auto window = Core::App().activeWindow();
			const auto controller = window ? window->sessionController() : nullptr;
			if (!controller || window->locked() || Core::App().screenIsLocked()) {
				return false;
			}
			const auto weak = base::make_weak(window);
			if (!ShowMusicSection(controller)) return false;
			if (const auto live = weak.get()) {
				live->activate();
			}
			return true;
		},
	};
}

class ControlService final : public QObject {
public:
	ControlService();
	void refreshPolicy();
	void bindPlayerEvents();
	void reconfigure();

private:
	ControlServer _server;
	rpl::lifetime _lifetime;

};

QPointer<ControlService> Service;

ControlService::ControlService()
: QObject(QCoreApplication::instance())
, _server([this](const ControlRequest &request, const ControlPolicy &policy, ControlReply reply) {
	const auto includeAccounts = request.command == u"hello"_q
		&& policy.enabled
		&& (policy.groups[kControlSendGroup] || policy.groups[kControlPostsGroup]);
	DispatchControlRequest(request, policy, VersionText(), WindowAdapter(),
		[=](ControlResult result) {
			if (includeAccounts) {
				result.value.insert(u"accounts"_q, ControlSendAccounts());
			}
			reply(std::move(result));
		},
		RequestEmojiRender, AppControlMediaAdapter(),
		[weak = QPointer(this)](const ControlRequest &request, const ControlPolicy &policy, ControlReply reply) {
			SendControlMessage(request, policy.generation, [weak] {
				return weak ? weak->_server.policy() : ControlPolicy();
			}, std::move(reply));
		},
		[weak = QPointer(this)](const ControlRequest &request, const ControlPolicy &policy, ControlReply reply) {
			RunControlPosts(request, policy.generation, [weak] {
				return weak ? weak->_server.policy() : ControlPolicy();
			}, std::move(reply));
		});
}, [](QString path, QString error) {
	SocketPath = path;
	SocketStatus = error.isEmpty() ? path : error;
}, this, [](ControlTopic topic, const ControlPolicy &policy, auto active, ControlReply reply) {
	if (topic == ControlTopic::Lock) {
		reply({ QJsonObject{ { u"locked"_q, Core::App().passcodeLocked() } } });
	} else {
		AppControlMediaAdapter().now(std::nullopt, std::move(active), std::move(reply));
	}
}) {
	ActiveChanges() | rpl::on_next([=] {
		_server.notify(ControlTopic::Media);
		if (ControlAutomationEnabled()
			&& (ControlGroupEnabled(kControlSendGroup) || ControlGroupEnabled(kControlPostsGroup))) {
			refreshPolicy();
		}
	}, _lifetime);
	Core::App().passcodeLockChanges() | rpl::on_next([=] { refreshPolicy(); }, _lifetime);
	connect(QCoreApplication::instance(), &QCoreApplication::aboutToQuit, this, [=] {
		Consent.invalidate();
		_server.stop();
	});
	refreshPolicy();
	reconfigure();
}

void ControlService::bindPlayerEvents() {
	Media::Player::instance()->updatedNotifier() | rpl::on_next([=](const auto &state) {
		ObserveControlMusicPlayback(state);
		_server.notify(ControlTopic::Media);
	}, _lifetime);
	Media::Player::instance()->trackChanged() | rpl::on_next([=] {
		_server.notify(ControlTopic::Media);
	}, _lifetime);
}

void ControlService::refreshPolicy() {
	_server.setPolicy(CurrentControlPolicy());
	_server.notify(ControlTopic::Lock);
}

void ControlService::reconfigure() {
	_server.configure({
		.workingDirectory = cWorkingDir(),
		.configuredPath = ConfiguredControlSocketPath(),
		.defaultDirectory = [] { return psAppDataPath(); },
		.fallbackPath = QDir::homePath() + u"/Library/Application Support/Purple/control.sock"_q,
	});
}

void Changed(bool path = false) {
	Consent.invalidate();
	if (Service) {
		Service->refreshPolicy();
		if (path) Service->reconfigure();
	}
	SettingsChanges.fire({});
}

}

void StartControlServer() {
	if (!Service) Service = new ControlService();
}

void StartControlPlayerEvents() {
	if (Service) Service->bindPlayerEvents();
}

QString CurrentControlSocketPath() {
	return SocketPath.current();
}

rpl::producer<QString> ControlSocketPathValue() {
	return SocketPath.value();
}

rpl::producer<QString> ControlSocketStatusValue() {
	return SocketStatus.value();
}

rpl::producer<> ControlSettingsChanges() {
	return rpl::single(rpl::empty) | rpl::then(SettingsChanges.events());
}

bool ControlAutomationEnabled() {
	return Core::App().settings().readPref<bool>(kEnabledKey, false);
}

void DisableControlAutomation() {
	Core::App().settings().writePref<bool>(kEnabledKey, false);
	Changed();
}

quint64 BeginControlConsent() {
	const auto token = Consent.begin();
	SettingsChanges.fire({});
	return token;
}

bool AdvanceControlConsent(quint64 token) {
	return Consent.advance(token);
}

bool ConfirmControlConsent(quint64 token) {
	if (!Consent.confirm(token)) return false;
	Core::App().settings().writePref<bool>(kEnabledKey, true);
	Changed();
	return true;
}

void CancelControlConsent(quint64 token) {
	Consent.cancel(token);
	SettingsChanges.fire({});
}

ControlPolicy CurrentControlPolicy() {
	auto policy = ControlPolicy();
	policy.enabled = ControlAutomationEnabled();
	policy.locked = Core::App().passcodeLocked();
	policy.sendExceptions = ControlSendExceptions();
	policy.postChats = ControlPostChats();
	for (auto i = 0; i < kControlGroupCount; ++i) policy.groups[i] = ControlGroupEnabled(i);
	for (auto i = 0; i < kControlLockUnitCount; ++i) {
		policy.allowLocked[i] = ControlAllowLocked(ControlLockUnit(i));
	}
	return policy;
}

bool ControlAllowLocked(ControlLockUnit unit) {
	const auto index = int(unit);
	return index >= 0 && index < kControlLockUnitCount
		&& Core::App().settings().readPref<bool>(kControlLockKeys[index], kControlLockDefaults[index]);
}

void SetControlAllowLocked(ControlLockUnit unit, bool allowed) {
	const auto index = int(unit);
	if (index < 0 || index >= kControlLockUnitCount) return;
	Core::App().settings().writePref<bool>(kControlLockKeys[index], allowed);
	Changed();
}

bool ControlEmojiAllowedWhileLocked() {
	auto policy = ControlPolicy();
	policy.locked = Core::App().passcodeLocked();
	policy.allowLocked[int(ControlLockUnit::Emoji)] = ControlAllowLocked(ControlLockUnit::Emoji);
	return ControlAllowedWhileLocked(policy, ControlLockUnit::Emoji);
}

bool ControlGroupEnabled(int index) {
	return index >= 0 && index < kControlGroupCount
		&& Core::App().settings().readPref<bool>(kGroupKeys[index], kControlGroupDefaults[index]);
}

void SetControlGroupEnabled(int index, bool enabled) {
	if (index < 0 || index >= kControlGroupCount) return;
	Core::App().settings().writePref<bool>(kGroupKeys[index], enabled);
	Changed();
}

QSet<QString> ControlSendExceptions() {
	const auto data = Core::App().settings().readPref<QByteArray>(kSendExceptionsKey);
	const auto values = QJsonDocument::fromJson(data).array();
	auto result = QSet<QString>();
	for (const auto value : values) {
		const auto key = value.toString();
		if (!key.isEmpty()) {
			result.insert(key);
		}
	}
	return result;
}

void SetControlSendException(const QString &key, bool allowed) {
	if (Core::App().passcodeLocked()) {
		return;
	}
	auto keys = ControlSendExceptions();
	if (allowed) {
		keys.insert(key);
	} else {
		keys.remove(key);
	}
	auto ordered = keys.values();
	std::sort(ordered.begin(), ordered.end());
	auto values = QJsonArray();
	for (const auto &stored : ordered) {
		values.append(stored);
	}
	Core::App().settings().writePref<QByteArray>(
		kSendExceptionsKey, QJsonDocument(values).toJson(QJsonDocument::Compact));
	Changed();
}

std::map<QString, ControlPostChat> ControlPostChats() {
	return ParseControlPostChats(
		Core::App().settings().readPref<QByteArray>(kPostChatsKey));
}

void SetControlPostChat(
		const QString &key,
		const std::optional<ControlPostChat> &chat) {
	if (Core::App().passcodeLocked()) {
		return;
	}
	auto &settings = Core::App().settings();
	auto chats = ControlPostChats();
	if (chat) {
		chats[key] = *chat;
	} else {
		chats.erase(key);
	}
	auto approvals = ParseControlApprovals(
		settings.readPref<QByteArray>(kApprovalsKey));
	approvals.erase(
		ranges::remove(approvals, key, &ControlApproval::key),
		end(approvals));
	settings.writePref<QByteArray>(
		kPostChatsKey,
		SerializeControlPostChats(chats));
	settings.writePref<QByteArray>(
		kApprovalsKey,
		SerializeControlApprovals(approvals));
	Changed();
}

int ControlApprovalHours() {
	return std::clamp(
		Core::App().settings().readPref<int>(
			kApprovalHoursKey,
			kControlApprovalHours),
		1,
		kControlApprovalMaxHours);
}

void SetControlApprovalHours(int hours) {
	if (Core::App().passcodeLocked()) {
		return;
	}
	auto &settings = Core::App().settings();
	settings.writePref<QByteArray>(
		kApprovalsKey,
		SerializeControlApprovals(CapControlApprovals(
			ParseControlApprovals(settings.readPref<QByteArray>(kApprovalsKey)),
			base::unixtime::now(),
			hours)));
	settings.writePref<int>(kApprovalHoursKey, hours);
	Changed();
}

qint64 ControlPostApprovedUntil(
		const QString &key,
		bool change,
		bool locked) {
	return ControlApprovedUntil(
		ParseControlApprovals(
			Core::App().settings().readPref<QByteArray>(kApprovalsKey)),
		key,
		change,
		locked,
		base::unixtime::now(),
		ControlApprovalHours());
}

void ApproveControlPosts(const QString &key, bool change, bool locked) {
	if (Core::App().passcodeLocked()) {
		return;
	}
	const auto now = qint64(base::unixtime::now());
	auto &settings = Core::App().settings();
	auto approvals = ParseControlApprovals(
		settings.readPref<QByteArray>(kApprovalsKey));
	approvals.erase(
		ranges::remove_if(approvals, [&](const ControlApproval &approval) {
			return (approval.until <= now)
				|| (approval.key == key && approval.change == change);
		}),
		end(approvals));
	approvals.push_back({
		key,
		change,
		locked,
		now + qint64(ControlApprovalHours()) * 3600,
	});
	settings.writePref<QByteArray>(
		kApprovalsKey,
		SerializeControlApprovals(approvals));
}

QString ConfiguredControlSocketPath() {
	return DecodeControlSocketPath(Core::App().settings().readPref<QByteArray>(kPathKey));
}

bool SetControlSocketPath(const QString &path) {
	if (!ValidControlSocketPath(path)) return false;
	Core::App().settings().writePref<QByteArray>(kPathKey, path.toUtf8());
	Changed(true);
	return true;
}

}
