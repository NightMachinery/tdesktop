#include "purple/purple_time_pulse.h"

#include "base/timer.h"
#include "core/application.h"
#include "lang/lang_keys.h"
#include "main/main_account.h"
#include "main/main_session.h"
#include "purple/purple_config.h"
#include "purple/purple_privacy_canvas.h"
#include "purple/purple_privacy_screen.h"
#include "purple/purple_time_pulse_clock.h"
#include "purple/purple_time_pulse_glow.h"
#include "styles/style_basic.h"
#include "ui/effects/animations.h"
#include "ui/rp_widget.h"
#include "window/main_window.h"
#include "window/window_controller.h"

#include <QtCore/QPointer>
#include <QtGui/QPainter>
#include <QtWidgets/QApplication>

#include <array>
#include <cmath>
#include <memory>

namespace Purple::TimePulse {
namespace {

constexpr auto kSample = crl::time(1000);
constexpr auto kFrame = crl::time(32);
constexpr auto kSlowFrame = crl::time(64);
constexpr auto kSlowBreath = crl::time(4000);
constexpr auto kPreviewGap = crl::time(180);

constexpr auto kLevels = std::array{
	TimePulseLevel::Gentle,
	TimePulseLevel::Stronger,
	TimePulseLevel::VeryStrong,
};

Clock::Timing Timing(const TimePulseSettings &settings) {
	return {
		.interval = Clock::Milliseconds(settings.intervalSeconds) * 1000,
		.idleAfter = Clock::Milliseconds(settings.idleAfterSeconds) * 1000,
		.resetAfter = Clock::Milliseconds(settings.resetAfterSeconds) * 1000,
	};
}

bool Uncovered() {
	return !Core::App().passcodeLocked()
		&& !Core::App().screenIsLocked()
		&& !PrivacyScreenActiveAny();
}

bool Focused() {
	return QApplication::applicationState() == Qt::ApplicationActive
		&& QApplication::activeWindow();
}

Window::Controller *ActiveWindow() {
	if (!Core::IsAppLaunched()) {
		return nullptr;
	}
	if (!Focused()) {
		return nullptr;
	}
	const auto widget = QApplication::activeWindow();
	if (!widget->isVisible() || widget->isMinimized() || !Uncovered()) {
		return nullptr;
	}
	const auto window = Core::App().findWindow(widget);
	if (!window) {
		return nullptr;
	}
	const auto session = window->maybeSession();
	return (session && !session->account().loggingOut()) ? window : nullptr;
}

QString ElapsedLabel(Clock::Milliseconds elapsed) {
	const auto seconds = elapsed / 1000;
	return (seconds >= 60)
		? tr::lng_duration_minsec_minutes(tr::now, lt_count, seconds / 60)
		: tr::lng_duration_minsec_seconds(tr::now, lt_count, seconds);
}

QString PreviewLabel(TimePulseLevel level) {
	switch (level) {
	case TimePulseLevel::Gentle: return tr::lng_purple_time_pulse_gentle(tr::now);
	case TimePulseLevel::Stronger: return tr::lng_purple_time_pulse_stronger(tr::now);
	case TimePulseLevel::VeryStrong: return tr::lng_purple_time_pulse_very_strong(tr::now);
	}
	return QString();
}

class Glow final : public Ui::RpWidget {
public:
	explicit Glow(not_null<Ui::RpWidget*> parent)
	: RpWidget(parent) {
		setFocusPolicy(Qt::NoFocus);
		setAttribute(Qt::WA_TransparentForMouseEvents);
		setAttribute(Qt::WA_NoSystemBackground);
		parent->sizeValue() | rpl::on_next([=] {
			setGeometry(parent->rect());
		}, lifetime());
	}

