#pragma once

#include <QtCore/QByteArray>
#include <QtCore/QString>

#include <algorithm>
#include <array>
#include <optional>

namespace Purple::PrivacyWeather {

enum class LocationAccess {
	Authorized,
	NotDetermined,
	Denied,
	Restricted,
	Disabled,
	Unavailable,
};

[[nodiscard]] inline LocationAccess MacLocationAccess(int status) {
	// The macOS SDK marks the WhenInUse enumerator unavailable.
	switch (status) {
	case 0: return LocationAccess::NotDetermined;
	case 1: return LocationAccess::Restricted;
	case 2: return LocationAccess::Denied;
	case 3:
	case 4: return LocationAccess::Authorized;
	default: return LocationAccess::Unavailable;
	}
}

[[nodiscard]] inline bool WaitForMacWeatherAuthorization(
		LocationAccess access,
		bool allowPrompt,
		bool requestedLocation) {
	return access == LocationAccess::NotDetermined
		&& (!allowPrompt || requestedLocation);
}

[[nodiscard]] inline int LocationRetryDelay(int failures) {
	constexpr auto kBackoffMs = std::array{ 60'000, 300'000, 900'000 };
	return kBackoffMs[std::min(failures, int(kBackoffMs.size()) - 1)];
}

inline constexpr auto kTownHere = "@here";
inline constexpr auto kTownOff = "@off";

// The town the config files ask for. This device's own value wins.
struct TownChoice {
	QString town;
	bool local = false;

	friend bool operator==(const TownChoice &, const TownChoice &) = default;
};

[[nodiscard]] inline TownChoice ChooseTown(
		const QString &local,
		const QString &synced) {
	return local.isEmpty() ? TownChoice{ synced } : TownChoice{ local, true };
}

// Empty when the config files leave the choice to Settings.
[[nodiscard]] inline QByteArray TownSource(const QString &town) {
	return town.isEmpty()
		? QByteArray()
		: !town.compare(QLatin1String(kTownHere), Qt::CaseInsensitive)
		? QByteArray("current")
		: !town.compare(QLatin1String(kTownOff), Qt::CaseInsensitive)
		? QByteArray("off")
		: QByteArray("place");
}

[[nodiscard]] inline QByteArray EffectiveSource(
		const QByteArray &saved,
		const std::optional<QByteArray> &legacy) {
	if (!saved.isEmpty()) {
		return saved;
	}
	if (!legacy) {
		return "current";
	}
	return legacy->isEmpty() ? "off" : "place";
}

[[nodiscard]] inline bool CanFallbackToIp(
		LocationAccess issue,
		bool attempted) {
	return attempted && issue == LocationAccess::Unavailable;
}

[[nodiscard]] inline bool CanRequestLocation(
		LocationAccess access,
		bool prompted) {
	return access == LocationAccess::Authorized
		|| (access == LocationAccess::NotDetermined && !prompted);
}

} // namespace Purple::PrivacyWeather
