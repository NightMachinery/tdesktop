#include "purple/purple_privacy_screen.h"

#include "base/event_filter.h"
#include "base/weak_ptr.h"
#include "core/application.h"
#include "core/current_geo_location.h"
#include "core/core_settings.h"
#include "core/core_settings_proxy.h"
#include "lang/lang_keys.h"
#include "logs.h"
#include "main/main_domain.h"
#include "platform/platform_current_geo_location.h"
#include "mainwindow.h"
#include "purple/purple_config.h"
#include "purple/purple_low_data_flag.h"
#include "purple/purple_keys.h"
#include "purple/purple_privacy_canvas.h"
#include "purple/purple_privacy_clocks.h"
#include "purple/purple_privacy_state.h"
#include "purple/purple_privacy_weather.h"
#include "purple/purple_privacy_weather_location.h"
#include "purple/purple_privacy_weather_proxy.h"
#include "settings/settings_builder.h"
#include "storage/storage_domain.h"
#include "tray.h"
#include "ui/boxes/confirm_box.h"
#include "ui/effects/animations.h"
#include "ui/layers/generic_box.h"
#include "ui/widgets/buttons.h"
#include "ui/widgets/fields/input_field.h"
#include "ui/widgets/labels.h"
#include "ui/widgets/tooltip.h"
#include "ui/wrap/vertical_layout.h"
#include "window/main_window.h"
#include "window/notifications_manager.h"
#include "window/window_controller.h"
#include "window/window_session_controller.h"

#include "styles/style_boxes.h"
#include "styles/style_layers.h"
#include "styles/style_settings.h"
#include "styles/style_widgets.h"

#include <QtCore/QDateTime>
#include <QtCore/QLocale>
#include <QtCore/QPointer>
#include <QtCore/QTimer>
#include <QtGui/QBrush>
#include <QtGui/QFont>
#include <QtGui/QKeyEvent>
#include <QtGui/QTextBlock>
#include <QtGui/QTextLayout>
#include <QtNetwork/QNetworkAccessManager>
#include <QtNetwork/QNetworkReply>
#include <QtNetwork/QNetworkRequest>
#include <QtWidgets/QApplication>
#include <QtWidgets/QTextEdit>

#include <algorithm>
#include <utility>
#include <vector>

namespace Purple {
namespace {

constexpr auto kPrivacyOverlayName = "purple-privacy-overlay";

rpl::event_stream<> WeatherChanges;
PrivacyState::SurfaceTracker SurfaceState;
rpl::event_stream<bool> GlobalPrivacyChanges;
std::vector<QPointer<QWidget>> HiddenTopLevelWindows;
bool RestoringTopLevels = false;

class PrivacyOverlayWidget;
PrivacyOverlayWidget *FindOverlay(const ::Window::MainWindow *window);
void SyncAppFilterInstallation();
void RestoreSecondaryTopLevelSurfaces();

void PruneHiddenTopLevels() {
	HiddenTopLevelWindows.erase(
		std::remove_if(
			HiddenTopLevelWindows.begin(),
			HiddenTopLevelWindows.end(),
			[](const QPointer<QWidget> &w) { return w.isNull(); }),
		HiddenTopLevelWindows.end());
}

[[nodiscard]] bool HasHiddenTopLevels() {
	PruneHiddenTopLevels();
	return !HiddenTopLevelWindows.empty();
}

[[nodiscard]] bool IsRecordedHidden(const QWidget *widget) {
	return std::any_of(
		HiddenTopLevelWindows.begin(),
		HiddenTopLevelWindows.end(),
		[widget](const QPointer<QWidget> &w) { return w.data() == widget; });
}

void RecordHiddenTopLevel(QWidget *widget) {
	if (!widget || IsRecordedHidden(widget)) {
		return;
	}
	HiddenTopLevelWindows.emplace_back(widget);
}

[[nodiscard]] bool ShouldKeepTopLevelHidden(const QWidget *widget) {
	if (!widget || !widget->isWindow() || RestoringTopLevels) {
		return false;
	}
	const auto isMain = (dynamic_cast<const ::Window::MainWindow*>(widget) != nullptr);
	const auto action = PrivacyState::ClassifyTopLevelSurface(
		true,
		isMain,
		widget->windowType());
	if (action == PrivacyState::TopLevelAction::Ignore) {
		return false;
	}
	if (SurfaceState.shouldSuppressNewSurfaces()) {
		return true;
	}
	return SurfaceState.shouldKeepRecordedHidden() && IsRecordedHidden(widget);
}

void SuppressTopLevelWidget(QWidget *widget, PrivacyState::TopLevelAction action) {
	if (!widget || RestoringTopLevels) {
		return;
	}
	if (action == PrivacyState::TopLevelAction::HideAndRecordRestore) {
		RecordHiddenTopLevel(widget);
	}
	widget->hide();
	const auto weak = QPointer<QWidget>(widget);
	QTimer::singleShot(0, widget, [weak] {
		if (weak && weak->isVisible() && ShouldKeepTopLevelHidden(weak.data())) {
			weak->hide();
		}
	});
}

using PrivacyWeather::GeoPoint;
using PrivacyWeather::LocationAccess;
using PrivacyWeather::UnavailableReason;
using PrivacyWeather::WeatherSnapshot;

constexpr auto kWeatherSourcePref = "privacy_weather_source";
constexpr auto kWeatherPlacePref = "privacy_weather_place_cell";
constexpr auto kWeatherUnitsPref = "privacy_weather_units";
constexpr auto kIpLocationUrl = "https://free.freeipapi.com/api/v1/json";
constexpr auto kFreshForecast = qint64(60 * 60 * 1000);
constexpr auto kExpireForecast = qint64(24 * 60 * 60 * 1000);

QByteArray WeatherPref(std::string_view name, QByteArray fallback = {}) {
	return Core::App().settings().readPref<QByteArray>(name, std::move(fallback));
}

PrivacyWeather::TownChoice ConfigWeatherTown() {
	return PrivacyWeather::ChooseTown(
		LocalWeatherTown(),
		ActiveSettings().weatherTown.value_or(QString()));
}

QByteArray WeatherSource() {
	const auto fromConfig = PrivacyWeather::TownSource(ConfigWeatherTown().town);
	if (!fromConfig.isEmpty()) {
		return fromConfig;
	}
	const auto source = WeatherPref(kWeatherSourcePref);
	if (!source.isEmpty()) {
		return source;
	}
	const auto legacy = WeatherPref(PrivacyWeather::kLocationPref);
	const auto legacySet = !legacy.isEmpty()
		|| WeatherPref(PrivacyWeather::kLocationPref, "unset").isEmpty();
	return PrivacyWeather::EffectiveSource(source,
		legacySet ? std::make_optional(legacy) : std::nullopt);
}

std::optional<GeoPoint> ConfiguredWeatherCell() {
	if (!ConfigWeatherTown().town.isEmpty()) {
		return std::nullopt; // Looked up by name instead.
	}
	const auto parts = WeatherPref(kWeatherPlacePref).split(',');
	if (parts.size() != 2) {
		return std::nullopt;
	}
	auto latOk = false;
	auto lonOk = false;
	const auto lat = parts[0].toDouble(&latOk);
	const auto lon = parts[1].toDouble(&lonOk);
	return (latOk && lonOk) ? PrivacyWeather::RoundedCell(lat, lon) : std::nullopt;
}

QByteArray CellKey(const GeoPoint &cell) {
	return QByteArray::number(cell.latitude, 'f', 1)
		+ ',' + QByteArray::number(cell.longitude, 'f', 1);
}

bool Fahrenheit(const QLocale &locale) {
	const auto units = WeatherPref(kWeatherUnitsPref);
	return units == "f" || ((units.isEmpty() || units == "system")
		&& locale.measurementSystem() == QLocale::ImperialUSSystem);
}

QNetworkProxy WeatherProxy() {
	const auto &proxy = Core::App().settings().proxy();
	return PrivacyWeather::NetworkProxy(proxy.isSystem(), proxy.isEnabled(),
		MTP::ToNetworkProxy(proxy.selected()));
}

QString WeatherProxyMode(const QNetworkProxy &proxy) {
	switch (proxy.type()) {
	case QNetworkProxy::DefaultProxy: return u"system"_q;
	case QNetworkProxy::Socks5Proxy: return u"SOCKS5"_q;
	case QNetworkProxy::HttpProxy: return u"HTTP"_q;
	default: return u"direct"_q;
	}
}

bool WeatherSettingsVisible() {
	return !Core::App().passcodeLocked() && !PrivacyScreenActiveAny();
}

QString MissingWeatherText(UnavailableReason reason) {
	switch (reason) {
	case UnavailableReason::Hidden: return {};
	case UnavailableReason::Loading:
		return tr::lng_purple_privacy_weather_loading(tr::now);
	case UnavailableReason::LocationDenied:
		return tr::lng_purple_privacy_weather_location_denied(tr::now);
	case UnavailableReason::LocationRestricted:
		return tr::lng_purple_privacy_weather_location_restricted(tr::now);
	case UnavailableReason::LocationDisabled:
		return tr::lng_purple_privacy_weather_location_disabled(tr::now);
	case UnavailableReason::LocationPermissionNeeded:
		return tr::lng_purple_privacy_weather_location_permission(tr::now);
	case UnavailableReason::LocationUnavailable:
		return tr::lng_purple_privacy_weather_location_unavailable(tr::now);
	case UnavailableReason::TownLookupFailed:
		return tr::lng_purple_privacy_weather_town_failed(tr::now);
	case UnavailableReason::ConnectionFailed:
		return tr::lng_purple_privacy_weather_connection_failed(tr::now);
	case UnavailableReason::ProxyFailed:
		return tr::lng_purple_privacy_weather_proxy_failed(tr::now);
	case UnavailableReason::ForecastFailed:
		return tr::lng_purple_privacy_weather_forecast_failed(tr::now);
	}
	return {};
}

class WeatherStore final : public QObject {
public:
	static WeatherStore &Instance() {
		static auto *instance = new WeatherStore();
		return *instance;
	}