	void setFrame(
			QColor color,
			double opacity,
			const QString &label,
			const TimePulseAppearance &appearance) {
		if (_color == color
			&& _appearance.depthScale == appearance.depthScale
			&& _appearance.rimFraction == appearance.rimFraction
			&& _appearance.tintFraction == appearance.tintFraction
			&& _opacity == opacity
			&& _label == label) {
			return;
		}
		const auto before = painted();
		_color = color;
		_appearance = appearance;
		_opacity = opacity;
		_label = label;
		update(before.united(painted()));
	}

protected:
	void paintEvent(QPaintEvent *) override {
		if (width() <= 1 || height() <= 1 || _opacity <= 0.) {
			return;
		}
		auto p = QPainter(this);
		const auto font = st::normalFont;
		PaintGlow(p, size(), _color, NormalDepth(), _opacity, _appearance);
		const auto [text, bounds] = labelLayout();
		if (text.isEmpty()) {
			return;
		}
		p.setRenderHint(QPainter::Antialiasing);
		p.setOpacity(std::min(1., _opacity * 6.));
		p.setFont(font->f);
		p.setPen(Qt::NoPen);
		p.setBrush(st::windowBg->c);
		p.drawRoundedRect(bounds, bounds.height() / 2., bounds.height() / 2.);
		p.setPen(st::windowFg->c);
		p.drawText(bounds, Qt::AlignCenter, text);
	}

private:
	struct LabelLayout {
		QString text;
		QRectF bounds;
	};

	[[nodiscard]] static double NormalDepth() {
		return st::normalFont->height * 4.;
	}

	[[nodiscard]] LabelLayout labelLayout() const {
		if (_label.isEmpty()) {
			return {};
		}
		const auto font = st::normalFont;
		const auto w = width();
		const auto padding = font->height / 2.;
		const auto metrics = QFontMetrics(font->f);
		const auto text = metrics.elidedText(_label, Qt::ElideRight, int(w - 4 * padding));
		if (text.isEmpty()) {
			return {};
		}
		const auto full = metrics.horizontalAdvance(text) + 2 * padding;
		return {
			text,
			QRectF((w - full) / 2., padding, full, font->height + padding),
		};
	}

	// The part of the window the current frame draws on.
	[[nodiscard]] QRegion painted() const {
		if (_opacity <= 0.) {
			return {};
		}
		const auto label = labelLayout().bounds;
		const auto glow = GlowRegion(size(), NormalDepth(), _appearance);
		return label.isEmpty()
			? glow
			: glow.united(label.toAlignedRect().marginsAdded({ 1, 1, 1, 1 }));
	}

	QColor _color;
	TimePulseAppearance _appearance;
	double _opacity = 0.;
	QString _label;
};

class Reminder final : public QObject {
public:
	Reminder() {
		_sampler.setCallback([=] { sample(); });
		_frames.setCallback([=] { frame(); });
		SettingsChanges() | rpl::on_next([=] { refresh(); }, _lifetime);
		PrivacyScreenChanges() | rpl::on_next([=] { sample(); }, _lifetime);
		Core::App().passcodeLockValue() | rpl::on_next([=] { sample(); }, _lifetime);
		Core::App().screenIsLockedValue() | rpl::on_next([=] { sample(); }, _lifetime);
		connect(qApp, &QGuiApplication::applicationStateChanged, this, [=] { sample(); });
		connect(qApp, &QGuiApplication::focusWindowChanged, this, [=] { sample(); });
		refresh();
	}

	~Reminder() override {
		disconnect(qApp, nullptr, this, nullptr);
		_lifetime.destroy();
		_sampler.cancel();
		stop();
	}

	void preview(Window::Controller *window) {
		if (_index >= 0) {
			stop();
			return;
		}
		_index = 0;
		begin(window, kLevels.front(), 0);
	}

private:
	void refresh() {
		if (!ActiveSettings().timePulse.enabled) {
			_sampler.cancel();
			_clock = Clock();
			if (_index < 0) stop();
		}
		sample();
	}

