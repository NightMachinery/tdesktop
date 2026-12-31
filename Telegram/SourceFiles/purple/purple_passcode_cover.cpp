#include "purple/purple_passcode_cover.h"

#include "lang/lang_keys.h"
#include "purple/purple_animation_rest.h"
#include "purple/purple_privacy_screen.h"
#include "ui/effects/animations.h"
#include "ui/qt_object_factory.h"
#include "ui/widgets/buttons.h"
#include "ui/widgets/fields/password_input.h"
#include "styles/style_dialogs_widget.h"
#include "styles/style_purple_passcode_cover.h"
#include "styles/style_window_lock_widgets.h"

#include <QtGui/QPainter>

#include <cmath>
#include <numbers>

namespace Purple {
namespace {

constexpr auto kPulsePeriod = 1600;
constexpr auto kPulseInterval = 32;

struct Colors {
	QColor ink;
	QColor muted;
	QColor accent;
	QColor success;
	QColor error;
};

Colors Palette() {
	return (st::windowBg->c.lightness() < 128)
		? Colors{ 0xf9f4ee, 0xd3cddd, 0xd1b4f1, 0x8ae1b6, 0xffaabd }
		: Colors{ 0x1d3544, 0x233e4b, 0x2b5473, 0x103e2b, 0x71152c };
}

} // namespace

PasscodeCover::PasscodeCover(
		not_null<QWidget*> parent,
		not_null<Ui::PasswordInput*> input,
		not_null<Ui::RoundButton*> submit,
		not_null<Ui::LinkButton*> logout)
: RpWidget(parent)
, _input(input)
, _submit(submit)
, _logout(logout)
, _backdrop(Ui::CreateChild<PrivacyBackdropWidget>(parent))
, _unlockAnchor(Ui::CreateChild<QWidget>(this)) {
	setAttribute(Qt::WA_TransparentForMouseEvents);
	setAttribute(Qt::WA_NoSystemBackground);
	_backdrop->lower();
	_unlockAnchor->setAttribute(Qt::WA_NoSystemBackground);
	_unlockAnchor->setAttribute(Qt::WA_TransparentForMouseEvents);
	_logout->setFocusPolicy(Qt::StrongFocus);
	_submit->setFocusPolicy(Qt::StrongFocus);
	refreshPalette();
	style::PaletteChanged() | rpl::on_next([=] {
		refreshPalette();
	}, lifetime());
	_pulse.setInterval(kPulseInterval);
	connect(&_pulse, &QTimer::timeout, this, [=] {
		if (anim::Disabled() || !isVisible()) {
			_pulse.stop();
		}
		update(_icon);
	});
	AnimationsRestingValue() | rpl::on_next([=](bool resting) {
		_resting = resting;
		refreshPulse();
	}, lifetime());
	_submit->sizeValue() | rpl::on_next([=] {
		resizeToParent();
	}, lifetime());
	_logout->sizeValue() | rpl::on_next([=] {
		resizeToParent();
	}, lifetime());
}

void PasscodeCover::resizeToParent() {
	const auto bounds = parentWidget()->rect();
	setGeometry(bounds);
	_backdrop->setGeometry(bounds);
	const auto y = PrivacyControlsTop(bounds.height());
	_backdrop->setControlsTop(y);

	const auto gap = st::purplePasscodeGap;
	const auto height = st::passcodeSystemUnlock.height;
	const auto fixed = height + _submit->width() + _logout->width() + 4 * gap;
	const auto content = std::max(0, bounds.width() - 2 * gap - fixed);
	const auto minField = std::min(st::purplePasscodeFieldWidth, 3 * st::passcodeSystemUnlock.width);
	const auto status = std::min(st::purplePasscodeStatusWidth, std::max(0, content - minField));
	const auto field = std::min(st::purplePasscodeFieldWidth, content - status);
	auto x = (bounds.width() - (fixed + field + status)) / 2;
	_icon = style::rtlrect(x, y, height, height, bounds.width());
	_unlockAnchor->setGeometry(_icon);
	x += height + gap;
	_input->setGeometry(style::rtlrect(x, y, field, height, bounds.width()));
	x += field + gap;
	_status = style::rtlrect(x, y, status, height, bounds.width());
	x += status + gap;
	_submit->moveToLeft(x, y + (height - _submit->height()) / 2);
	x += _submit->width() + gap;
	_logout->moveToLeft(x, y + (height - _logout->height()) / 2);
	update();
}

not_null<QWidget*> PasscodeCover::systemUnlockAnchor() const {
	return _unlockAnchor;
}

void PasscodeCover::setError(QString error) {
	_error = std::move(error);
	_input->setAccessibleDescription(_error);
	_input->setToolTip(_error);
	update();
}

void PasscodeCover::setHint(QString hint) {
	_hint = std::move(hint);
	update(_status);
}

void PasscodeCover::setLight(SystemUnlockLight light) {
	_light = light;
	refreshPulse();
}

void PasscodeCover::refreshPulse() {
	if (_light == SystemUnlockLight::Armed && !_resting && !anim::Disabled()) {
		_pulse.start();
	} else {
		_pulse.stop();
	}
	update();
}

void PasscodeCover::refreshPalette() {
	const auto colors = Palette();
	_logout->setColorOverride(colors.muted);
	_submit->setTextFgOverride(colors.ink);
	update();
}

void PasscodeCover::paintEvent(QPaintEvent *) {
	auto p = QPainter(this);
	p.setRenderHint(QPainter::Antialiasing);
	const auto colors = Palette();
	const auto color = _light == SystemUnlockLight::Success
		? colors.success
		: _light == SystemUnlockLight::Failure || !_error.isEmpty()
		? colors.error
		: _light == SystemUnlockLight::Armed ? colors.accent : colors.ink;
	const auto center = QPointF(_icon.center());
	if (_light != SystemUnlockLight::Off && !_icon.isEmpty()) {
		const auto alpha = _pulse.isActive()
			? .35 + .21 * std::cos(
				2. * std::numbers::pi * (crl::now() % kPulsePeriod) / kPulsePeriod)
			: .52;
		const auto radius = _icon.width() / 2.;
		auto glow = QRadialGradient(center, radius);
		auto start = color;
		start.setAlphaF(alpha);
		auto end = color;
		end.setAlpha(0);
		glow.setColorAt(0., start);
		glow.setColorAt(1., end);
		p.setPen(Qt::NoPen);
		p.setBrush(glow);
		p.drawEllipse(center, radius, radius);
	}
	if (_light == SystemUnlockLight::Off || !_unlockAnchor->internalWinId()) {
		const auto &icon = st::dialogsUnlockIcon;
		const auto position = QPoint(
			_icon.x() + (_icon.width() - icon.width()) / 2,
			_icon.y() + (_icon.height() - icon.height()) / 2);
		icon.paint(p, style::RightToLeft()
			? QPoint(width() - position.x() - icon.width(), position.y())
			: position, width(), color);
	}

	const auto text = !_error.isEmpty() ? _error
		: _light == SystemUnlockLight::Success ? tr::lng_purple_cover_unlock_success(tr::now)
		: _light == SystemUnlockLight::Failure ? tr::lng_purple_unlock_use_passcode(tr::now)
		: _hint;
	p.setFont(st::normalFont->f);
	p.setPen(!_error.isEmpty() ? colors.error
		: (_light == SystemUnlockLight::Success || _light == SystemUnlockLight::Failure)
		? color
		: colors.muted);
	p.drawText(_status,
		Qt::AlignVCenter | (style::RightToLeft() ? Qt::AlignRight : Qt::AlignLeft),
		QFontMetrics(p.font()).elidedText(text, Qt::ElideRight, _status.width()));
}

} // namespace Purple