	[[nodiscard]] const WeatherSnapshot *snapshot(qint64 now) const {
		return _snapshot && now - _updated < kExpireForecast
			? &*_snapshot
			: nullptr;
	}

	[[nodiscard]] QString locationStatusText() const {
		return (WeatherSource() == "current")
			? PrivacyWeather::LocationStatusText(
				_locationIssue,
				_location.usingIp(),
				_location.ipFallbackPending(_ipLookup != nullptr))
			: QString();
	}

	[[nodiscard]] bool fresh(qint64 now) const {
		return snapshot(now) && !_failure && now - _updated < kFreshForecast;
	}

	[[nodiscard]] QString status(
			const QDateTime &now,
			bool enabled,
			qint64 elapsed) const {
		const auto ms = now.toMSecsSinceEpoch();
		const auto hasSnapshot = (snapshot(ms) != nullptr);
		if (!enabled || !hasSnapshot) {
			return MissingWeatherText(PrivacyWeather::MissingWeatherReason(
				enabled,
				hasSnapshot,
				_location.cell() ? std::nullopt : _locationIssue,
				_location.ipFallbackPending(_ipLookup != nullptr),
				_failure,
				elapsed));
		}
		const auto updated = QLocale::system().toString(
			QDateTime::fromMSecsSinceEpoch(_updated, now.timeZone()).time(),
			QLocale::ShortFormat);
		return PrivacyWeather::ForecastStatusText(
			updated, _failure.has_value(), fresh(ms), _location.usingIp());
	}

	void ensureFresh() {
		if (LowDataMode()) {
			return;
		}
		const auto source = WeatherSource();
		const auto now = QDateTime::currentMSecsSinceEpoch();
		const auto active = PrivacyScreenActiveAny();
		if (active && source == "current") {
			if (!_locating && now >= _nextLocationAttempt) {
				resolveLocation();
				return;
			}
			if (!_ipLookup && _location.canLookupIp(now)) {
				resolveIpLocation();
			}
		}
		if (!PrivacyWeather::CanFetchForecast(
				active,
				source != "off",
				_forecast != nullptr,
				_nextAttempt,
				now)) {
			return;
		}
		if (source == "current") {
			const auto cell = _location.cell();
			if (cell && (!_locating || _location.usingIp())) {
				fetch(*cell);
			}
		} else if (const auto cell = ConfiguredWeatherCell()) {
			fetch(*cell);
		} else if (_legacyCell) {
			fetch(*_legacyCell);
		} else {
			resolveLegacyPlace();
		}
	}

	void sourceChanged() {
		++_generation;
		setSystemLocation(std::nullopt, false);
		clearForecast();
		_legacyCell.reset();
		_nextLocationAttempt = 0;
		_locationFailures = 0;
		_locating = false;
		_locationIssue.reset();
		WeatherChanges.fire({});
	}

	void locationUnavailable(LocationAccess issue, bool attempted = false) {
		setSystemLocation(std::nullopt,
			PrivacyWeather::CanFallbackToIp(issue, attempted));
		_locationIssue = issue;
		const auto delay = PrivacyWeather::LocationRetryDelay(_locationFailures++);
		const auto retryAt = QDateTime::currentMSecsSinceEpoch() + delay;
		_nextLocationAttempt = retryAt;
		LOG(("Purple Weather: location unavailable, retry in %1 seconds").arg(delay / 1000));
		QTimer::singleShot(delay, Qt::PreciseTimer, this, [=] {
			if (_nextLocationAttempt == retryAt) {
				ensureFresh();
			}
		});
		WeatherChanges.fire({});
		if (_location.allowIp) {
			ensureFresh();
		}
	}

	void locationDeferred(LocationAccess issue) {
		if (_locationIssue != issue) {
			_locationIssue = issue;
			WeatherChanges.fire({});
		}
	}

