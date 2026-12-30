/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "purple/purple_memory_release.h"

#include "base/timer.h"
#include "core/application.h"
#include "ui/emoji_config.h"
#include "window/window_controller.h"
#include "window/window_session_controller.h"

#include <QtGui/QGuiApplication>
#include <QtGui/QWindow>

namespace Purple {
namespace {

constexpr auto kCheckEach = crl::time(60 * 1000);

// A window that is minimized, hidden, fully covered, on another Space or
// behind the lock screen is not exposed.
bool AnyWindowSeen() {
	return ranges::any_of(
		QGuiApplication::topLevelWindows(),
		&QWindow::isExposed);
}

class MemoryRelease final : public QObject {
public:
	MemoryRelease() {
		_timer.setCallback([=] { check(); });
		connect(
			qApp,
			&QGuiApplication::applicationStateChanged,
			this,
			[=](Qt::ApplicationState state) { follow(state); });
		follow(QGuiApplication::applicationState());
	}

private:
	// The active application has a window in sight, so it needs no timer.
	void follow(Qt::ApplicationState state) {
		_unseenChecks = 0;
		if (state == Qt::ApplicationActive) {
			_timer.cancel();
		} else if (!_timer.isActive()) {
			_timer.callEach(kCheckEach);
		}
	}

	void check() {
		if (!Core::IsAppLaunched() || AnyWindowSeen()) {
			_unseenChecks = 0;
			return;
		} else if (++_unseenChecks < 2) {
			// A window covered for a moment keeps its pictures.
			return;
		}
		Core::App().enumerateWindows([](not_null<Window::Controller*> window) {
			if (const auto controller = window->sessionController()) {
				controller->releaseChatBackgrounds();
			}
		});
		const auto freed = Ui::Emoji::ReleaseSheets();
		if (_unseenChecks == 2) {
			LOG(("Purple Memory: no window in sight, freed %1 KB of emoji."
				).arg(freed / 1024));
		}
	}

	base::Timer _timer;
	int _unseenChecks = 0;

};

std::unique_ptr<MemoryRelease> Instance;

} // namespace

void StartMemoryRelease() {
	if (!Instance) {
		Instance = std::make_unique<MemoryRelease>();
	}
}

void FinishMemoryRelease() {
	Instance = nullptr;
}

} // namespace Purple
