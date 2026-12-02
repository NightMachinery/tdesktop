/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "platform/mac/current_geo_location_mac.h"

#include "base/platform/mac/base_utilities_mac.h"
#include "core/current_geo_location.h"
#include "logs.h"
#include "purple/purple_privacy_weather_location.h"

#include <CoreLocation/CoreLocation.h>

#include <utility>

namespace {

using Purple::PrivacyWeather::LocationAccess;
using Purple::PrivacyWeather::MacLocationAccess;
using Purple::PrivacyWeather::WaitForMacWeatherAuthorization;

constexpr auto kWeatherLocationTimeoutSeconds = 30;
static_assert(kCLAuthorizationStatusNotDetermined == 0);
static_assert(kCLAuthorizationStatusRestricted == 1);
static_assert(kCLAuthorizationStatusDenied == 2);
static_assert(kCLAuthorizationStatusAuthorizedAlways == 3);

} // namespace

@interface LocationDelegate : NSObject<CLLocationManagerDelegate>

- (id) initWithCallback:(Fn<void(Core::GeoLocation)>)callback
	allowPrompt:(BOOL)allowPrompt once:(BOOL)once noFix:(Fn<void()>)noFix;
- (void) locationManager:(CLLocationManager *)manager didUpdateLocations:(NSArray<CLLocation *> *)locations;
- (void) locationManager:(CLLocationManager *)manager didFailWithError:(NSError *)error;
- (void) locationManager:(CLLocationManager *) manager didChangeAuthorizationStatus:(CLAuthorizationStatus) status;
- (void) locationManagerDidChangeAuthorization:(CLLocationManager *)manager API_AVAILABLE(macos(11.0));
- (void) dealloc;

@end

@implementation LocationDelegate {
CLLocationManager *_manager;
NSTimer *_timeout;
Fn<void(Core::GeoLocation)> _callback;
Fn<void()> _noFix;
BOOL _allowPrompt;
BOOL _once;
BOOL _requestedAuthorization;
BOOL _requestedLocation;
BOOL _updatingLocation;
}

- (void) armTimeout {
	[_timeout invalidate];
	_timeout = [NSTimer timerWithTimeInterval:kWeatherLocationTimeoutSeconds
		target:self selector:@selector(timedOut:) userInfo:nil repeats:NO];
	[[NSRunLoop mainRunLoop] addTimer:_timeout forMode:NSRunLoopCommonModes];
}

- (void) finish:(Core::GeoLocation)result {
	auto onstack = std::exchange(_callback, {});
	if (!onstack) {
		return;
	}
	[_timeout invalidate];
	_timeout = nil;
	_manager.delegate = nil;
	[_manager stopUpdatingLocation];

	[self release];

	onstack(result);
}

- (void) fail {
	[self finish:Core::GeoLocation()];
}

- (void) timedOut:(NSTimer *)timer {
	LOG(("Purple Weather: location request timed out"));
	[self fail];
}

- (void) processWithStatus:(CLAuthorizationStatus)status {
	if (_once) {
		LOG(("Purple Weather: location delegate authorization status %1").arg(int(status)));
	}
	const auto access = MacLocationAccess(int(status));
	if (_once && WaitForMacWeatherAuthorization(
			access, _allowPrompt, _requestedLocation)) {
		return;
	}
	switch (access) {
	case LocationAccess::NotDetermined:
		if (!_allowPrompt) {
			[self fail];
			return;
		}
		if (_requestedAuthorization) {
			return;
		}
		_requestedAuthorization = YES;
		if (@available(macOS 10.15, *)) {
			[_manager requestWhenInUseAuthorization];
		} else {
			[_manager startUpdatingLocation];
		}
		break;
	case LocationAccess::Authorized:
		if (_once) {
			if (!_requestedLocation) {
				_requestedLocation = YES;
				// Time spent on the permission prompt does not count.
				[self armTimeout];
				[_manager requestLocation];
			}
		} else {
			[_manager startUpdatingLocation];
		}
		return;
	default:
		[self fail];
		return;
	}
}

- (id) initWithCallback:(Fn<void(Core::GeoLocation)>)callback
		allowPrompt:(BOOL)allowPrompt once:(BOOL)once noFix:(Fn<void()>)noFix {
	if (self = [super init]) {
		_allowPrompt = allowPrompt;
		_once = once;
		_callback = std::move(callback);
		_noFix = std::move(noFix);
		_manager = [[CLLocationManager alloc] init];
		_manager.desiredAccuracy = kCLLocationAccuracyThreeKilometers;
		if (_once) {
			[self armTimeout];
		}
		_manager.delegate = self;
		if ([CLLocationManager locationServicesEnabled]) {
			if (@available(macOS 11, *)) {
				[self processWithStatus:[_manager authorizationStatus]];
			} else {
				[self processWithStatus:[CLLocationManager authorizationStatus]];
			}
		} else {
			[self fail];
		}
	}
	return self;
}