	void resolveLocation() {
#ifdef Q_OS_MAC
		const auto access = Platform::CurrentWeatherLocationAccess();
		if (!SurfaceState.mayPromptForLocation()
			&& access == LocationAccess::NotDetermined) {
			setSystemLocation(std::nullopt, false);
			locationDeferred(access);
			return;
		}
		if (!PrivacyWeather::CanRequestLocation(access, _locationPrompted)) {
			locationUnavailable(access);
			return;
		}
		const auto allowPrompt = (access == LocationAccess::NotDetermined);
		if (allowPrompt && _location.allowIp) {
			setSystemLocation(std::nullopt, false);
			locationDeferred(access);
		}
		_locationPrompted |= allowPrompt;
#else // Q_OS_MAC
		if (!SurfaceState.mayPromptForLocation()) {
			locationDeferred(LocationAccess::Unavailable);
			return;
		}
#endif // Q_OS_MAC
		_locating = true;
		LOG(("Purple Weather: location request started"));
		const auto generation = _generation;
		const auto done = [=](Core::GeoLocation location) {
			if (generation != _generation) {
				return;
			}
			_locating = false;
			const auto cell = location.exact()
				? PrivacyWeather::RoundedCell(location.point.x(), location.point.y())
				: std::nullopt;
			if (!cell) {
#ifdef Q_OS_MAC
				const auto access = Platform::CurrentWeatherLocationAccess();
				if (access != LocationAccess::Authorized) {
					locationUnavailable(access);
					return;
				}
#endif // Q_OS_MAC
				locationUnavailable(LocationAccess::Unavailable, true);
				return;
			}
			setSystemLocation(cell, false);
			_nextLocationAttempt = QDateTime::currentMSecsSinceEpoch()
				+ PrivacyWeather::kCurrentLocationInterval;
			_locationFailures = 0;
			_locationIssue.reset();
			LOG(("Purple Weather: location request succeeded"));
			WeatherChanges.fire({});
			ensureFresh();
		};
#ifdef Q_OS_MAC
		const auto noFix = [=] {
			if (generation != _generation
				|| !_locating
				|| !PrivacyWeather::CanStartIpFallbackEarly(
					Platform::CurrentWeatherLocationAccess(),
					_location.system.has_value())) {
				return;
			}
			setSystemLocation(std::nullopt, true);
			_locationIssue = LocationAccess::Unavailable;
			WeatherChanges.fire({});
			ensureFresh();
		};
		Platform::ResolveCurrentWeatherLocation(allowPrompt, done, noFix);
#else // Q_OS_MAC
		Platform::ResolveCurrentExactLocation(done);
#endif // Q_OS_MAC
	}

	void findPlaces(
			const QString &query,
			Fn<bool()> wanted,
			Fn<void(std::vector<GeoPoint>)> done) {
		if (!wanted()) {
			return;
		}
		const auto url = PrivacyWeather::BuildGeocodeUrl(query, 5);
		if (!url) {
			done({});
			return;
		}
		const auto reply = get(*url);
		connect(reply, &QNetworkReply::finished, this, [=] {
			reply->deleteLater();
			if (reply->manager() != _nam) {
				findPlaces(query, wanted, done);
				return;
			}
			if (wanted()) {
				done(reply->error() == QNetworkReply::NoError
					? PrivacyWeather::ParsePlaces(reply->readAll())
					: std::vector<GeoPoint>());
			}
		});
	}

private:
	WeatherStore() {
		SettingsChanges() | rpl::on_next([=] {
			if (_town != ConfigWeatherTown()) {
				_town = ConfigWeatherTown();
				sourceChanged();
				ensureFresh();
			}
		}, _lifetime);
		Core::App().settings().proxy().connectionTypeChanges(
		) | rpl::on_next([=] {
			const auto proxy = WeatherProxy();
			if (_proxy == proxy) {
				return;
			}
			_proxy = proxy;
			const auto old = base::take(_nam);
			const auto interrupted = (base::take(_forecast) != nullptr);
			_ipLookup = nullptr;
			if (old) {
				for (const auto reply : old->findChildren<QNetworkReply*>()) {
					if (reply->isRunning()) {
						reply->abort();
					}
				}
				old->deleteLater();
			}
			if (interrupted || _failure) {
				_nextAttempt = 0;
			}
			ensureFresh();
		}, _lifetime);
	}

	QNetworkReply *get(const QUrl &url) {
		if (!_nam) {
			_nam = new QNetworkAccessManager(this);
			_nam->setProxy(_proxy);
		}
		auto request = QNetworkRequest(url);
		request.setRawHeader("User-Agent", PrivacyWeather::kGenericUserAgent);
		request.setRawHeader("Accept-Language", PrivacyWeather::kFixedAcceptLanguage);
		request.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
			QNetworkRequest::SameOriginRedirectPolicy);
		request.setAttribute(QNetworkRequest::CookieLoadControlAttribute,
			QNetworkRequest::Manual);
		request.setAttribute(QNetworkRequest::CookieSaveControlAttribute,
			QNetworkRequest::Manual);
		request.setAttribute(QNetworkRequest::CacheLoadControlAttribute,
			QNetworkRequest::AlwaysNetwork);
		request.setTransferTimeout(8000);
		return _nam->get(request);
	}

	void clearForecast() {
		if (const auto reply = base::take(_forecast)) {
			reply->abort();
		}
		_snapshot.reset();
		_updated = 0;
		_nextAttempt = 0;
		_failure.reset();
	}

	[[nodiscard]] std::pair<QByteArray, bool> currentLocationKey() const {
		const auto cell = _location.cell();
		return {cell ? CellKey(*cell) : QByteArray(), _location.usingIp()};
	}

	void setSystemLocation(std::optional<GeoPoint> cell, bool allowIp) {
		const auto previous = currentLocationKey();
		_location.system = std::move(cell);
		_location.allowIp = allowIp;
		if (!allowIp) {
			if (const auto reply = base::take(_ipLookup)) {
				reply->abort();
			}
		}
		if (currentLocationKey() != previous) {
			clearForecast();
		}
	}

	void resolveIpLocation() {
#ifdef Q_OS_MAC
		const auto access = Platform::CurrentWeatherLocationAccess();
		if (access != LocationAccess::Authorized) {
			locationUnavailable(access);
			return;
		}
#endif // Q_OS_MAC
		LOG(("Purple Weather: IP location lookup started, proxy mode %1").arg(
			WeatherProxyMode(_proxy)));
		const auto reply = _ipLookup = get(QUrl(QString::fromLatin1(kIpLocationUrl)));
		connect(reply, &QNetworkReply::finished, this, [=] {
			reply->deleteLater();
			if (_ipLookup != reply) {
				return;
			}
			_ipLookup = nullptr;
#ifdef Q_OS_MAC
			const auto access = Platform::CurrentWeatherLocationAccess();
			if (access != LocationAccess::Authorized) {
				locationUnavailable(access);
				return;
			}
#endif // Q_OS_MAC
			const auto previous = currentLocationKey();
			const auto error = reply->error();
			const auto status = reply->attribute(
				QNetworkRequest::HttpStatusCodeAttribute).toInt();
			const auto cell = (error == QNetworkReply::NoError && status == 200)
				? PrivacyWeather::ParseIpLocation(reply->readAll())
				: std::nullopt;
			_location.ipLookupFinished(cell, QDateTime::currentMSecsSinceEpoch());
			if (!cell) {
				LOG(("Purple Weather: IP location lookup failed, network error %1, HTTP status %2"
					).arg(int(error)).arg(status));
			} else {
				LOG(("Purple Weather: IP location lookup succeeded"));
			}
			if (currentLocationKey() != previous) {
				clearForecast();
			}
			WeatherChanges.fire({});
			if (cell) {
				ensureFresh();
			}
		});
		WeatherChanges.fire({});
	}

