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

namespace Purple {
namespace {

constexpr auto kRestAfter = 5 * 60 * crl::time(1000);
constexpr auto kLookEach = 5 * crl::time(1000);
constexpr auto kResumeCheckEach = crl::time(500);

struct State {
	crl::time nextLook = 0;
	bool resting = false;
	base::Timer resume;
};

[[nodiscard]] bool Untouched() {
	return (crl::now() - Core::App().lastNonIdleTime() >= kRestAfter);
}

void ResumeWhenTouched(State &state) {
	if (Core::IsAppLaunched() && Untouched()) {
		return;
	}
	state.resume.cancel();
	state.resting = false;
	if (!Core::IsAppLaunched()) {
		return;
	}
	// A paused animation asks for its next frame only when it is painted, and
	// updating a window does not paint its opaque children, like the chat list.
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

} // namespace

bool AnimationsResting() {
	if (!Core::IsAppLaunched()) {
		return false;
	}
	// Not destroyed at exit: a timer must not outlive the application.
	static const auto state = new State();
	if (state->resting) {
		return true;
	}
	// Asked on every frame, and reading the last input is not free.
	const auto now = crl::now();
	if (now < state->nextLook) {
		return false;
	}
	state->nextLook = now + kLookEach;
	if (!Untouched()) {
		return false;
	}
	state->resting = true;
	state->resume.setCallback([] { ResumeWhenTouched(*state); });
	state->resume.callEach(kResumeCheckEach);
	return true;
}

} // namespace Purple
