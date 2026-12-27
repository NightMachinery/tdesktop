#include "purple/purple_call_lock.h"
#include "purple/purple_privacy_clocks.h"
#include "purple/purple_privacy_state.h"
#include "purple/purple_privacy_weather.h"
#include "purple/purple_privacy_weather_location.h"
#include "purple/purple_privacy_weather_proxy.h"

#include <iostream>
#include <string>

namespace {

using namespace Purple::PrivacyWeather;
using namespace Purple::PrivacyState;

int gChecks = 0;
int gFailures = 0;

void Check(bool ok, const std::string &name) {
	++gChecks;
	if (!ok) {
		++gFailures;
		std::cerr << "FAIL: " << name << "\n";
	}
}

void CheckCallAutoLock() {
	enum class PrivateState { Waiting, Ringing, Established, Ended, Failed };
	enum class GroupState { Waiting, Joining, Connecting, Joined, Ended };
	using Purple::GroupCallCountsForAutoLock;
	using Purple::PrivateCallCountsForAutoLock;
	Check(!PrivateCallCountsForAutoLock(PrivateState::Waiting), "waiting call");
	Check(!PrivateCallCountsForAutoLock(PrivateState::Ringing), "ringing call");
	Check(PrivateCallCountsForAutoLock(PrivateState::Established), "connected call");
	Check(!PrivateCallCountsForAutoLock(PrivateState::Ended), "ended call");
	Check(!PrivateCallCountsForAutoLock(PrivateState::Failed), "failed call");
	Check(!GroupCallCountsForAutoLock(GroupState::Waiting), "waiting group");
	Check(!GroupCallCountsForAutoLock(GroupState::Joining), "joining group");
	Check(GroupCallCountsForAutoLock(GroupState::Connecting), "accepted group");
	Check(GroupCallCountsForAutoLock(GroupState::Joined), "joined group");
	Check(!GroupCallCountsForAutoLock(GroupState::Ended), "left group");

	auto activity = Purple::CallAutoLockActivity();
	Check(!activity.update(false, false, 20) && activity.lastActivity(10) == 10,
		"idle time uses real input while a call is ringing");
	Check(activity.update(true, false, 30) && activity.active(),
		"connected private call suspends auto-lock");
	Check(!activity.update(true, true, 100) && activity.active(),
		"joining another call keeps auto-lock suspended");
	Check(!activity.update(false, true, 200) && activity.active(),
		"ending one call leaves auto-lock suspended for the other");
	Check(activity.update(false, false, 300) && !activity.active(),
		"ending the last active call resumes auto-lock");
	Check(activity.lastActivity(10) == 300, "idle countdown starts at hang-up");
	Check(!activity.update(false, false, 310) && activity.lastActivity(10) == 300,
		"inactive calls do not extend the countdown");
	Check(activity.lastActivity(320) == 320, "new input takes precedence");
}

} // namespace