	void resolveLegacyPlace() {
		const auto town = ConfigWeatherTown().town;
		const auto url = PrivacyWeather::BuildGeocodeUrl(!town.isEmpty()
			? town
			: QString::fromUtf8(WeatherPref(PrivacyWeather::kLocationPref)));
		if (!url) {
			fail(UnavailableReason::TownLookupFailed);
			return;
		}
		const auto reply = _forecast = get(*url);
		connect(reply, &QNetworkReply::finished, this, [=] {
			reply->deleteLater();
			if (_forecast != reply) {
				return;
			}
			_forecast = nullptr;
			if (reply->error() != QNetworkReply::NoError) {
				fail(UnavailableReason::TownLookupFailed, reply);
				return;
			}
			_legacyCell = PrivacyWeather::ParseGeocodeResponse(reply->readAll(), {});
			if (_legacyCell) {
				ensureFresh();
			} else {
				fail(UnavailableReason::TownLookupFailed, reply);
			}
		});
	}

	void fetch(const GeoPoint &cell) {
		LOG(("Purple Weather: forecast request started, proxy mode %1").arg(
			WeatherProxyMode(_proxy)));
		const auto reply = _forecast = get(PrivacyWeather::BuildForecastUrl(
			cell.latitude,
			cell.longitude));
		connect(reply, &QNetworkReply::finished, this, [=] {
			reply->deleteLater();
			if (_forecast != reply) {
				return;
			}
			_forecast = nullptr;
			if (reply->error() != QNetworkReply::NoError) {
				fail(UnavailableReason::ForecastFailed, reply);
				return;
			}
			auto snapshot = PrivacyWeather::ParseForecastResponse(reply->readAll(), {});
			if (!snapshot) {
				fail(UnavailableReason::ForecastFailed, reply);
				return;
			}
			_updated = QDateTime::currentMSecsSinceEpoch();
			_nextAttempt = _updated + PrivacyWeather::kRefreshIntervalMs;
			_failure.reset();
			_snapshot = std::move(snapshot);
			LOG(("Purple Weather: forecast loaded"));
			WeatherChanges.fire({});
		});
	}

	void fail(UnavailableReason reason, QNetworkReply *reply = nullptr) {
		const auto retryAfter = reply ? reply->rawHeader("Retry-After") : QByteArray();
		const auto operation = (reason == UnavailableReason::TownLookupFailed)
			? u"town lookup"_q : u"forecast"_q;
		if (reply) {
			const auto status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
			LOG(("Purple Weather: %1 failed, network error %2, HTTP status %3, proxy mode %4"
				).arg(operation).arg(int(reply->error())).arg(status).arg(WeatherProxyMode(_proxy)));
		} else {
			LOG(("Purple Weather: no saved town to look up"));
		}
		auto ok = false;
		const auto retrySeconds = retryAfter.toLongLong(&ok);
		const auto now = QDateTime::currentMSecsSinceEpoch();
		const auto parsedDate = QDateTime::fromString(
			QString::fromLatin1(retryAfter),
			Qt::RFC2822Date);
		const auto retry = ok
			? std::clamp(retrySeconds, qint64(0), qint64(86400)) * 1000
			: parsedDate.isValid()
			? parsedDate.toMSecsSinceEpoch() - now
			: 0;
		_nextAttempt = now + std::max(PrivacyWeather::kFailureBackoffMs, retry);
		_failure = reply ? PrivacyWeather::RequestFailureReason(reply->error(), reason) : reason;
		WeatherChanges.fire({});
	}

	QNetworkProxy _proxy = WeatherProxy();
	PrivacyWeather::TownChoice _town = ConfigWeatherTown();
	QNetworkAccessManager *_nam = nullptr;
	QNetworkReply *_forecast = nullptr;
	QNetworkReply *_ipLookup = nullptr;
	PrivacyWeather::CurrentLocation _location;
	std::optional<GeoPoint> _legacyCell;
	std::optional<WeatherSnapshot> _snapshot;
	qint64 _nextLocationAttempt = 0;
	int _locationFailures = 0;
	qint64 _nextAttempt = 0;
	qint64 _updated = 0;
	uint64 _generation = 0;
	std::optional<UnavailableReason> _failure;
	std::optional<LocationAccess> _locationIssue;
	bool _locating = false;
#ifdef Q_OS_MAC
	bool _locationPrompted = false;
#endif // Q_OS_MAC
	rpl::lifetime _lifetime;

};

void ChangeWeatherSource(QByteArray source, std::optional<GeoPoint> place = {}) {
	auto &settings = Core::App().settings();
	settings.writePref<QByteArray>(kWeatherSourcePref, source);
	settings.writePref<QByteArray>(kWeatherPlacePref, place ? CellKey(*place) : QByteArray());
	settings.writePref<QByteArray>(PrivacyWeather::kLocationPref, QByteArray());
	WeatherStore::Instance().sourceChanged();
	Core::App().saveSettingsDelayed();
}

class PrivacyOverlayWidget final : public Ui::RpWidget {
public:
	explicit PrivacyOverlayWidget(not_null<::MainWindow*> window)
	: RpWidget(window->bodyWidget())
	, _window(window)
	, _backdrop(Ui::CreateChild<PrivacyBackdropWidget>(this))
	, _returnButton(Ui::CreateChild<Ui::RoundButton>(
		this,
		rpl::single(QStringLiteral("Return")),
		st::defaultActiveButton))
	, _lockButton(Ui::CreateChild<Ui::RoundButton>(
		this,
		rpl::single(QStringLiteral("Lock with passcode")),
		st::defaultLightButton)) {
		setObjectName(QString::fromLatin1(kPrivacyOverlayName));
		setFocusPolicy(Qt::StrongFocus);
		setAttribute(Qt::WA_OpaquePaintEvent);
		_returnButton->setClickedCallback([=] { DismissPrivacyScreen(); });
		_lockButton->setClickedCallback([=] { triggerLockWithPasscode(); });
		_lockButton->hide();
	}

	void activate(QRect body) {
		if (!_active) {
			_previousFocus = _window->focusWidget();
			_previousSession = base::make_weak(_window->controller().sessionController());
		}
		_active = true;
		refreshControls();
		setGeometry(body);
		layoutButtons();
		show();
		raise();
		if (SurfaceState.mayDismissCover()
			&& QApplication::activeWindow() == _window) {
			setFocus(Qt::OtherFocusReason);
		}
		_window->updateTitle();
		_window->updateControlsGeometry();
		_window->fixOrder();
	}

	void refreshControls() {
		const auto coverOnly = SurfaceState.mayDismissCover();
		const auto canLock = coverOnly
			&& Core::App().domain().local().hasLocalPasscode();
		_returnButton->setVisible(coverOnly);
		_lockButton->setVisible(canLock);
		_backdrop->setInteractiveHint(!coverOnly
			? QString()
			: canLock
			? tr::lng_purple_cover_return_lock(tr::now)
			: tr::lng_purple_cover_return(tr::now));
		layoutButtons();
	}

