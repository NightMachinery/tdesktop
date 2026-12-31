/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "purple/purple_animation_rest.h"

#include "base/timer.h"
#include "core/application.h"
#include "mainwindow.h"
#include "window/window_controller.h"

#include <QtGui/QStyleHints>
#include <QtWidgets/QApplication>

namespace Purple {
namespace {

constexpr auto kRestAfter = 5 * 60 * crl::time(1000);
constexpr auto kLookEach = 5 * crl::time(1000);
constexpr auto kWatchEach = 60 * crl::time(1000);
constexpr auto kResumeCheckEach = crl::time(500);

[[nodiscard]] bool Untouched() {
	return (crl::now() - Core::App().lastNonIdleTime() >= kRestAfter);
}

// A paused animation asks for its next frame only when it is painted, and
// updating a window does not paint its opaque children, like the chat list.
void RepaintEverything() {
	Core::App().enumerateWindows([](not_null<Window::Controller*> window) {
		const auto widget = window->widget();
		widget->update();
		for (const auto child : widget->findChildren<QWidget*>()) {
			if (child->isVisible()) {
				child->update();
			}
		}
	});
}

class Rest final {
public:
	Rest();

	[[nodiscard]] bool now();
	[[nodiscard]] rpl::producer<bool> value() const;

private:
	void look();
	void start();
	void stop();

	rpl::variable<bool> _resting = false;
	crl::time _nextLook = 0;
	int _cursorFlashTime = 0;
	base::Timer _watch;
	base::Timer _resume;

};

Rest::Rest()
: _watch([=] { look(); })
, _resume([=] {
	if (!Core::IsAppLaunched() || !Untouched()) {
		stop();
	}
}) {
	_watch.callEach(kWatchEach);
}

bool Rest::now() {
	// Asked on every frame, and reading the last input is not free.
	if (!_resting.current() && crl::now() >= _nextLook) {
		look();
	}
	return _resting.current();
}

rpl::producer<bool> Rest::value() const {
	return _resting.value();
}

void Rest::look() {
	_nextLook = crl::now() + kLookEach;
	if (!_resting.current() && Core::IsAppLaunched() && Untouched()) {
		start();
	}
}

void Rest::start() {
	_watch.cancel();
	_resume.callEach(kResumeCheckEach);

	// Each blink also keeps the display timer running for a few seconds, so a
	// blinking cursor alone never lets the app sleep. Zero shows it steadily.
	_cursorFlashTime = QApplication::cursorFlashTime();
	QApplication::setCursorFlashTime(0);
	_resting = true;
}

void Rest::stop() {
	_resume.cancel();
	_watch.callEach(kWatchEach);
	QApplication::setCursorFlashTime(_cursorFlashTime);
	_resting = false;
	if (Core::IsAppLaunched()) {
		RepaintEverything();
	}
}

[[nodiscard]] Rest &Instance() {
	// Not destroyed at exit: a timer must not outlive the application.
	static const auto result = new Rest();
	return *result;
}

} // namespace

bool AnimationsResting() {
	return Core::IsAppLaunched() && Instance().now();
}

rpl::producer<bool> AnimationsRestingValue() {
	return Instance().value();
}

} // namespace Purple