- (void) locationManager:(CLLocationManager *)manager didUpdateLocations:(NSArray<CLLocation*>*)locations {
	auto result = Core::GeoLocation();
	if ([locations count] > 0) {
		const auto coordinate = [locations lastObject].coordinate;
		result.accuracy = Core::GeoLocationAccuracy::Exact;
		result.point = QPointF(coordinate.latitude, coordinate.longitude);
	}

	[self finish:result];
}

- (void) locationManager:(CLLocationManager *)manager didFailWithError:(NSError *)error {
	if (_once) {
		LOG(("Purple Weather: Core Location error %1").arg(qlonglong(error.code)));
	}
	if (error.code != kCLErrorLocationUnknown) {
		[self fail];
	} else if (_once && !_updatingLocation) {
		// No fix yet, typically right after permission is granted.
		// requestLocation gives up here, so keep updating until the
		// first fix or the timeout.
		_updatingLocation = YES;
		const auto noFix = std::move(_noFix);
		[_manager startUpdatingLocation];
		if (noFix) {
			noFix();
		}
	}
}

- (void) locationManager:(CLLocationManager *) manager didChangeAuthorizationStatus:(CLAuthorizationStatus) status {
	[self processWithStatus:status];
}

- (void) locationManagerDidChangeAuthorization:(CLLocationManager *)manager {
	[self processWithStatus:manager.authorizationStatus];
}

- (void) dealloc {
	if (_manager) {
		_manager.delegate = nil;
		[_manager release];
	}
	[super dealloc];
}

@end

namespace Platform {

void ResolveCurrentExactLocation(Fn<void(Core::GeoLocation)> callback) {
	[[LocationDelegate alloc] initWithCallback:std::move(callback)
		allowPrompt:YES once:NO noFix:Fn<void()>()];
}

Purple::PrivacyWeather::LocationAccess CurrentWeatherLocationAccess() {
	const auto status = [] {
		if (@available(macOS 11, *)) {
			auto manager = [[CLLocationManager alloc] init];
			const auto result = [manager authorizationStatus];
			[manager release];
			return result;
		}
		return [CLLocationManager authorizationStatus];
	}();
	const auto enabled = [CLLocationManager locationServicesEnabled];
	LOG(("Purple Weather: authorization status %1, Location Services %2")
		.arg(int(status)).arg(enabled ? u"on"_q : u"off"_q));
	return enabled ? MacLocationAccess(int(status)) : LocationAccess::Disabled;
}

void ResolveCurrentWeatherLocation(
		bool allowPrompt,
		Fn<void(Core::GeoLocation)> callback,
		Fn<void()> noFix) {
	[[LocationDelegate alloc] initWithCallback:std::move(callback)
		allowPrompt:allowPrompt once:YES noFix:std::move(noFix)];
}

void ResolveWeatherAddress(
		const QString &address,
		Fn<void(Core::GeoLocation)> callback) {
	CLGeocoder *geocoder = [[CLGeocoder alloc] init];
	[geocoder geocodeAddressString:Q2NSString(address) completionHandler:^(
			NSArray<CLPlacemark*> *placemarks,
			NSError *error) {
		auto result = Core::GeoLocation();
		if (const auto location = [[placemarks firstObject] location]) {
			const auto coordinate = location.coordinate;
			result.point = QPointF(coordinate.latitude, coordinate.longitude);
			result.accuracy = Core::GeoLocationAccuracy::Exact;
		}
		callback(result);
		[geocoder release];
	}];
}

void ResolveLocationAddress(
		const Core::GeoLocation &location,
		const QString &language,
		Fn<void(Core::GeoAddress)> callback) {
	CLGeocoder *geocoder = [[CLGeocoder alloc] init];
	CLLocation *request = [[CLLocation alloc]
		initWithLatitude:location.point.x()
		longitude:location.point.y()];
	[geocoder reverseGeocodeLocation:request completionHandler:^(
			NSArray<CLPlacemark*> * __nullable placemarks,
			NSError * __nullable error) {
		if (placemarks && [placemarks count] > 0) {
			CLPlacemark *placemark = [placemarks firstObject];
			auto list = QStringList();
			const auto push = [&](NSString *text) {
				if (text) {
					const auto qt = NS2QString(text);
					if (!qt.isEmpty()) {
						list.push_back(qt);
					}
				}
			};
			push([placemark thoroughfare]);
			push([placemark locality]);
			push([placemark country]);
			callback({
				.name = list.join(u", "_q),
				.countryIso2 = NS2QString([placemark ISOcountryCode]),
				.country = NS2QString([placemark country]),
				.city = NS2QString([placemark locality]),
			});
		} else {
			callback({});
		}
		[geocoder release];
	}];
	[request release];
}

} // namespace Platform