	void dismissLocal() {
		if (!_active) {
			return;
		}
		_active = false;
		const auto focus = std::exchange(_previousFocus, {});
		const auto session = std::exchange(_previousSession, {});
		const auto coveredFocus = _window->focusWidget();
		if (coveredFocus && (coveredFocus == this || isAncestorOf(coveredFocus))) {
			// Hiding a focused widget makes Qt advance to the next tab stop.
			coveredFocus->clearFocus();
		}
		hide();
		_window->updateTitle();
		_window->updateControlsGeometry();
		_window->fixOrder();
		const auto locked = Core::App().passcodeLocked() || _window->controller().locked();
		if (PrivacyState::CanRestoreFocus(locked,
				session && session.get() == _window->controller().sessionController(),
				focus && focus->window() == _window && !isAncestorOf(focus),
				focus && focus->isVisible() && focus->isEnabled())) {
			focus->setFocus(Qt::OtherFocusReason);
		} else if (QApplication::activeWindow() == _window) {
			_window->setInnerFocus();
		}
	}

	[[nodiscard]] bool active() const {
		return _active;
	}

	bool filterWindowEvent(QWidget *widget, QEvent *event) {
		if (!_active) {
			return false;
		}
		// Never block the passcode/setup-email lock screen or its boxes when locked.
		if (Core::App().passcodeLocked() || _window->controller().locked()) {
			return false;
		}

		const auto type = event->type();
		const auto insideOverlay = (widget == this) || isAncestorOf(widget);

		if (type == QEvent::WindowActivate) {
			raise();
			setFocus(Qt::OtherFocusReason);
			return false;
		}
		if (type == QEvent::FocusIn && !insideOverlay) {
			setFocus(Qt::OtherFocusReason);
			return true;
		}
		if ((type == QEvent::InputMethod
				|| type == QEvent::InputMethodQuery
				|| type == QEvent::DragEnter
				|| type == QEvent::DragMove
				|| type == QEvent::Drop)
			&& !insideOverlay) {
			event->ignore();
			return true;
		}
		if (type != QEvent::KeyPress
			&& type != QEvent::KeyRelease
			&& type != QEvent::ShortcutOverride
			&& type != QEvent::Shortcut) {
			return false;
		}
		if (type == QEvent::ShortcutOverride || type == QEvent::Shortcut) {
			event->accept();
			return true;
		}
		if (type == QEvent::KeyRelease) {
			return true;
		}
		const auto *ke = static_cast<QKeyEvent*>(event);
		const auto mods = ke->modifiers() & ~Qt::KeypadModifier;
		if (!ke->isAutoRepeat() && !mods) {
			const auto key = ModalPhysicalKey(*ke);
			if (ke->key() == Qt::Key_Escape
				|| ke->key() == Qt::Key_F8
				|| key == Qt::Key_Q) {
				DismissPrivacyScreen();
			} else if (key == Qt::Key_L) {
				triggerLockWithPasscode();
			} else if (ke->key() == Qt::Key_Return || ke->key() == Qt::Key_Enter) {
				if (_lockButton->hasFocus() && _lockButton->isVisible()) {
					triggerLockWithPasscode();
				} else {
					DismissPrivacyScreen();
				}
			}
		}
		// Swallow every keystroke while privacy screen is active.
		return true;
	}

protected:
	void resizeEvent(QResizeEvent *e) override {
		RpWidget::resizeEvent(e);
		_backdrop->setGeometry(rect());
		layoutButtons();
	}

private:
	void triggerLockWithPasscode() {
		if (SurfaceState.mayDismissCover()
			&& Core::App().domain().local().hasLocalPasscode()) {
			Core::App().lockByPasscode();
		}
	}

	void layoutButtons() {
		const auto rw = std::max(120, _returnButton->width());
		_returnButton->resize(rw, _returnButton->height());
		const auto y = PrivacyControlsTop(height());
		_backdrop->setControlsTop(y);
		if (!_lockButton->isHidden()) {
			const auto lw = std::max(168, _lockButton->width());
			_lockButton->resize(lw, _lockButton->height());
			constexpr auto kGap = 12;
			const auto total = rw + kGap + lw;
			const auto startX = (width() - total) / 2;
			_returnButton->move(startX, y);
			_lockButton->move(startX + rw + kGap, y);
		} else {
			_returnButton->move((width() - rw) / 2, y);
		}
	}

	const not_null<::MainWindow*> _window;
	PrivacyBackdropWidget *_backdrop = nullptr;
	Ui::RoundButton *_returnButton = nullptr;
	Ui::RoundButton *_lockButton = nullptr;
	QPointer<QWidget> _previousFocus;
	base::weak_ptr<Window::SessionController> _previousSession;
	bool _active = false;
};

// Single app-level event filter for privacy screen input hardening and
// live interception of auxiliary top-level surfaces shown after activation.
class PrivacyAppFilter final : public QObject {
public:
	static PrivacyAppFilter &Instance() {
		static auto *instance = new PrivacyAppFilter(qApp);
		return *instance;
	}

	void ensurePasscodeSubscription() {
		if (_subscribedPasscode) {
			return;
		}
		_subscribedPasscode = true;
		Core::App().passcodeLockValue() | rpl::on_next([](bool locked) {
			const auto shouldRestore = SurfaceState.onPasscodeLockChanged(
				locked,
				HasHiddenTopLevels());
			if (shouldRestore) {
				RestoreSecondaryTopLevelSurfaces();
			}
			SyncAppFilterInstallation();
		}, _lifetime);
	}

	void setInstalled(bool installed) {
		if (!qApp || _installed == installed) {
			return;
		}
		_installed = installed;
		if (installed) {
			qApp->installEventFilter(this);
		} else {
			qApp->removeEventFilter(this);
		}
	}

protected:
	bool eventFilter(QObject *watched, QEvent *event) override {
		if (!watched || !watched->isWidgetType()) {
			return QObject::eventFilter(watched, event);
		}
		auto *widget = static_cast<QWidget*>(watched);
		const auto type = event->type();

		if (!RestoringTopLevels
			&& widget->isWindow()
			&& (type == QEvent::Show || type == QEvent::WindowActivate)) {
			const auto isMain = (dynamic_cast<::Window::MainWindow*>(widget) != nullptr);
			const auto action = PrivacyState::ClassifyTopLevelSurface(
				true,
				isMain,
				widget->windowType());
			if (action != PrivacyState::TopLevelAction::Ignore
				&& (SurfaceState.shouldSuppressNewSurfaces()
					|| (SurfaceState.shouldKeepRecordedHidden()
						&& IsRecordedHidden(widget)))) {
				SuppressTopLevelWidget(widget, action);
				return false;
			}
		}

		if (SurfaceState.privacyActive) {
			if (auto *mainWindow = dynamic_cast<::Window::MainWindow*>(widget->window())) {
				if (auto *overlay = FindOverlay(mainWindow); overlay && overlay->active()) {
					if (overlay->filterWindowEvent(widget, event)) {
						return true;
					}
				}
			}
		}
		return QObject::eventFilter(watched, event);
	}

private:
	explicit PrivacyAppFilter(QObject *parent) : QObject(parent) {}

