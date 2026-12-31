#pragma once

#include "purple/purple_system_unlock.h"
#include "ui/rp_widget.h"

#include <QtCore/QTimer>

namespace Ui {
class LinkButton;
class PasswordInput;
class RoundButton;
} // namespace Ui

namespace Purple {

class PrivacyBackdropWidget;

class PasscodeCover final : public Ui::RpWidget {
public:
	PasscodeCover(
		not_null<QWidget*> parent,
		not_null<Ui::PasswordInput*> input,
		not_null<Ui::RoundButton*> submit,
		not_null<Ui::LinkButton*> logout);

	void resizeToParent();
	void setError(QString error);
	void setHint(QString hint);
	void setLight(SystemUnlockLight light);
	[[nodiscard]] not_null<QWidget*> systemUnlockAnchor() const;

protected:
	void paintEvent(QPaintEvent *event) override;

private:
	void refreshPalette();
	void refreshPulse();

	const not_null<Ui::PasswordInput*> _input;
	const not_null<Ui::RoundButton*> _submit;
	const not_null<Ui::LinkButton*> _logout;
	const not_null<PrivacyBackdropWidget*> _backdrop;
	const not_null<QWidget*> _unlockAnchor;
	QString _error;
	QString _hint;
	QRect _icon;
	QRect _status;
	SystemUnlockLight _light = SystemUnlockLight::Off;
	QTimer _pulse;
	bool _resting = false;
};

} // namespace Purple
