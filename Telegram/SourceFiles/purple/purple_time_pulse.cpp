#include "purple/purple_time_pulse.h"

#include "base/timer.h"
#include "core/application.h"
#include "lang/lang_keys.h"
#include "main/main_account.h"
#include "main/main_session.h"
#include "purple/purple_config.h"
#include "purple/purple_privacy_screen.h"
#include "purple/purple_time_pulse_clock.h"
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
#include <numbers>

namespace Purple::TimePulse {
namespace {

constexpr auto kSample = crl::time(200);
constexpr auto kFrame = crl::time(32);
constexpr auto kBreath = crl::time(740);
constexpr auto kStatic = crl::time(960);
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

Window::Controller *ActiveWindow() {
	const auto widget = QApplication::activeWindow();
	if (!widget || QApplication::applicationState() != Qt::ApplicationActive
		|| !widget->isVisible() || widget->isMinimized() || !Uncovered()) {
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
		? tr::lng_purple_time_pulse_minutes(tr::now, lt_count, seconds / 60)
		: tr::lng_purple_time_pulse_seconds(tr::now, lt_count, seconds);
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

	void setFrame(QColor color, double opacity, const QString &label) {
		_color = color;
		_opacity = opacity;
		_label = label;
		update();
	}

protected:
	void paintEvent(QPaintEvent *) override {
		if (width() <= 1 || height() <= 1 || _opacity <= 0.) {
			return;
		}
		auto p = QPainter(this);
		const auto font = st::normalFont;
		const auto depth = std::min({
			width() / 2.,
			height() / 2.,
			double(font->height * 4),
		});
		const auto edge = [&](QRectF rect, QPointF from, QPointF to) {
			auto gradient = QLinearGradient(from, to);
			auto color = _color;
			color.setAlphaF(_opacity);
			gradient.setColorAt(0., color);
			color.setAlphaF(_opacity * .48);
			gradient.setColorAt(.24, color);
			color.setAlphaF(_opacity * .10);
			gradient.setColorAt(.58, color);
			color.setAlphaF(0.);
			gradient.setColorAt(1., color);
			p.fillRect(rect, gradient);
		};
		const auto w = width();
		const auto h = height();
		edge({ 0, 0, depth, double(h) }, { 0, 0 }, { depth, 0 });
		edge({ w - depth, 0, depth, double(h) }, { double(w), 0 }, { w - depth, 0 });
		edge({ 0, 0, double(w), depth }, { 0, 0 }, { 0, depth });
		edge({ 0, h - depth, double(w), depth }, { 0, double(h) }, { 0, h - depth });
		if (_label.isEmpty()) {
			return;
		}
		const auto padding = font->height / 2.;
		const auto metrics = QFontMetrics(font->f);
		const auto text = metrics.elidedText(_label, Qt::ElideRight, int(w - 4 * padding));
		if (text.isEmpty()) {
			return;
		}
		const auto width = metrics.horizontalAdvance(text) + 2 * padding;
		const auto bounds = QRectF((w - width) / 2., padding, width, font->height + padding);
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
	QColor _color;
	double _opacity = 0.;
	QString _label;
};

class Reminder final : public QObject {
public:
	Reminder()
	: QObject(qApp) {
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

	void preview(Window::Controller *window) {
		_index = 0;
		begin(window, kLevels.front(), 0);
	}

private:
	void refresh() {
		if (ActiveSettings().timePulse.enabled) {
			if (!_sampler.isActive()) {
				_sampler.callEach(kSample);
			}
		} else {
			_sampler.cancel();
			_clock = Clock();
			if (_index < 0) stop();
		}
		sample();
	}

	void sample() {
		const auto window = ActiveWindow();
		if (_glow && (!window || window->widget()->bodyWidget() != _glow->parentWidget())) {
			stop();
		}
		const auto &settings = ActiveSettings().timePulse;
		if (!settings.enabled) {
			return;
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
		_label = !settings.label
			? QString()
			: _index >= 0 ? PreviewLabel(level) : ElapsedLabel(elapsed);
		_started = crl::now();
		_glow->show();
		_glow->raise();
		if (!_frames.isActive()) _frames.callEach(kFrame);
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
		const auto quiet = anim::Disabled();
		const auto duration = quiet ? kStatic : kBreath * _look.breaths;
		const auto elapsed = crl::now() - _started;
		if (elapsed >= duration) {
			if (_index < 0 || _index + 1 == int(kLevels.size())) {
				stop();
			} else if (elapsed >= duration + kPreviewGap) {
				begin(window, kLevels[++_index], 0);
			} else {
				_glow->setFrame({}, 0., {});
			}
			return;
		}
		const auto shape = quiet
			? std::min({ 1., elapsed / 160., (duration - elapsed) / 280. })
			: .5 - .5 * std::cos(2. * std::numbers::pi * elapsed / kBreath);
		_glow->setFrame(QColor(_look.color), _look.strength * shape, _label);
	}

	base::Timer _sampler;
	base::Timer _frames;
	Clock _clock;
	QPointer<Glow> _glow;
	TimePulseLook _look;
	QString _label;
	crl::time _started = 0;
	int _index = -1;
	rpl::lifetime _lifetime;
};

Reminder &Instance() {
	static const auto instance = new Reminder();
	return *instance;
}

} // namespace

void Start() {
	Instance();
}

bool CanPreview(Window::Controller *window) {
	return window && window == ActiveWindow();
}

void Preview(Window::Controller *window) {
	if (CanPreview(window)) Instance().preview(window);
}

} // namespace Purple::TimePulse