	bool _installed = false;
	bool _subscribedPasscode = false;
	rpl::lifetime _lifetime;
};

void SyncAppFilterInstallation() {
	PrivacyAppFilter::Instance().setInstalled(SurfaceState.needsAppFilter());
}

PrivacyOverlayWidget *FindOverlay(const ::Window::MainWindow *window) {
	if (!window) {
		return nullptr;
	}
	const auto body = const_cast<::Window::MainWindow*>(window)->bodyWidget();
	if (!body) {
		return nullptr;
	}
	return dynamic_cast<PrivacyOverlayWidget*>(
		body->findChild<QWidget*>(
			QString::fromLatin1(kPrivacyOverlayName),
			Qt::FindDirectChildrenOnly));
}

PrivacyOverlayWidget *EnsureOverlay(not_null<::MainWindow*> window) {
	if (const auto existing = FindOverlay(window.get())) {
		return existing;
	}
	auto *overlay = new PrivacyOverlayWidget(window);
	overlay->hide();
	return overlay;
}

void HideSecondaryTopLevelSurfaces() {
	Ui::Tooltip::Hide();
	while (auto *popup = QApplication::activePopupWidget()) {
		popup->close();
		if (QApplication::activePopupWidget() == popup) {
			popup->hide();
			break;
		}
	}
	PruneHiddenTopLevels();
	for (auto *w : QApplication::topLevelWidgets()) {
		if (!w || !w->isVisible()) {
			continue;
		}
		const auto isMain = (dynamic_cast<::Window::MainWindow*>(w) != nullptr);
		const auto action = PrivacyState::ClassifyTopLevelSurface(
			true,
			isMain,
			w->windowType());
		if (action == PrivacyState::TopLevelAction::Ignore) {
			continue;
		}
		// Hide auxiliary Purple windows (call panels, group call windows, Instant View,
		// bot web apps, custom notifications) without closing or ending active calls.
		SuppressTopLevelWidget(w, action);
	}
}

void RestoreSecondaryTopLevelSurfaces() {
	auto list = std::move(HiddenTopLevelWindows);
	HiddenTopLevelWindows.clear();
	RestoringTopLevels = true;
	for (const auto &weak : list) {
		if (weak) {
			weak->show();
		}
	}
	RestoringTopLevels = false;
}

void RefreshMenusAndTitles() {
	Core::App().tray().updateIconCounters();
	Core::App().enumerateWindows([](not_null<Window::Controller*> ctrl) {
		if (const auto w = ctrl->widget()) {
			w->updateTitle();
			w->updateGlobalMenu();
		}
	});
}

} // namespace

PrivacyBackdropWidget::PrivacyBackdropWidget(not_null<QWidget*> parent)
: RpWidget(parent)
, _canvas(new PrivacyVisual::Canvas(this)) {
	setFocusPolicy(Qt::NoFocus);
	setAttribute(Qt::WA_TransparentForMouseEvents);
	_canvas->setFont(st::normalFont->f);

	auto *tick = new QTimer(this);
	tick->setInterval(1000);
	connect(tick, &QTimer::timeout, this, [this, last = qint64(-1)]() mutable {
		const auto minute = QDateTime::currentMSecsSinceEpoch() / 60000;
		if (isVisible() && last != minute) {
			last = minute;
			refreshCanvas();
			refreshWeatherIfConfigured();
		}
	});
	connect(qApp, &QApplication::applicationStateChanged, this, [this] {
		if (isVisible()) {
			refreshCanvas();
			refreshWeatherIfConfigured();
		}
	});
	tick->start();

	WeatherChanges.events() | rpl::on_next([this] {
		if (isVisible()) {
			refreshCanvas();
		}
	}, _weatherLifetime);
	style::PaletteChanged() | rpl::on_next([this] {
		refreshCanvas();
	}, _weatherLifetime);
}

PrivacyBackdropWidget::~PrivacyBackdropWidget() = default;

void PrivacyBackdropWidget::setInteractiveHint(const QString &hint) {
	_hint = hint;
	refreshCanvas();
}

void PrivacyBackdropWidget::setControlsTop(int top) {
	if (_controlsTop == top) {
		return;
	}
	_controlsTop = top;
	refreshCanvas();
}

void PrivacyBackdropWidget::resizeEvent(QResizeEvent *event) {
	RpWidget::resizeEvent(event);
	_canvas->setGeometry(rect());
}

void PrivacyBackdropWidget::showEvent(QShowEvent *event) {
	RpWidget::showEvent(event);
	_weatherLoading.start();
	QTimer::singleShot(PrivacyWeather::kLoadingDelayMs, Qt::PreciseTimer, this, [this] {
		if (isVisible()) {
			refreshCanvas();
		}
	});
	refreshCanvas();
	refreshWeatherIfConfigured();
}

void PrivacyBackdropWidget::refreshWeatherIfConfigured() {
	if (isVisible()) {
		WeatherStore::Instance().ensureFresh();
	}
}

void PrivacyBackdropWidget::refreshCanvas() {
	const auto utc = QDateTime::currentDateTimeUtc();
	const auto zone = QTimeZone::systemTimeZone();
	const auto local = utc.toTimeZone(zone);
	const auto locale = QLocale::system();
	const auto ms = utc.toMSecsSinceEpoch();
	const auto &weather = WeatherStore::Instance();
	const auto forecast = weather.snapshot(ms);
	const auto fresh = weather.fresh(ms);
	const auto weatherEnabled = (WeatherSource() != "off");
	const auto elapsed = _weatherLoading.isValid() ? _weatherLoading.elapsed() : 0;
	const auto localDay = local.time().hour() >= 7 && local.time().hour() < 19;
	auto flat = anim::Disabled();
#ifdef Q_OS_MAC
	flat = flat || PrivacyVisual::PrefersFlatColors();
#endif // Q_OS_MAC
	_canvas->setFrame({
		.local = local,
		.locale = locale,
		.clocks = PrivacyClocks::At(utc, zone, ActiveSettings().worldClocks),
		.weather = forecast ? std::make_optional(*forecast) : std::nullopt,
		.update = weather.status(local, weatherEnabled, elapsed),
		.hint = _hint,
		.controlsTop = _controlsTop,
		.motifCode = fresh ? forecast->code : 0,
		.weatherEnabled = weatherEnabled,
		.dark = st::windowBg->c.lightness() < 128,
		.day = fresh ? forecast->isDay.value_or(localDay) : localDay,
		.flat = flat,
		.fahrenheit = Fahrenheit(locale),
		.labels = {
			.local = tr::lng_purple_privacy_weather_local(tr::now),
			.chance = tr::lng_purple_privacy_weather_chance(tr::now),
			.unavailable = tr::lng_purple_privacy_weather_precipitation_unavailable(tr::now),
			.hours = [](int count) {
				return tr::lng_purple_privacy_weather_hours(tr::now, lt_count, count);
			},
			.days = [](int count) {
				return tr::lng_purple_privacy_weather_days(tr::now, lt_count, count);
			},
			.peak = [](const QString &chance, const QString &time) {
				return tr::lng_purple_privacy_weather_peak(
					tr::now, lt_value, chance, lt_time, time);
			},
		},
	});
}

bool PrivacyScreenActiveAny() {
	return SurfaceState.privacyActive;
}

rpl::producer<bool> PrivacyScreenChanges() {
	return GlobalPrivacyChanges.events();
}

bool PrivacyScreenActive(const ::Window::MainWindow *window) {
	if (SurfaceState.privacyActive) {
		return true;
	}
	const auto overlay = FindOverlay(window);
	return overlay && overlay->active();
}

void SyncPrivacyScreenForWindow(not_null<::MainWindow*> window) {
	if (!SurfaceState.privacyActive || !window->bodyWidget()) {
		return;
	}
	EnsureOverlay(window)->activate(window->bodyWidget()->rect());
}

