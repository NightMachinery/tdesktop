#include "purple/purple_privacy_canvas.h"

#include <QtCore/QDir>
#include <QtGui/QFontDatabase>
#include <QtGui/QPainter>
#include <QtWidgets/QApplication>
#include <QtWidgets/QLabel>
#include <QtWidgets/QLineEdit>
#include <QtWidgets/QToolButton>

#include <array>
#include <cmath>

#include <cstdlib>
#include <iostream>

namespace {

using Purple::PrivacyVisual::Canvas;
using Purple::PrivacyVisual::Frame;
using Purple::PrivacyWeather::DescribeWmoCode;
using Purple::PrivacyWeather::WeatherSnapshot;

auto Checks = 0;

void Check(bool ok, const char *description) {
	++Checks;
	if (!ok) {
		std::cerr << description << '\n';
		std::exit(EXIT_FAILURE);
	}
}

Frame Fixture(bool dark, bool day, const QLocale &locale) {
	const auto date = QDate(2026, 11, 25);
	const auto clock = QTimeZone(QByteArray("Europe/Berlin"));
	const auto now = QDateTime(date, day ? QTime(9, 40) : QTime(22, 15), clock);
	auto weather = WeatherSnapshot{
		.location = {},
		.temperatureC = day ? 14 : 8,
		.condition = DescribeWmoCode(day ? 61 : 0),
		.valid = true,
		.isDay = day,
		.zone = clock,
		.hours = {},
		.days = {},
		.code = day ? 61 : 0,
	};
	const auto first = QDateTime(now.date(), QTime(now.time().hour(), 0), clock).addSecs(3600);
	for (auto i = 0; i != 24; ++i) {
		const auto code = day ? (i < 2 ? 61 : i == 3 ? 2 : 3) : (i < 3 ? 0 : 3);
		weather.hours.push_back({ first.addSecs(i * 3600), day ? 5 + std::abs(i - 13) / 2 : 3 + std::abs(i - 11) / 2,
			i == 0 || i > 8 ? 0 : 80 - std::abs(i - 4) * 16, DescribeWmoCode(code), code });
	}
	for (auto i = 0; i != 3; ++i) {
		const auto low = day ? (i == 0 ? 10 : i == 1 ? -10 : 9) : 3 + i;
		const auto high = day ? 18 + (i % 2) : 9 + i;
		const auto code = (day || i == 2) ? 61 : i == 0 ? 2 : 3;
		weather.days.push_back({ date.addDays(i + 1), low, high, DescribeWmoCode(code), code });
	}
	return {
		.local = now,
		.locale = locale,
		.clocks = Purple::PrivacyClocks::At(now, clock, {
			{ QStringLiteral("Asia/Tehran"), QStringLiteral("Tehran") },
			{ QStringLiteral("Asia/Tokyo"), QStringLiteral("Tokyo") },
			{ QStringLiteral("America/New_York"), QStringLiteral("New York") },
		}),
		.weather = std::move(weather),
		.update = day ? QStringLiteral("Updated 09:30 · Open-Meteo") : QStringLiteral("Updated 22:00 · Open-Meteo"),
		.hint = QStringLiteral("Press Esc or q to return"),
		.motifCode = day ? 61 : 0,
		.weatherEnabled = true,
		.dark = dark,
		.day = day,
		.labels = {
			.local = QStringLiteral("Local weather"),
			.chance = QStringLiteral("Chance of precipitation"),
			.unavailable = QStringLiteral("Precipitation data unavailable"),
			.hours = [](int count) { return QStringLiteral("Next %1 hours").arg(count); },
			.days = [](int count) { return QStringLiteral("Next %1 days").arg(count); },
			.peak = [](const QString &chance, const QString &time) {
				return QStringLiteral("Peak %1 at %2").arg(chance, time);
			},
		},
	};
}

QString Render(const QDir &output, const QString &name, QSize size, Frame frame, int pixels) {
	auto canvas = Canvas();
	auto font = QFont(QStringLiteral("Open Sans"));
	font.setPixelSize(pixels);
	canvas.setFont(font);
	canvas.resize(size);
	frame.controlsTop = size.height() - 4 * pixels;
	canvas.setFrame(frame);
	canvas.show();
	QApplication::processEvents();
	const auto shot = canvas.grab();
	Check(!shot.isNull() && shot.deviceIndependentSize().toSize() == size, "production canvas fits viewport");
	Check(shot.save(output.filePath(name + QStringLiteral(".png"))), "save offscreen production canvas");
	if (name.startsWith(QStringLiteral("timeline-short"))) {
		const auto pixels = shot.toImage();
		const auto panel = frame.dark ? QColor(0x24283a) : QColor(0xf5f8f7);
		const auto ink = frame.dark ? QColor(0xf9f4ee) : QColor(0x1d3544);
		auto top = pixels.height() / 6;
		while (top < pixels.height() / 2
			&& pixels.pixelColor(pixels.width() / 2, top) != panel) {
			++top;
		}
		Check(top < pixels.height() / 2, "short fixture finds the top of the forecast panel");
		auto coveredInk = false;
		for (auto x = 6 * pixels.width() / 10; x < 9 * pixels.width() / 10; ++x) {
			coveredInk |= pixels.pixelColor(x, top - 1) == ink;
		}
		Check(!coveredInk, "current conditions clear the short forecast panel");
	}
	const auto desc = canvas.accessibleDescription();
	Check(desc.contains(frame.locale.toString(frame.local.time(), QLocale::ShortFormat)),
		"widget reports the locale-formatted time");
	Check(desc.contains(frame.locale.toString(frame.local.date(), QLocale::LongFormat)),
		"full date and year remain accessible");
	if (frame.weather) {
		Check(desc.contains(QStringLiteral("Open-Meteo")), "weather attribution is available");
		Check(!desc.contains(QStringLiteral("Private fixture town")), "weather location is private");
	}
	return desc;
}


enum class PaintState { Ready, Wrong, ArmedLow, ArmedPeak, Success, Failed };

QImage TintedMask(const QString &path, QColor foreground) {
	const auto source = QImage(path);
	Check(!source.isNull(), "load the bundled icon mask");
	auto result = QImage(source.size(), QImage::Format_ARGB32_Premultiplied);
	for (auto y = 0; y != source.height(); ++y) {
		for (auto x = 0; x != source.width(); ++x) {
			auto pixel = foreground;
			pixel.setAlpha(qGray(source.pixel(x, y)) * qAlpha(source.pixel(x, y)) / 255);
			result.setPixelColor(x, y, pixel);
		}
	}
	Check(result.pixelColor(0, 0).alpha() == 0, "glyph has no opaque corner");
	return result;
}

double RelativeLuminance(QColor color) {
	const auto linear = [](double channel) {
		return (channel <= .04045)
			? channel / 12.92
			: std::pow((channel + .055) / 1.055, 2.4);
	};
	return .2126 * linear(color.redF())
		+ .7152 * linear(color.greenF())
		+ .0722 * linear(color.blueF());
}

QImage PasscodeShot(const QDir &icons, QSize size, bool dark, PaintState state) {
	auto cover = Canvas();
	auto font = QFont(QStringLiteral("Open Sans"));
	font.setPixelSize(14);
	cover.setFont(font);
	cover.resize(size);

	const auto original = Fixture(dark, !dark, QLocale(QLocale::English, QLocale::UnitedKingdom));
	auto frame = original;
	const auto top = size.height() - 34 - 48;
	frame.controlsTop = top;
	frame.hint.clear();
	cover.setFrame(frame);
	const auto ink = dark ? QColor(0xf9f4ee) : QColor(0x1d3544);
	const auto muted = dark ? QColor(0xd3cddd) : QColor(0x233e4b);
	const auto accent = dark ? QColor(0xd1b4f1) : QColor(0x2b5473);
	const auto error = dark ? QColor(0xffaabd) : QColor(0x71152c);
	const auto success = dark ? QColor(0x8ae1b6) : QColor(0x103e2b);
	const auto color = state == PaintState::Success ? success
		: (state == PaintState::Wrong || state == PaintState::Failed) ? error
		: accent;
	const auto x = (size.width() - 366) / 2;
	const auto ready = state == PaintState::Ready;
	const auto wrong = state == PaintState::Wrong;
	const auto armed = state == PaintState::ArmedLow || state == PaintState::ArmedPeak;

	auto input = QLineEdit(&cover);
	input.setFrame(false);
	input.setEchoMode(QLineEdit::Password);
	input.setInputMethodHints(Qt::ImhHiddenText
		| Qt::ImhSensitiveData | Qt::ImhNoPredictiveText);
	input.setPlaceholderText(QStringLiteral("Passcode"));
	input.setAccessibleName(QStringLiteral("Passcode"));
	input.setFont(font);
	input.setTextMargins(0, 0, 0, 1);
	input.setStyleSheet(QStringLiteral(
		"QLineEdit { color: %1; background: transparent; border: 0; border-bottom: 1px solid %2; }"
	).arg(ink.name(), (wrong ? error : accent).name()));
	auto palette = input.palette();
	palette.setColor(QPalette::Highlight, dark ? QColor(0x693747) : QColor(0xf2ccd6));
	palette.setColor(QPalette::HighlightedText, dark ? QColor(0xffeff3) : error);
	palette.setColor(QPalette::PlaceholderText, muted);
	input.setPalette(palette);
	input.setGeometry(x + 36, top, 112, 30);
	if (wrong) {
		input.setText(QStringLiteral("fixture"));
		input.selectAll();
	}

	auto status = QLabel(&cover);
	status.setFont(font);
	status.setText(wrong ? QStringLiteral("Wrong passcode")
		: armed ? QStringLiteral("Touch the sensor")
		: state == PaintState::Success ? QStringLiteral("Unlocked")
		: state == PaintState::Failed ? QStringLiteral("Use your passcode")
		: QStringLiteral("↵ Unlock"));
	status.setStyleSheet(QStringLiteral("color: %1; background: transparent;").arg(
		(ready || armed ? muted : color).name()));
	status.setGeometry(x + 163, top, 136, 30);

	auto logout = QToolButton(&cover);
	logout.setText(QStringLiteral("Log out"));
	logout.setAccessibleName(logout.text());
	logout.setFont(font);
	logout.setFocusPolicy(Qt::StrongFocus);
	logout.setAutoRaise(true);
	logout.setStyleSheet(QStringLiteral(
		"QToolButton { color: %1; background: transparent; border: 0; }"
		"QToolButton:focus { border-bottom: 1px solid %2; }"
	).arg(muted.name(), accent.name()));
	logout.setGeometry(x + 309, top, 57, 30);
	cover.show();
	input.setFocus();
	QApplication::processEvents();
	Check(input.hasFocus(), "passcode owns initial keyboard focus");
	Check(cover.rect().contains(input.geometry()) && cover.rect().contains(logout.geometry()),
		"passcode and logout fit the window");
	Check(input.geometry().right() < status.geometry().left()
		&& status.geometry().right() < logout.geometry().left(), "single strip without overlap");
	auto shot = cover.grab();
	{
		auto p = QPainter(&shot);
		p.setRenderHint(QPainter::Antialiasing);
		const auto center = QPointF(x + 14, top + 15);
		const auto radius = 18.;
		if (!ready && !wrong) {
			auto glow = QRadialGradient(center, radius);
			auto tinted = color;
			tinted.setAlphaF(state == PaintState::ArmedLow ? .19 : .65);
			glow.setColorAt(0., tinted);
			tinted.setAlpha(0);
			glow.setColorAt(1., tinted);
			p.setPen(Qt::NoPen);
			p.setBrush(glow);
			p.drawEllipse(center, radius, radius);
		}
		const auto icon = TintedMask(icons.filePath(armed
			? QStringLiteral("passcode_finger@2x.png")
			: QStringLiteral("lock@2x.png")), ready ? ink : color);
		const auto side = armed ? 25. : 21.;
		p.drawImage(QRectF(center.x() - side / 2., center.y() - side / 2., side, side), icon);
	}
	auto pixels = shot.toImage();
	Check(pixels.deviceIndependentSize().toSize() == size, "full-size dashboard");
	const auto dpr = pixels.devicePixelRatio();
	const auto bg = pixels.pixelColor(int((x - 8) * dpr), int((top + 15) * dpr));
	const auto back = RelativeLuminance(bg);
	const auto foreground = RelativeLuminance(ready || armed ? muted : color);
	Check((std::max(back, foreground) + .05) / (std::min(back, foreground) + .05) >= 4.5,
		"strip feedback contrasts with the painted cover");
	return pixels;
}

void RenderPasscodeDashboard(const QDir &output, const QDir &icons) {
	const auto states = std::array{
		std::pair{ "ready", PaintState::Ready },
		std::pair{ "wrong", PaintState::Wrong },
		std::pair{ "armed-low", PaintState::ArmedLow },
		std::pair{ "armed-peak", PaintState::ArmedPeak },
		std::pair{ "success", PaintState::Success },
		std::pair{ "failed", PaintState::Failed },
	};
	for (const auto dark : { false, true }) {
		for (const auto narrow : { false, true }) {
			const auto size = narrow ? QSize(560, 880) : QSize(1440, 960);
			const auto base = PasscodeShot(icons, size, dark, PaintState::Ready);
			auto lowPulse = QImage();
			for (const auto &[name, state] : states) {
				const auto image = PasscodeShot(icons, size, dark, state);
				const auto height = int(base.devicePixelRatio() * (size.height() - 92));
				const auto dashboard = QRect(0, 0, base.width(), height);
				Check(image.copy(dashboard) == base.copy(dashboard),
					"credential feedback preserves the dashboard pixels");
				if (state == PaintState::ArmedLow) {
					lowPulse = image;
				} else if (state == PaintState::ArmedPeak) {
					Check(image != lowPulse, "the dashboard pulse changes between frames");
				}
				const auto file = QStringLiteral("%1-%2-%3.png").arg(
					dark ? QStringLiteral("dark") : QStringLiteral("light"),
					narrow ? QStringLiteral("narrow") : QStringLiteral("normal"),
					QString::fromLatin1(name));
				Check(image.save(output.filePath(file)), "write rendered PNG");
			}
		}
	}
}

} // namespace