	void sample() {
		if (!Core::IsAppLaunched()) {
			_sampler.cancel();
			stop();
			return;
		}
		const auto window = ActiveWindow();
		if (_glow && (!window || window->widget()->bodyWidget() != _glow->parentWidget())) {
			stop();
		}
		const auto &settings = ActiveSettings().timePulse;
		if (!settings.enabled) {
			return;
		}
		// Nothing can be due without focus, and the clock measures the break
		// by itself, so the timer stops until a focus change samples again.
		if (!Focused()) {
			_sampler.cancel();
		} else if (!_sampler.isActive()) {
			_sampler.callEach(kSample);
		}
		const auto timing = Timing(settings);
		const auto reached = _clock.sample(
			timing,
			crl::now(),
			Core::App().lastNonIdleTime(),
			window != nullptr);
		if (window && reached && _index < 0) {
			begin(window, settings.levelAt(*reached), timing.interval * *reached);
		}
	}

	void begin(Window::Controller *window, TimePulseLevel level, Clock::Milliseconds elapsed) {
		if (!_glow) {
			_glow = new Glow(window->widget()->bodyWidget());
		}
		const auto &settings = ActiveSettings().timePulse;
		_look = settings.look(level);
		_appearance = TimePulseAppearanceFor(settings.boldness);
		_duration = crl::time(settings.shownSeconds()) * 1000;
		_label = !settings.label
			? QString()
			: _index >= 0 ? PreviewLabel(level) : ElapsedLabel(elapsed);
		_started = crl::now();
		_glow->show();
		_glow->raise();
		_frames.callEach((_duration >= kSlowBreath * _look.breaths) ? kSlowFrame : kFrame);
		frame();
	}

	void stop() {
		_frames.cancel();
		_index = -1;
		if (_glow) {
			_glow->hide();
			_glow->deleteLater();
			_glow = nullptr;
		}
	}

	void frame() {
		const auto window = ActiveWindow();
		if (!_glow || !window || window->widget()->bodyWidget() != _glow->parentWidget()) {
			stop();
			return;
		}
		auto quiet = anim::Disabled();
#ifdef Q_OS_MAC
		quiet = quiet || PrivacyVisual::PrefersReducedMotion();
#endif // Q_OS_MAC
		const auto elapsed = crl::now() - _started;
		if (elapsed >= _duration) {
			if (_index < 0 || _index + 1 == int(kLevels.size())) {
				stop();
			} else if (elapsed >= _duration + kPreviewGap) {
				begin(window, kLevels[++_index], 0);
			} else {
				_glow->setFrame({}, 0., {}, _appearance);
			}
			return;
		}
		// Whole steps of an 8 bit channel: a slow breath then repeats values,
		// and a repeated frame is not drawn.
		const auto opacity = _appearance.peakOpacity(_look.strength) * OpacityAt(elapsed, {
			.duration = _duration,
			.breaths = _look.breaths,
			.peakHold = _appearance.peakHold,
			.reducedMotion = quiet,
		});
		_glow->setFrame(
			QColor(_look.color),
			std::round(opacity * 255.) / 255.,
			_label,
			_appearance);
	}

	base::Timer _sampler;
	base::Timer _frames;
	Clock _clock;
	QPointer<Glow> _glow;
	TimePulseLook _look;
	TimePulseAppearance _appearance;
	QString _label;
	crl::time _started = 0;
	crl::time _duration = 0;
	int _index = -1;
	rpl::lifetime _lifetime;

};

std::unique_ptr<Reminder> ReminderInstance;

} // namespace

void Start() {
	if (!ReminderInstance) {
		ReminderInstance = std::make_unique<Reminder>();
	}
}

void Finish() {
	ReminderInstance.reset();
}

bool CanPreview(Window::Controller *window) {
	return ReminderInstance && window && window == ActiveWindow();
}

void Preview(Window::Controller *window) {
	if (CanPreview(window)) {
		ReminderInstance->preview(window);
	}
}

} // namespace Purple::TimePulse