namespace {

void ActivatePrivacyScreen(::MainWindow *invoking = nullptr) {
	SyncAppFilterInstallation();
	Core::App().closeMediaViewAndPanelsForPrivacy();
	Core::App().notifications().clearAllFast();
	HideSecondaryTopLevelSurfaces();
	Core::App().enumerateWindows([](not_null<Window::Controller*> ctrl) {
		if (const auto w = ctrl->widget(); w && w->bodyWidget()) {
			EnsureOverlay(w)->activate(w->bodyWidget()->rect());
		}
	});
	if (invoking && invoking->bodyWidget()
		&& (!FindOverlay(invoking) || !FindOverlay(invoking)->active())) {
		EnsureOverlay(invoking)->activate(invoking->bodyWidget()->rect());
	}
	GlobalPrivacyChanges.fire(true);
	RefreshMenusAndTitles();
	Core::App().notifications().updateAll();
}

} // namespace

int PrivacyControlsTop(int coverHeight) {
	return std::max(16, coverHeight - st::defaultActiveButton.height - 48);
}

void TogglePrivacyScreen(not_null<::MainWindow*> window) {
	if (SurfaceState.privacyActive) {
		DismissPrivacyScreen();
		return;
	}
	if (Core::App().passcodeLocked()) {
		return;
	}
	PrivacyAppFilter::Instance().ensurePasscodeSubscription();
	SurfaceState.onActivate(false);
	ActivatePrivacyScreen(window);
}

void BeginPrivacyPasscodeLock() {
	PrivacyAppFilter::Instance().ensurePasscodeSubscription();
	if (SurfaceState.beginPasscodeDashboard()) {
		if (Core::App().domain().started()) {
			ActivatePrivacyScreen();
		} else {
			SyncAppFilterInstallation();
			GlobalPrivacyChanges.fire(true);
		}
	} else {
		Core::App().enumerateWindows([](not_null<Window::Controller*> ctrl) {
			if (const auto overlay = FindOverlay(ctrl->widget())) {
				overlay->refreshControls();
			}
		});
	}
}

void FinishPrivacyPasscodeUnlock() {
	if (SurfaceState.finishPasscodeDashboard(Core::App().passcodeLocked())) {
		DismissPrivacyScreen();
	}
}

void DismissPrivacyScreen() {
	if (!SurfaceState.mayDismissCover() || Core::App().passcodeLocked()) {
		return;
	}
	const auto locked = Core::App().passcodeLocked();
	const auto shouldRestoreNow = SurfaceState.onDismiss(
		locked,
		HasHiddenTopLevels());
	Core::App().enumerateWindows([](not_null<Window::Controller*> ctrl) {
		if (const auto w = ctrl->widget()) {
			if (auto *overlay = FindOverlay(w)) {
				overlay->dismissLocal();
			}
		}
	});
	if (shouldRestoreNow) {
		RestoreSecondaryTopLevelSurfaces();
	}
	SyncAppFilterInstallation();
	GlobalPrivacyChanges.fire(false);
	RefreshMenusAndTitles();
	Core::App().notifications().updateAll();
	if (!locked) {
		Core::App().checkStartUrls();
	}
}

void UpdatePrivacyScreenLayout(not_null<::MainWindow*> window, QRect body) {
	if (auto *overlay = FindOverlay(window.get()); overlay && overlay->active()) {
		overlay->setGeometry(body);
		if (!Core::App().passcodeLocked() && !window->controller().locked()) {
			overlay->raise();
		}
	}
}

void RaisePrivacyScreen(not_null<::MainWindow*> window) {
	if (auto *overlay = FindOverlay(window.get()); overlay && overlay->active()) {
		overlay->raise();
	}
}

static QString WeatherChoiceText() {
	const auto source = WeatherSource();
	const auto config = ConfigWeatherTown();
	const auto value = (source == "current")
		? u"Approximate location"_q
		: (source == "off")
		? u"Off"_q
		: config.town.isEmpty()
		? u"Configured place"_q
		: config.town;
	return config.town.isEmpty()
		? value
		: config.local
		? u"%1 (this device)"_q.arg(value)
		: u"%1 (all devices)"_q.arg(value);
}