int main() {
	CheckCallAutoLock();
	// 1. Empty / whitespace location produces zero network requests.
	Check(!BuildGeocodeUrl(QString()).has_value(), "empty location -> no geocode URL");
	Check(!BuildGeocodeUrl(QStringLiteral("   \t\n  ")).has_value(), "whitespace location -> no geocode URL");


	// 2. Fixed generic User-Agent and Accept-Language contain no app-identifying details.
	const auto ua = QString::fromLatin1(kGenericUserAgent);
	Check(ua == QStringLiteral("ClockWidget/1.0"), "fixed generic User-Agent");
	Check(!ua.contains(QStringLiteral("Telegram"), Qt::CaseInsensitive), "User-Agent omits Telegram");
	Check(!ua.contains(QStringLiteral("Purple"), Qt::CaseInsensitive), "User-Agent omits Purple");
	Check(QString::fromLatin1(kFixedAcceptLanguage) == QStringLiteral("en-US,en;q=0.9"),
		"fixed constant Accept-Language");

	// 3. Valid location builds HTTPS Open-Meteo URLs.
	const auto geoUrl = BuildGeocodeUrl(QStringLiteral("  London  "));
	Check(geoUrl.has_value() && geoUrl->scheme() == QStringLiteral("https"), "HTTPS geocode URL");
	Check(geoUrl->toString().contains(QStringLiteral("name=London")), "trimmed location query");

	const auto forecastUrl = BuildForecastUrl(51.5072, -0.1276);
	Check(forecastUrl.scheme() == QStringLiteral("https"), "HTTPS forecast URL");
	Check(forecastUrl.toString().contains(QStringLiteral("latitude=51.5")), "latitude rounded to a tenth of a degree");

	// 4. Geocode & forecast JSON parsing.
	const auto geo = ParseGeocodeResponse(
		R"({"results":[{"name":"London","latitude":51.5072,"longitude":-0.1276}]})",
		QStringLiteral("london"));
	Check(geo.has_value() && geo->displayName == QStringLiteral("London"), "parses valid geocode");

	const auto badGeo = ParseGeocodeResponse(R"({"results":[]})", QStringLiteral("nowhere"));
	Check(!badGeo.has_value(), "rejects empty geocode results");

	const auto snap = ParseForecastResponse(
		R"({"current":{"temperature_2m":14.6,"weather_code":2}})",
		QStringLiteral("London"));
	Check(snap.has_value() && snap->valid && snap->temperatureC == 15
		&& snap->condition == QStringLiteral("Partly cloudy"),
		"parses forecast and WMO code");

	const auto badSnap = ParseForecastResponse(R"(not-json)", QStringLiteral("London"));
	Check(!badSnap.has_value(), "rejects malformed forecast JSON");

	const auto ip = ParseIpLocation(
		R"({"latitude":51.5072,"longitude":-0.1276,"cityName":"London"})");
	Check(ip && ip->latitude == 51.5 && ip->longitude == -0.1
		&& ip->displayName.isEmpty(), "IP lookup keeps only the rounded cell");
	Check(ParseIpLocation(R"({"latitude":0,"longitude":0})").has_value(),
		"zero coordinates are valid numbers");
	for (const auto invalid : {
			R"({"latitude":51.5})",
			R"({"longitude":-0.1})",
			R"({"latitude":"51.5","longitude":-0.1})",
			R"({"latitude":51.5,"longitude":null})",
			R"({"latitude":90.01,"longitude":0})",
			R"({"latitude":0,"longitude":-180.01})",
			R"({"latitude":0,"longitude":)",
			R"([{"latitude":0,"longitude":0}])" }) {
		Check(!ParseIpLocation(invalid), "rejects invalid IP lookup data");
	}

	{
		Check(ChooseTown(QStringLiteral("Oslo"), QStringLiteral("Bergen")) == TownChoice{ QStringLiteral("Oslo"), true },
			"a device's own town wins");
		Check(ChooseTown({}, QStringLiteral("Bergen")) == TownChoice{ QStringLiteral("Bergen"), false },
			"the shared town is used otherwise");
		Check(TownSource({}).isEmpty(), "no town leaves the choice to Settings");
		Check(TownSource(QStringLiteral("@here")) == "current" && TownSource(QStringLiteral("@off")) == "off"
			&& TownSource(QStringLiteral("Oslo")) == "place", "special town values");
		Check(EffectiveSource({}, std::nullopt) == "current",
			"untouched settings use approximate location");
		Check(EffectiveSource({}, QByteArray("Oslo")) == "place",
			"legacy town stays selected");
		Check(EffectiveSource({}, QByteArray()) == "off",
			"a saved blank legacy town keeps weather off");
		Check(EffectiveSource("off", QByteArray("Oslo")) == "off",
			"explicit off wins even with a legacy town");
		Check(EffectiveSource("off", std::nullopt) == "off",
			"explicit off survives without a saved location");
		Check(EffectiveSource("place", std::nullopt) == "place",
			"explicit town stays selected");
		Check(EffectiveSource("current", QByteArray()) == "current",
			"explicit approximate location wins over a saved blank town");
		Check(CanRequestLocation(LocationAccess::NotDetermined, false),
			"undetermined permission may prompt on the first due cover");
		Check(!CanRequestLocation(LocationAccess::NotDetermined, true),
			"undetermined permission cannot prompt again in this session");
		Check(CanRequestLocation(LocationAccess::Authorized, true),
			"once authorized, location refresh remains available");
		Check(MacLocationAccess(0) == LocationAccess::NotDetermined,
			"Core Location has not yet asked for permission");
		Check(MacLocationAccess(1) == LocationAccess::Restricted
			&& MacLocationAccess(2) == LocationAccess::Denied,
			"Core Location restriction and denial remain distinct");
		Check(MacLocationAccess(3) == LocationAccess::Authorized
			&& MacLocationAccess(4) == LocationAccess::Authorized,
			"Core Location Always and WhenInUse both allow a fix");
		Check(MacLocationAccess(5) == LocationAccess::Unavailable,
			"an unrecognized Core Location status conveys no authorization");
		const auto waitsDuringRequest = [](int status) {
			return WaitForMacWeatherAuthorization(
				MacLocationAccess(status), false, true);
		};
		Check(waitsDuringRequest(0) && !waitsDuringRequest(3),
			"an active weather request waits through status 0 and proceeds on 3");
		Check(!waitsDuringRequest(1) && !waitsDuringRequest(2),
			"restriction and denial are handled without waiting");
		Check(WaitForMacWeatherAuthorization(MacLocationAccess(0), false, false),
			"an already authorized refresh waits if its new manager starts at 0");
		Check(WaitForMacWeatherAuthorization(MacLocationAccess(0), true, true)
			&& !WaitForMacWeatherAuthorization(MacLocationAccess(0), true, false),
			"only initial explicit permission can allow a prompt");
		Check(LocationRetryDelay(0) == 60'000 && LocationRetryDelay(1) == 300'000
			&& LocationRetryDelay(2) == 900'000 && LocationRetryDelay(6) == 900'000,
			"location failures back off for one, five, then fifteen minutes");
		for (const auto access : { LocationAccess::Denied, LocationAccess::Restricted,
				LocationAccess::Disabled, LocationAccess::Unavailable }) {
			Check(!CanRequestLocation(access, false),
				"blocked access cannot start location or request permission");
		}
	}

	{
		using Access = LocationAccess;
		for (const auto access : { Access::Authorized, Access::NotDetermined,
				Access::Denied, Access::Restricted, Access::Disabled, Access::Unavailable }) {
			Check(!CanFallbackToIp(access, false),
				"no IP lookup for a final status without a completed system attempt");
			Check(CanFallbackToIp(access, true) == (access == Access::Unavailable),
				"only an eligible location failure allows IP fallback");
			Check(CanStartIpFallbackEarly(access, false) == (access == Access::Authorized),
				"only authorized access allows an early IP lookup");
			Check(!CanStartIpFallbackEarly(access, true),
				"a cached system fix suppresses the early IP lookup");
		}
		const auto start = qint64(1'000'000'000);
		auto location = CurrentLocation();
		Check(!location.canLookupIp(start) && !location.cell()
			&& !location.ipFallbackPending(false),
			"IP lookup waits until system resolution permits it");
		location.allowIp = CanFallbackToIp(Access::Unavailable, true);
		Check(location.canLookupIp(start) && location.ipFallbackPending(false)
			&& location.ipFallbackPending(true),
			"first eligible lookup is pending before and during the request");
		location.ipLookupFinished(ip, start);
		Check(location.usingIp() && location.cell() && location.cell()->latitude == 51.5
			&& !location.ipFallbackPending(false),
			"rounded IP cell supplies weather without a system fix");
		const auto refresh = start + kCurrentLocationInterval;
		Check(!location.canLookupIp(refresh - 1) && location.canLookupIp(refresh),
			"successful IP lookup is cached for six hours");
		location.system = RoundedCell(52.5, 13.4);
		Check(!location.canLookupIp(refresh) && !location.usingIp()
			&& location.cell() && location.cell()->latitude == 52.5,
			"a later system fix wins over the cached IP cell");
		location.system.reset();
		location.allowIp = CanFallbackToIp(Access::Denied, true);
		Check(!location.cell() && !location.canLookupIp(refresh),
			"denied access hides the IP cell and prevents another lookup");
		location.allowIp = CanFallbackToIp(Access::Unavailable, true);
		auto attempt = refresh;
		for (const auto delay : { 60'000, 300'000, 900'000, 900'000 }) {
			location.ipLookupFinished(std::nullopt, attempt);
			Check(!location.cell() && !location.canLookupIp(attempt + delay - 1)
				&& location.canLookupIp(attempt + delay)
				&& !location.ipFallbackPending(false)
				&& location.ipFallbackPending(true),
				"failed IP lookups clear the cell and back off");
			attempt += delay;
		}
		location.ipLookupFinished(ip, attempt);
		attempt += kCurrentLocationInterval;
		location.ipLookupFinished(std::nullopt, attempt);
		Check(location.canLookupIp(attempt + 60'000),
			"successful IP lookup resets the failure backoff");
		Check(LocationStatusText(Access::Unavailable, true, false) == QStringLiteral(
			"System location is unavailable; using an approximate location from your IP address."),
			"settings disclose the IP fallback");
		Check(LocationStatusText(Access::Unavailable, false, true) == QStringLiteral(
			"Finding your approximate location…"),
			"settings show progress while the IP lookup is pending");
		Check(LocationStatusText(Access::Unavailable, false, false).startsWith(
			QStringLiteral("System location is unavailable.")),
			"settings keep the location failure message after an IP lookup fails");
		for (const auto access : { Access::Denied, Access::Restricted,
				Access::Disabled, Access::NotDetermined }) {
			Check(LocationStatusText(access, false, true)
				== LocationStatusText(access, false, false),
				"pending IP fallback leaves permission messages unchanged in settings");
		}
		const auto time = QStringLiteral("14:05");
		Check(ForecastStatusText(time, false, true, true) == QStringLiteral(
			"Updated 14:05 · approximate location · Open-Meteo"),
			"IP forecast status credits Open-Meteo and signals approximate location");
		Check(ForecastStatusText(time, true, false, true) == QStringLiteral(
			"Offline · last updated 14:05 · approximate location · Open-Meteo"),
			"cached IP forecast retains its disclosure when offline");
		Check(ForecastStatusText(time, false, true, false) == QStringLiteral(
			"Updated 14:05 · Open-Meteo"), "system forecast keeps its existing status");
	}

	{
		using Reason = UnavailableReason;
		using Access = LocationAccess;
		const auto missing = [](
				auto access,
				auto failure,
				qint64 elapsed = 0,
				bool ipFallbackPending = false) {
			return MissingWeatherReason(
				true, false, access, ipFallbackPending, failure, elapsed);
		};
		Check(MissingWeatherReason(false, false, Access::Denied, false, {}, kLoadingDelayMs)
			== Reason::Hidden, "weather off suppresses even a known location issue");
		Check(MissingWeatherReason(true, true, {}, false, Reason::ProxyFailed, kLoadingDelayMs)
			== Reason::Hidden, "a cached forecast keeps its update caption during a failure");
		Check(missing(std::nullopt, std::nullopt, kLoadingDelayMs - 1) == Reason::Hidden,
			"loading starts with an empty caption");
		Check(missing(Access::Authorized, std::nullopt, kLoadingDelayMs) == Reason::Loading,
			"loading caption appears after the grace period");
		for (const auto pending : { false, true }) {
			Check(missing(Access::Denied, std::nullopt, 0, pending) == Reason::LocationDenied,
				"location denied gets its own caption immediately");
			Check(missing(Access::Restricted, std::nullopt, 0, pending) == Reason::LocationRestricted,
				"restricted location gets its own caption");
			Check(missing(Access::Disabled, std::nullopt, 0, pending) == Reason::LocationDisabled,
				"disabled Location Services gets its own caption");
			Check(missing(Access::NotDetermined, std::nullopt, 0, pending)
				== Reason::LocationPermissionNeeded, "unresolved permission gets its own caption");
		}
		Check(missing(Access::Unavailable, Reason::ForecastFailed, 0, true) == Reason::Loading,
			"pending IP fallback shows loading immediately");
		Check(missing(Access::Unavailable, Reason::ForecastFailed) == Reason::LocationUnavailable,
			"unavailable location takes precedence when the IP lookup failed or is disabled");
		for (const auto reason : { Reason::TownLookupFailed, Reason::ConnectionFailed,
				Reason::ProxyFailed, Reason::ForecastFailed }) {
			Check(missing(std::nullopt, reason) == reason, "request failure gets its caption immediately");
		}
		Check(RequestFailureReason(QNetworkReply::ProxyAuthenticationRequiredError,
			Reason::ForecastFailed) == Reason::ProxyFailed, "proxy errors use the proxy caption");
		Check(RequestFailureReason(QNetworkReply::HostNotFoundError,
			Reason::TownLookupFailed) == Reason::ConnectionFailed, "network errors use the connection caption");
		Check(RequestFailureReason(QNetworkReply::NoError, Reason::TownLookupFailed)
			== Reason::TownLookupFailed, "an empty geocode result keeps the town caption");
		Check(RequestFailureReason(QNetworkReply::ServiceUnavailableError, Reason::ForecastFailed)
			== Reason::ForecastFailed, "provider errors use the forecast caption");
	}

	{
		const auto socks = QNetworkProxy(QNetworkProxy::Socks5Proxy,
			QStringLiteral("socks.invalid"), 1080, QStringLiteral("fixture"),
			QStringLiteral("socks password"));
		const auto http = QNetworkProxy(QNetworkProxy::HttpProxy,
			QStringLiteral("http.invalid"), 8080, QStringLiteral("fixture"),
			QStringLiteral("http password"));
		Check(NetworkProxy(false, true, socks) == socks,
			"SOCKS5 uses the selected endpoint and credentials");
		Check(NetworkProxy(false, true, http) == http,
			"HTTP uses the selected endpoint and credentials");
		Check(NetworkProxy(true, false, socks).type() == QNetworkProxy::DefaultProxy,
			"system mode delegates to Qt even with a saved SOCKS5 selection");
		Check(NetworkProxy(false, false, socks).type() == QNetworkProxy::NoProxy,
			"disabled app proxy goes direct");
		Check(NetworkProxy(false, true, QNetworkProxy::NoProxy).type()
			== QNetworkProxy::NoProxy, "MTProto and web proxies go direct");
		Check(NetworkProxy(false, true, QNetworkProxy::DefaultProxy).type()
			== QNetworkProxy::NoProxy, "empty selection stays direct");
	}

	{
		const auto now = qint64(1'000'000'000);
		Check(!CanFetchForecast(true, false, false, 0, now),
			"off never fetches even with the cover shown");
		Check(!CanFetchForecast(false, true, false, 0, now),
			"hidden cover never fetches");
		Check(!CanFetchForecast(true, true, true, 0, now),
			"one in-flight request across covers");
		Check(!CanFetchForecast(true, true, false, now + 1, now),
			"waits for backoff or refresh deadline");
		Check(CanFetchForecast(true, true, false, now, now),
			"deadline is inclusive");
	}

	{
		const auto weekend = QDateTime::fromString(
			QStringLiteral("2025-03-30T00:30:00Z"), Qt::ISODate);
		const auto utc = QTimeZone(QByteArray("UTC"));
		const auto east = QTimeZone(QByteArray("Asia/Tehran"));
		const auto configured = std::vector<Purple::WorldClock>{
			{ QStringLiteral("Asia/Tehran"), QStringLiteral("Tehran") },
			{ QStringLiteral("Asia/Kathmandu"), QStringLiteral("Kathmandu") },
			{ QStringLiteral("Pacific/Honolulu"), {} },
			{ QStringLiteral("Europe/London"), {} },
		};
		const auto clocks = Purple::PrivacyClocks::At(weekend, utc, configured);
		Check(clocks.size() == 3 && clocks[1].time.offsetFromUtc() == 20700,
			"duplicate UTC offset omitted, quarter-hour zone retained");
		Check(clocks[2].dayDifference == -1, "date is derived in each zone");
		Check(Purple::PrivacyClocks::At(weekend, east, configured).size() == 3,
			"Tehran disappears when it is the system zone");
		Check(Purple::PrivacyClocks::At(weekend.addSecs(7200), utc, configured).size() == 4,
			"DST can reveal a previously deduplicated zone");
	}
	{
		const auto cell = RoundedCell(35.6892, 51.3890);
		Check(cell && cell->latitude == 35.7 && cell->longitude == 51.4,
			"approximate location drops sub-cell precision");
		Check(!RoundedCell(91., 51.), "out-of-range coordinates refused");
		const auto snapshot = ParseForecastResponse(R"({
			"timezone":"Asia/Tehran", "current":{"temperature_2m":18, "is_day":1},
			"hourly":{"time":[1743206400], "temperature_2m":[20], "weather_code":[1],
				"precipitation_probability":[25]},
			"daily":{"time":[1743193800], "temperature_2m_min":[12], "temperature_2m_max":[22],
				"weather_code":[2]}
		})", {});
		Check(snapshot && snapshot->isDay.value_or(false)
			&& snapshot->hours.size() == 1 && snapshot->days.size() == 1
			&& snapshot->hours.front().precipitation == 25,
			"current, hourly and daily values retain their forecast zone");
		const auto partial = ParseForecastResponse(R"({
			"timezone":"UTC", "current":{"temperature_2m":18},
			"hourly":{"time":[1743206400], "temperature_2m":[20,21]}
		})", {});
		Check(partial && partial->hours.empty(), "malformed hourly arrays leave current weather usable");
		const auto sparse = ParseForecastResponse(R"({
			"timezone":"UTC", "current":{"temperature_2m":18},
			"hourly":{"time":[1743206400,1743210000], "temperature_2m":[null,20],
				"weather_code":[61,1], "precipitation_probability":[null,0]},
			"daily":{"time":[1743206400,1743292800], "temperature_2m_min":[null,25],
				"temperature_2m_max":[22,17], "weather_code":[2,3]}
		})", {});
		Check(sparse && sparse->hours.size() == 2 && !sparse->hours[0].temperatureC
			&& !sparse->hours[0].precipitation && sparse->hours[0].code == 61
			&& sparse->hours[1].precipitation == 0,
			"missing temperatures and chances stay unknown, measured zero stays zero");
		Check(sparse && sparse->days.size() == 1 && !sparse->days[0].lowC
			&& sparse->days[0].highC == 22,
			"partial daily ranges stay visible and inverted ranges are omitted");
	}

	// 7. Top-level surface classification.
	Check(ClassifyTopLevelSurface(false, false, Qt::Widget) == TopLevelAction::Ignore,
		"non-window child widgets are ignored");
	Check(ClassifyTopLevelSurface(true, true, Qt::Window) == TopLevelAction::Ignore,
		"MainWindow instances are covered by overlay, not hidden as auxiliary");
	Check(ClassifyTopLevelSurface(true, false, Qt::Popup) == TopLevelAction::HideEphemeral,
		"popups are hidden without recording for restore");
	Check(ClassifyTopLevelSurface(true, false, Qt::ToolTip) == TopLevelAction::HideEphemeral,
		"tooltips are hidden without recording for restore");
	Check(ClassifyTopLevelSurface(true, false, Qt::Window) == TopLevelAction::HideAndRecordRestore,
		"auxiliary windows (call panels, Instant View, web apps) are hidden and recorded");
	Check(ClassifyTopLevelSurface(true, false, Qt::Dialog) == TopLevelAction::HideAndRecordRestore,
		"auxiliary dialogs are hidden and recorded");

	Check(CanRestoreFocus(false, true, true, true), "uncover restores the saved focus");
	Check(!CanRestoreFocus(true, true, true, true), "lock prevents focus restore");
	Check(!CanRestoreFocus(false, false, true, true), "changed session prevents focus restore");
	Check(!CanRestoreFocus(false, true, false, true), "foreign window prevents focus restore");
	Check(!CanRestoreFocus(false, true, true, false), "destroyed or hidden field cannot regain focus");

	// 8. SurfaceTracker: normal activate -> dismiss restores immediately.
	{
		SurfaceTracker st;
		Check(!st.needsAppFilter(), "idle tracker needs no app filter");
		st.onActivate(false);
		Check(st.needsAppFilter() && st.shouldSuppressNewSurfaces(),
			"active privacy installs filter and suppresses new top-levels");
		Check(st.onDismiss(false, true), "unlocked dismiss restores hidden surfaces immediately");
		Check(!st.needsAppFilter(), "unlocked dismiss uninstalls app filter");
	}

	// 9. SurfaceTracker: Lock with passcode (lockByPasscode -> DismissPrivacyScreen) keeps
	// hidden IV/web app/call windows hidden until passcode unlocks.
	{
		SurfaceTracker st;
		st.onActivate(false);
		Check(!st.onPasscodeLockChanged(true, true), "locking while active does not restore");
		Check(!st.onDismiss(true, true), "dismissing while locked defers restore until unlock");
		Check(st.shouldKeepRecordedHidden() && st.needsAppFilter(),
			"recorded hidden surfaces remain suppressed and filter stays installed while locked");
		Check(!st.shouldSuppressNewSurfaces(),
			"after privacy dismisses onto lock, new-surface suppression flag is false");
		Check(st.onPasscodeLockChanged(false, true),
			"unlocking passcode restores deferred hidden surfaces");
		Check(!st.needsAppFilter(), "after unlock restore, app filter is uninstalled");
	}

	// 10. SurfaceTracker: Lock with passcode when NO auxiliary windows were hidden uninstalls filter cleanly.
	{
		SurfaceTracker st;
		st.onActivate(false);
		Check(!st.onPasscodeLockChanged(true, false), "locking with no hidden windows");
		Check(!st.onDismiss(true, false), "dismissing while locked with no hidden windows");
		Check(!st.needsAppFilter(), "no hidden surfaces -> no filter needed while locked");
		Check(!st.onPasscodeLockChanged(false, false), "unlocking has nothing to restore");
	}

	// 11. SurfaceTracker: auto-lock while privacy active, then unlock while privacy still active,
	// then dismiss privacy -> surfaces stay hidden until BOTH unlocked and privacy dismissed.
	{
		SurfaceTracker st;
		st.onActivate(false);
		Check(!st.onPasscodeLockChanged(true, true), "auto-lock while privacy active keeps surfaces hidden");
		Check(st.shouldSuppressNewSurfaces() && st.shouldKeepRecordedHidden(),
			"incoming call/IV still caught while privacy active during auto-lock");
		Check(!st.onPasscodeLockChanged(false, true),
			"unlocking while privacy still active does NOT restore yet");
		Check(st.needsAppFilter(), "filter remains installed while privacy still active");
		Check(st.onDismiss(false, true), "dismissing privacy after unlock restores surfaces");
		Check(!st.needsAppFilter(), "filter removed after full dismiss");
	}

	for (const auto alreadyCovered : { false, true }) {
		SurfaceTracker st;
		if (alreadyCovered) {
			st.onActivate(false);
			Check(st.mayDismissCover() && st.mayPromptForLocation(),
				"unlocked cover accepts dismissal and explicit location setup");
		}
		Check(st.beginPasscodeDashboard() == !alreadyCovered,
			"manual lock and auto-lock preserve the original cover, if any");
		Check(!st.mayDismissCover() && !st.mayPromptForLocation(),
			"the locked dashboard blocks dismissal and new permission prompts");
		Check(st.needsAppFilter() && st.shouldSuppressNewSurfaces(),
			"keep all auxiliary windows covered throughout the passcode lock");
		Check(!st.finishPasscodeDashboard(true) && !st.mayDismissCover(),
			"a locked app cannot dismiss the dashboard");
		Check(!st.onPasscodeLockChanged(false, true) && !st.mayDismissCover(),
			"the cover stays up while the main windows rebuild after unlock");
		Check(st.finishPasscodeDashboard(false) && st.mayDismissCover(),
			"completed unlock releases the cover for ordinary guarded dismissal");
		Check(st.onDismiss(false, true) && !st.needsAppFilter(),
			"uncover restores auxiliary windows after unlock");
		Check(!st.finishPasscodeDashboard(false),
			"dashboard unlock completes only once");
	}

	std::cout << gChecks << " checks, " << gFailures << " failures\n";
	return gFailures ? 1 : 0;
}
