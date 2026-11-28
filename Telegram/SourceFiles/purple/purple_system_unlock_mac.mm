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

#include <algorithm>
#include <cmath>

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

bool AnchorFollowsGlyph(
		not_null<QWidget*> anchor,
		NSView *host,
		NSView *root) {
	const auto bounds = host.bounds;
	const auto qt = anchor->mapTo(anchor->window(), QRectF(anchor->rect()).center());
	const auto native = [host convertPoint:NSMakePoint(NSMidX(bounds), NSMidY(bounds))
		toView:root];
	const auto rootBounds = root.bounds;
	const auto expectedX = NSMinX(rootBounds) + qt.x();
	const auto expectedY = root.isFlipped
		? NSMinY(rootBounds) + qt.y()
		: NSMaxY(rootBounds) - qt.y();
	return std::abs(native.x - expectedX) <= 1.
		&& std::abs(native.y - expectedY) <= 1.;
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
	const auto policy = LAPolicyDeviceOwnerAuthenticationWithBiometricsOrWatch;
	NSError *error = nil;
	const auto available = [prompt->context canEvaluatePolicy:policy error:&error];
	if (!available) {
		LOG(("Purple System Unlock: Biometric policy unavailable, error=%1. No embedded view.")
			.arg(qlonglong(error.code)));
		light(SystemUnlockLight::Off);
		done((error.code == LAErrorBiometryLockout) ? Result::FloodError : Result::Cancelled);
		return;
	}

	if (!lock->rect().contains(QRect(anchor->mapTo(lock, QPoint()), anchor->size()))) {
		done(Result::Cancelled);
		return;
	}
	anchor->setAttribute(Qt::WA_DontCreateNativeAncestors);
	const auto host = reinterpret_cast<NSView*>(anchor->winId());
	const auto root = reinterpret_cast<NSView*>(lock->window()->effectiveWinId());
	if (!host || !root || host.window != keyWindow || root.window != keyWindow
		|| !AnchorFollowsGlyph(anchor, host, root)) {
		LOG(("Purple System Unlock: Native host is outside the passcode glyph slot."));
		done(Result::Cancelled);
		return;
	}
	prompt->view = [[LAAuthenticationView alloc]
		initWithContext:prompt->context controlSize:NSControlSizeSmall];
	if (!prompt->view) {
		done(Result::Cancelled);
		return;
	}
	const auto fit = prompt->view.fittingSize;
	const auto bounds = host.bounds;
	if (fit.width <= 0. || fit.height <= 0. || NSIsEmptyRect(bounds)) {
		done(Result::Cancelled);
		return;
	}
	const auto scale = std::min({ 1., NSWidth(bounds) / fit.width, NSHeight(bounds) / fit.height });
	const auto width = fit.width * scale;
	const auto height = fit.height * scale;
	prompt->view.frame = NSMakeRect(
		NSMidX(bounds) - width / 2.,
		NSMidY(bounds) - height / 2.,
		width,
		height);
	prompt->view.bounds = NSMakeRect(0., 0., fit.width, fit.height);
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

	LOG(("Purple System Unlock: Embedded view attached at the passcode glyph."));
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
