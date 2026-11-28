#include "purple/purple_system_unlock.h"

#include "base/platform/mac/base_utilities_mac.h"
#include "core/application.h"

#include <AppKit/AppKit.h>
#include <LocalAuthentication/LocalAuthentication.h>
#include <LocalAuthenticationEmbeddedUI/LAAuthenticationView.h>
#include <QtCore/QPointer>
#include <QtCore/QTimer>
#include <QtWidgets/QApplication>
#include <QtWidgets/QWidget>

namespace Purple {
namespace {

using Result = base::SystemUnlockResult;
constexpr auto kFeedbackMs = 240;

struct EmbeddedPrompt {
	~EmbeddedPrompt() {
		[view removeFromSuperview];
		[view release];
		[context release];
	}

	QPointer<QWidget> lock;
	LAContext *context = nil;
	LAAuthenticationView *view = nil;
	id resignWindow = nil;
	id resignApp = nil;
	QMetaObject::Connection destroyed;
	QMetaObject::Connection focusChanged;
	Fn<void(Result)> done;
	Fn<void(SystemUnlockLight)> light;
};

std::shared_ptr<EmbeddedPrompt> ActivePrompt;

NSWindow *KeyWindow(QWidget *lock) {
	if (!lock
		|| !NSApp.isActive
		|| !lock->isVisible()
		|| QGuiApplication::platformName() != u"cocoa"_q) {
		return nil;
	}
	const auto view = reinterpret_cast<NSView*>(lock->window()->effectiveWinId());
	const auto window = view.window;
	return (window.isKeyWindow && !window.attachedSheet) ? window : nil;
}

bool HasFocusInLock(QWidget *lock, QWidget *focus) {
	return lock && focus && (focus == lock || lock->isAncestorOf(focus));
}

void Finish(std::shared_ptr<EmbeddedPrompt> prompt, Result result) {
	if (ActivePrompt != prompt) {
		return;
	}
	if (result == Result::Success
		&& (Core::Quitting()
			|| !Core::App().passcodeLocked()
			|| !KeyWindow(prompt->lock)
			|| !HasFocusInLock(prompt->lock, QApplication::focusWidget()))) {
		result = Result::Cancelled;
	}
	ActivePrompt.reset();
	QObject::disconnect(prompt->destroyed);
	QObject::disconnect(prompt->focusChanged);
	[[NSNotificationCenter defaultCenter] removeObserver:prompt->resignWindow];
	[[NSNotificationCenter defaultCenter] removeObserver:prompt->resignApp];
	[prompt->context invalidate];
	[prompt->view removeFromSuperview];
	if (prompt->lock && !Core::Quitting()) {
		prompt->light(SystemUnlockLight::Off);
		prompt->done(result);
	}
}

void Complete(
		const std::shared_ptr<EmbeddedPrompt> &prompt,
		Result result,
		SystemUnlockLight light) {
	if (ActivePrompt != prompt || !prompt->lock || Core::Quitting()) {
		return;
	}
	prompt->light(light);
	const auto weak = std::weak_ptr(prompt);
	QTimer::singleShot(kFeedbackMs, prompt->lock.data(), [weak, result] {
		if (const auto request = weak.lock()) {
			Finish(request, result);
		}
	});
}

} // namespace

void SuggestSystemUnlock(
		not_null<QWidget*> lock,
		not_null<QWidget*> anchor,
		const QString &text,
		Fn<void(Result)> done,
		Fn<void(SystemUnlockLight)> light) {
	if (Core::Quitting()) {
		return;
	}
	const auto keyWindow = KeyWindow(lock);
	if (ActivePrompt
		|| !keyWindow
		|| !anchor->isVisible()
		|| !lock->isAncestorOf(anchor)
		|| !HasFocusInLock(lock, QApplication::focusWidget())
		|| !Core::App().passcodeLocked()) {
		done(Result::Cancelled);
		return;
	}

	auto prompt = std::make_shared<EmbeddedPrompt>();
	prompt->lock = lock.get();
	prompt->context = [[LAContext alloc] init];
	prompt->view = [[LAAuthenticationView alloc]
		initWithContext:prompt->context controlSize:NSControlSizeSmall];
	anchor->setAttribute(Qt::WA_DontCreateNativeAncestors);
	const auto host = reinterpret_cast<NSView*>(anchor->winId());
	if (!prompt->view || !host || host.window != keyWindow) {
		LOG(("Purple System Unlock: Embedded view could not attach to the lock window."));
		done(Result::Cancelled);
		return;
	}
	const auto fit = prompt->view.fittingSize;
	const auto bounds = host.bounds;
	prompt->view.frame = NSMakeRect(
		NSMidX(bounds) - fit.width / 2.,
		NSMidY(bounds) - fit.height / 2.,
		fit.width,
		fit.height);
	prompt->view.autoresizingMask = NSViewMinXMargin
		| NSViewMaxXMargin | NSViewMinYMargin | NSViewMaxYMargin;
	[host addSubview:prompt->view];

	const auto attached = (prompt->view.window == keyWindow);
	const auto binding = (prompt->view.context == prompt->context);
	if (!attached || !binding || KeyWindow(lock) != keyWindow) {
		done(Result::Cancelled);
		return;
	}

	ActivePrompt = prompt;
	prompt->done = std::move(done);
	prompt->light = std::move(light);
	const auto weak = std::weak_ptr(prompt);
	const auto cancel = [weak] {
		if (const auto request = weak.lock()) {
			Finish(request, Result::Cancelled);
		}
	};
	prompt->destroyed = QObject::connect(lock.get(), &QObject::destroyed, cancel);
	prompt->focusChanged = QObject::connect(
		qApp, &QApplication::focusChanged, lock.get(), [weak](QWidget*, QWidget *now) {
			const auto request = weak.lock();
			if (request && !HasFocusInLock(request->lock, now)) {
				Finish(request, Result::Cancelled);
			}
		});
	const auto center = NSNotificationCenter.defaultCenter;
	prompt->resignWindow = [center addObserverForName:NSWindowDidResignKeyNotification
		object:keyWindow queue:nil usingBlock:^(NSNotification*) { cancel(); }];
	prompt->resignApp = [center addObserverForName:NSApplicationDidResignActiveNotification
		object:NSApp queue:nil usingBlock:^(NSNotification*) { cancel(); }];

	const auto policy = LAPolicyDeviceOwnerAuthenticationWithBiometricsOrWatch;
	NSError *error = nil;
	const auto available = [prompt->context canEvaluatePolicy:policy error:&error];
	LOG(("Purple System Unlock: Embedded view attached. Biometric policy available=%1, error=%2.")
		.arg(int(available)).arg(qlonglong(error.code)));
	if (!available) {
		const auto result = (error.code == LAErrorBiometryLockout)
			? Result::FloodError
			: Result::Cancelled;
		Complete(prompt, result, SystemUnlockLight::Failure);
		return;
	}
	prompt->light(SystemUnlockLight::Armed);
	[prompt->context evaluatePolicy:policy
		localizedReason:Platform::Q2NSString(text)
		reply:^(BOOL success, NSError *error) {
			const auto code = error.code;
			crl::on_main([weak, success, code] {
				const auto request = weak.lock();
				if (!request) {
					return;
				}
				if (success) {
					Complete(request, Result::Success, SystemUnlockLight::Success);
				} else if (code == LAErrorBiometryLockout) {
					Complete(request, Result::FloodError, SystemUnlockLight::Failure);
				} else if (code == LAErrorAuthenticationFailed) {
					Complete(request, Result::Cancelled, SystemUnlockLight::Failure);
				} else {
					Finish(request, Result::Cancelled);
				}
			});
		}];
}

void CancelSystemUnlock(not_null<QWidget*> lock) {
	if (ActivePrompt && ActivePrompt->lock == lock.get()) {
		Finish(ActivePrompt, Result::Cancelled);
	}
}

} // namespace Purple