void ShowPrivacyWeatherSettings(not_null<Window::SessionController*> controller) {
	if (!WeatherSettingsVisible()) {
		return;
	}
	controller->show(Box([=](not_null<Ui::GenericBox*> box) {
		box->setTitle(rpl::single(u"Privacy screen weather"_q));
		if (const auto config = ConfigWeatherTown(); !config.town.isEmpty()) {
			const auto text = [] {
				const auto status = WeatherStore::Instance().locationStatusText();
				return WeatherChoiceText()
					+ (status.isEmpty() ? QString() : u"\n"_q + status);
			};
			box->addRow(object_ptr<Ui::FlatLabel>(box, rpl::single(text())
				| rpl::then(WeatherChanges.events() | rpl::map(text)),
				st::boxLabel));
			box->addRow(object_ptr<Ui::FlatLabel>(box, rpl::single(config.local
				? u"Set by weather_town in local.toml on this device. "
					"Remove it there to use the town shared by all devices."_q
				: u"Set by weather_town in settings.toml, for all devices. "
					"Add weather_town to local.toml to change only this "
					"device."_q), st::boxLabel));
			box->addButton(rpl::single(u"Close"_q), [=] { box->closeBox(); });
			return;
		}
		box->addRow(object_ptr<Ui::FlatLabel>(box, rpl::single(
			u"Weather uses approximate current location by default. Open-Meteo "
			"receives the rounded area for forecasts and the text you "
			"submit for town searches. If the system cannot provide a location, "
			"Free IP API uses your public IP address to estimate one. "
			"Requests use your SOCKS5 or HTTP app proxy "
			"when enabled, follow Qt in system proxy mode, and go direct otherwise."_q), st::boxLabel));
#ifdef Q_OS_MAC
		box->addRow(object_ptr<Ui::FlatLabel>(box, rpl::single(
			u"Street address lookup uses Apple’s system service and sends the "
			"submitted address to Apple outside the app proxy."_q),
			st::boxLabel));
		const auto placeholder = u"Town, postal code or street address"_q;
#else
		const auto placeholder = u"Town or postal code"_q;
#endif // Q_OS_MAC
		const auto field = box->addRow(object_ptr<Ui::InputField>(
			box, st::defaultInputField, rpl::single(placeholder)));
		const auto locationStatus = [] {
			return WeatherStore::Instance().locationStatusText();
		};
		const auto searchStatus = box->lifetime().make_state<rpl::variable<QString>>();
		box->addRow(object_ptr<Ui::FlatLabel>(box, rpl::combine(
			rpl::single(locationStatus())
				| rpl::then(WeatherChanges.events() | rpl::map(locationStatus)),
			searchStatus->value(),
			[](const QString &location, const QString &search) {
				return search.isEmpty() ? location : search;
			}), st::boxLabel));
		const auto results = box->addRow(object_ptr<Ui::VerticalLayout>(box));
		const auto weak = QPointer(box.get());
		const auto generation = box->lifetime().make_state<int>(0);
		const auto choices = box->lifetime().make_state<std::vector<Ui::RoundButton*>>();
		const auto enableKeyboard = [](not_null<Ui::RoundButton*> button) {
			button->setFocusPolicy(Qt::StrongFocus);
			base::install_event_filter(button, [=](not_null<QEvent*> event) {
				if (event->type() == QEvent::FocusIn) {
					button->setBrushOverride(QBrush(button->st().textBgOver->c));
				} else if (event->type() == QEvent::FocusOut) {
					button->setBrushOverride(std::nullopt);
				}
				return base::EventFilterResult::Continue;
			});
		};
		const auto navigate = [=](int index, not_null<QEvent*> event) {
			using Result = base::EventFilterResult;
			if (event->type() != QEvent::KeyPress || choices->empty()) {
				return Result::Continue;
			}
			const auto press = static_cast<QKeyEvent*>(event.get());
			if (press->modifiers() & ~Qt::KeypadModifier) {
				return Result::Continue;
			}
			const auto key = ModalPhysicalKey(*press);
			const auto modal = index >= 0 && ModalKeysEnabled();
			const auto forward = key == Qt::Key_Down || (modal && key == Qt::Key_J);
			const auto backward = index >= 0
				&& (key == Qt::Key_Up || (modal && key == Qt::Key_K));
			if (!forward && !backward) {
				return Result::Continue;
			}
			if (index < 0) {
				const auto layout = field->textCursor().block().layout();
				if (layout && !layout->preeditAreaText().isEmpty()) {
					return Result::Continue;
				}
			}
			const auto next = index + (forward ? 1 : -1);
			if (next < 0) {
				field->setFocusFast();
				box->scrollToWidget(field);
			} else if (next < int(choices->size())) {
				(*choices)[next]->setFocus(Qt::TabFocusReason);
			}
			return Result::Cancel;
		};
		base::install_event_filter(field->rawTextEdit(), [=](not_null<QEvent*> event) {
			return navigate(-1, event);
		});
		box->setFocusCallback([=] { field->setFocusFast(); });
		const auto clearResults = [=] {
			choices->clear();
			results->clear();
		};
		field->changes() | rpl::on_next([=] {
			++*generation;
			clearResults();
			*searchStatus = QString();
		}, field->lifetime());
		const auto accept = [=](const GeoPoint &cell) {
			if (weak && WeatherSettingsVisible()) {
				ChangeWeatherSource("place", cell);
				box->closeBox();
			}
		};
		const auto addResult = [=](QString title, GeoPoint cell) {
			const auto choice = results->add(object_ptr<Ui::RoundButton>(
				results, rpl::single(std::move(title)), st::defaultLightButton));
			const auto index = int(choices->size());
			choices->push_back(choice);
			enableKeyboard(choice);
			base::install_event_filter(choice, [=](not_null<QEvent*> event) {
				if (event->type() == QEvent::FocusIn) {
					box->scrollToWidget(choice);
				}
				return navigate(index, event);
			});
			choice->setClickedCallback([=] { accept(cell); });
		};
		const auto search = [=] {
			if (!WeatherSettingsVisible()) {
				return;
			}
			const auto query = field->getLastText().trimmed();
			if (query.isEmpty()) {
				return;
			}
			const auto serial = ++*generation;
			clearResults();
			*searchStatus = u"Looking up places…"_q;
			WeatherStore::Instance().findPlaces(query, [=] {
				return weak && serial == *generation && WeatherSettingsVisible();
			}, [=](std::vector<GeoPoint> places) {
				*searchStatus = places.empty()
					? u"No places found. Try adding a country or region."_q
					: u"Choose a place to use its rounded area."_q;
				for (auto &place : places) {
					auto title = base::take(place.displayName);
					addResult(std::move(title), std::move(place));
				}
			});
		};
		field->submits() | rpl::on_next([=](Qt::KeyboardModifiers) { search(); },
			field->lifetime());
		const auto lookup = box->addRow(object_ptr<Ui::RoundButton>(
			box, rpl::single(u"Search towns"_q), st::defaultLightButton));
		enableKeyboard(lookup);
		lookup->setClickedCallback(search);
#ifdef Q_OS_MAC
		const auto address = box->addRow(object_ptr<Ui::RoundButton>(
			box, rpl::single(u"Resolve street address with Apple"_q),
			st::defaultLightButton));
		enableKeyboard(address);
		address->setClickedCallback([=] {
			const auto query = field->getLastText().trimmed();
			if (query.isEmpty() || !WeatherSettingsVisible()) {
				return;
			}
			const auto serial = ++*generation;
			clearResults();
			*searchStatus = u"Apple receives the address you submit. Looking it up…"_q;
			Platform::ResolveWeatherAddress(query, [=](Core::GeoLocation location) {
				if (!weak || serial != *generation || !WeatherSettingsVisible()) {
					return;
				}
				const auto cell = location.exact()
					? PrivacyWeather::RoundedCell(location.point.x(), location.point.y())
					: std::nullopt;
				*searchStatus = cell
					? u"Confirm to use the rounded area."_q
					: u"Address unavailable. Try a town or postal code."_q;
				if (cell) {
					addResult(u"Use this area"_q, *cell);
				}
			});
		});
#endif // Q_OS_MAC
		const auto unitsText = [] {
			const auto units = WeatherPref(kWeatherUnitsPref);
			return (units == "c")
				? u"Units · Celsius"_q
				: (units == "f")
				? u"Units · Fahrenheit"_q
				: u"Units · System"_q;
		};
		const auto units = box->addRow(object_ptr<Ui::RoundButton>(box,
			rpl::single(unitsText()) | rpl::then(WeatherChanges.events() | rpl::map(unitsText)),
			st::defaultLightButton));
		enableKeyboard(units);
		units->setClickedCallback([] {
			const auto units = WeatherPref(kWeatherUnitsPref);
			Core::App().settings().writePref<QByteArray>(kWeatherUnitsPref,
				QByteArray(units == "c" ? "f" : units == "f" ? "system" : "c"));
			Core::App().saveSettingsDelayed();
			WeatherChanges.fire({});
		});
		const auto current = box->addButton(rpl::single(u"Use approximate location"_q), [=] {
			if (!WeatherSettingsVisible()) {
				return;
			}
			ChangeWeatherSource("current");
			box->closeBox();
		});
		const auto off = box->addButton(rpl::single(u"Turn off"_q), [=] {
			ChangeWeatherSource("off");
			box->closeBox();
		});
		const auto close = box->addButton(rpl::single(u"Close"_q), [=] { box->closeBox(); });
		enableKeyboard(current.data());
		enableKeyboard(off.data());
		enableKeyboard(close.data());
	}));
}

void BuildPrivacyScreenSetting(::Settings::Builder::SectionBuilder &builder) {
	const auto labelText = [] { return WeatherChoiceText(); };
	const auto button = builder.addButton({
		.id = u"advanced/purple_privacy_weather"_q,
		.title = rpl::single(u"Privacy screen weather"_q),
		.st = &st::settingsButtonNoIcon,
		.label = rpl::single(labelText())
			| rpl::then(WeatherChanges.events() | rpl::map(labelText)),
		.keywords = { u"privacy"_q, u"clock"_q, u"weather"_q, u"lock"_q },
	});
	if (button) {
		const auto controller = builder.controller();
		button->setClickedCallback([=] { ShowPrivacyWeatherSettings(controller); });
	}
}

} // namespace Purple