int main(int argc, char **argv) {
	const auto app = QApplication(argc, argv);
	Check(argc == 4, "pass render, bundled font and menu icon directories");
	const auto fonts = QDir(QString::fromLocal8Bit(argv[2]));
	for (const auto name : { "OpenSans-Regular.ttf", "OpenSans-SemiBold.ttf" }) {
		Check(QFontDatabase::addApplicationFont(fonts.filePath(QString::fromLatin1(name))) >= 0,
			"load the app’s bundled Open Sans");
	}
	const auto output = QDir(QString::fromLocal8Bit(argv[1]));
	Check(output.mkpath(QStringLiteral(".")), "create the offscreen output directory");
	const auto british = QLocale(QLocale::English, QLocale::UnitedKingdom);
	const auto american = QLocale(QLocale::English, QLocale::UnitedStates);
	for (const auto dark : { false, true }) {
		const auto theme = dark ? QStringLiteral("-dark") : QStringLiteral("-light");
		auto frame = Fixture(dark, !dark, british);
		frame.weather->location = QStringLiteral("Private fixture town");
		frame.flat = true;
		auto desc = Render(output, QStringLiteral("timeline-full") + theme, { 1512, 982 }, frame, 14);
		Check(desc.contains(QStringLiteral("Next 24 hours")), "full layout selects 24 hours");
		Check(desc.count(QStringLiteral("chance of precipitation")) == 24, "24 accessible samples");
		Check(desc.contains(QStringLiteral("Next 3 days")), "full layout includes the daily band");
		Check(desc.contains(QStringLiteral("0%")), "known zero precipitation is accessible");
		desc = Render(output, QStringLiteral("timeline-half") + theme, { 750, 982 }, frame, 14);
		Check(desc.contains(QStringLiteral("Next 12 hours")), "half-width layout selects 12 hours");
		Check(desc.contains(QStringLiteral("Next 3 days")), "half-width layout stacks the daily summaries");
		desc = Render(output, QStringLiteral("timeline-short") + theme, { 1100, 500 }, frame, 14);
		Check(desc.contains(QStringLiteral("Next 12 hours")), "short layout keeps twelve hours");
		Check(!desc.contains(QStringLiteral("Next 3 days")), "short layout drops the daily summaries");
		Check(desc.contains(QStringLiteral("Peak 80%")), "short layout keeps the precipitation peak");
	}
	auto day = Fixture(false, true, british);
	auto dry = day;
	for (auto &hour : dry.weather->hours) {
		hour.temperatureC = 5;
		hour.precipitation = 0;
	}
	auto desc = Render(output, QStringLiteral("timeline-dry-flat"), { 1512, 982 }, dry, 14);
	Check(desc.count(QStringLiteral("0%")) == 24, "confirmed dry hours keep their real zeroes");
	Check(!desc.contains(QStringLiteral("Peak ")), "dry forecast has no rain-lane summary");
	auto sparse = day;
	sparse.weather->hours.erase(sparse.weather->hours.begin() + 5);
	for (auto &hour : sparse.weather->hours) {
		hour.precipitation = std::nullopt;
	}
	sparse.weather->hours[7].temperatureC.reset();
	sparse.weather->days[1].highC.reset();
	desc = Render(output, QStringLiteral("timeline-sparse"), { 1512, 982 }, sparse, 14);
	Check(desc.contains(QStringLiteral("Next 23 hours")), "missing hours are not counted as samples");
	Check(desc.contains(QStringLiteral("Precipitation data unavailable")), "unknown rain is exposed as unavailable");
	Check(desc.contains(QStringLiteral("low \u221210° high –")), "a partial range retains its known endpoint");
	sparse.weather->hours[2].precipitation = 90;
	Render(output, QStringLiteral("timeline-mixed-rain"), { 750, 982 }, sparse, 14);
	auto twelveHour = Fixture(true, false, american);
	twelveHour.flat = true;
	twelveHour.fahrenheit = true;
	const auto zone = QTimeZone(QByteArray("Europe/Berlin"));
	const auto beforeFallback = QDateTime(QDate(2026, 10, 24), QTime(21, 30), QTimeZone::UTC);
	twelveHour.local = beforeFallback;
	twelveHour.weather->zone = zone;
	auto i = 0;
	for (auto &hour : twelveHour.weather->hours) {
		hour.time = beforeFallback.addSecs(1800 + 3600 * i++).toTimeZone(zone);
	}
	desc = Render(output, QStringLiteral("timeline-dst-fahrenheit"), { 1512, 982 }, twelveHour, 14);
	Check(desc.contains(QStringLiteral("AM")) && desc.contains(QStringLiteral("PM")), "12-hour forecast labels");
	const auto repeatedTime = american.toString(QTime(2, 0), QLocale::ShortFormat);
	Check(desc.contains(repeatedTime + QStringLiteral(" UTC+02:00"))
		&& desc.contains(repeatedTime + QStringLiteral(" UTC+01:00")),
		"both repeated hours have distinct offsets");
	Check(desc.contains(QStringLiteral("UTC+02:00")), "different forecast offset is shown");
	Check(desc.contains(QStringLiteral("46°F")), "current conditions use the chosen units");

	auto rtl = Fixture(true, false, QLocale(QLocale::Persian, QLocale::Iran));
	rtl.clocks.front().label = QStringLiteral("یک ساعت با نام پیکربندی‌شدهٔ طولانی");
	Render(output, QStringLiteral("timeline-rtl"), { 750, 982 }, rtl, 17);
	desc = Render(output, QStringLiteral("timeline-small"), { 360, 360 }, day, 14);
	Check(!desc.contains(QStringLiteral("Next 12 hours")) && desc.contains(QStringLiteral("Tehran")),
		"compact fallback retains the first world clock and current weather");
	desc = Render(output, QStringLiteral("timeline-large-type"), { 800, 500 }, day, 21);
	Check(desc.contains(QStringLiteral("Local weather")), "large type retains current conditions");
	auto current = day;
	current.weather->hours.clear();
	desc = Render(output, QStringLiteral("timeline-daily-only"), { 1270, 810 }, current, 14);
	Check(desc.contains(QStringLiteral("Next 3 days")) && !desc.contains(QStringLiteral(" hours")),
		"daily section stands alone");
	current.weather->days.clear();
	current.update = QStringLiteral("Offline · last updated 09:30 · Open-Meteo");
	desc = Render(output, QStringLiteral("timeline-current-only"), { 1270, 810 }, current, 14);
	Check(desc.contains(QStringLiteral("Offline")) && !desc.contains(QStringLiteral("Next ")),
		"current-only layout keeps its status");
	current.weather.reset();
	current.update.clear();
	current.weatherEnabled = false;
	desc = Render(output, QStringLiteral("timeline-clocks-only"), { 1270, 810 }, current, 14);
	Check(!desc.contains(QStringLiteral("weather")), "weather off has no accessible weather text");
	current.weatherEnabled = true;
	Render(output, QStringLiteral("weather-waiting"), { 1270, 810 }, current, 14);
	current.update = QStringLiteral("Location denied");
	desc = Render(output, QStringLiteral("weather-denied"), { 1270, 810 }, current, 14);
	Check(desc.endsWith(current.update), "missing weather reason is accessible");
	const auto waiting = QImage(output.filePath(QStringLiteral("weather-waiting.png")));
	const auto denied = QImage(output.filePath(QStringLiteral("weather-denied.png")));
	const auto clockArea = QRect(0, 0, waiting.width() / 2, waiting.height());
	Check(waiting.copy(clockArea) == denied.copy(clockArea), "adding a reason holds the clocks in place");
	current.dark = true;
	current.locale = rtl.locale;
	current.update = QStringLiteral("دسترسی به مکان داده نشده است");
	desc = Render(output, QStringLiteral("weather-denied-rtl"), { 360, 360 }, current, 17);
	Check(desc.endsWith(current.update), "narrow RTL cover keeps the full accessible reason");

	auto resized = Canvas();
	resized.resize(1512, 982);
	day.controlsTop = 900;
	resized.setFrame(day);
	resized.show();
	QApplication::processEvents();
	Check(resized.accessibleDescription().contains(QStringLiteral("Next 24 hours")), "resize fixture starts full");
	resized.resize(750, 982);
	QApplication::processEvents();
	Check(resized.accessibleDescription().contains(QStringLiteral("Next 12 hours")), "resize refreshes the accessible selection");
	const auto passcode = QDir(output.filePath(QStringLiteral("passcode")));
	Check(passcode.mkpath(QStringLiteral(".")), "create passcode render directory");
	RenderPasscodeDashboard(passcode, QDir(QString::fromLocal8Bit(argv[3])));
	std::cout << Checks << " checks, 0 failures\n";
}
