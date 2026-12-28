/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "platform/ios/current_geo_location_ios.h"

#include "base/platform/ios/base_utilities_ios.h"
#include "core/current_geo_location.h"

#include <CoreLocation/CoreLocation.h>

@interface IosLocationRequest : NSObject<CLLocationManagerDelegate>

- (instancetype) initWithCallback:(Fn<void(Core::GeoLocation)>)callback;

@end

@implementation IosLocationRequest {
	CLLocationManager *_manager;
	Fn<void(Core::GeoLocation)> _callback;
}

- (instancetype) initWithCallback:(Fn<void(Core::GeoLocation)>)callback {
	if (self = [super init]) {
		_callback = std::move(callback);
		_manager = [[CLLocationManager alloc] init];
		_manager.desiredAccuracy = kCLLocationAccuracyHundredMeters;
		_manager.delegate = self;
	}
	return self;
}

- (void) finishWith:(Core::GeoLocation)result {
	if (!_callback) {
		return;
	}
	_manager.delegate = nil;
	crl::on_main([=, callback = base::take(_callback)] {
		callback(result);
	});
	[self autorelease];
}

- (void) locationManagerDidChangeAuthorization:(CLLocationManager *)manager {
	switch (manager.authorizationStatus) {
	case kCLAuthorizationStatusNotDetermined:
		[manager requestWhenInUseAuthorization];
		break;
	case kCLAuthorizationStatusAuthorizedAlways:
	case kCLAuthorizationStatusAuthorizedWhenInUse:
		[manager requestLocation];
		break;
	case kCLAuthorizationStatusRestricted:
	case kCLAuthorizationStatusDenied:
		[self finishWith:{}];
		break;
	}
}

- (void) locationManager:(CLLocationManager *)manager didUpdateLocations:(NSArray<CLLocation*> *)locations {
	const auto coordinate = locations.lastObject.coordinate;
	[self finishWith:{
		.point = QPointF(coordinate.latitude, coordinate.longitude),
		.accuracy = Core::GeoLocationAccuracy::Exact,
	}];
}

- (void) locationManager:(CLLocationManager *)manager didFailWithError:(NSError *)error {
	[self finishWith:{}];
}

- (void) dealloc {
	[_manager release];
	[super dealloc];
}

@end

namespace Platform {

void ResolveCurrentExactLocation(Fn<void(Core::GeoLocation)> callback) {
	[[IosLocationRequest alloc] initWithCallback:std::move(callback)];
}

void ResolveLocationAddress(
		const Core::GeoLocation &location,
		const QString &language,
		Fn<void(Core::GeoAddress)> callback) {
	@autoreleasepool {
		CLGeocoder *geocoder = [[CLGeocoder alloc] init];
		CLLocation *request = [[[CLLocation alloc]
			initWithLatitude:location.point.x()
			longitude:location.point.y()] autorelease];
		NSLocale *locale = language.isEmpty()
			? nil
			: [NSLocale localeWithLocaleIdentifier:Q2NSString(language)];
		[geocoder
			reverseGeocodeLocation:request
			preferredLocale:locale
			completionHandler:^(
					NSArray<CLPlacemark*> *placemarks,
					NSError *error) {
				auto result = Core::GeoAddress();
				if (CLPlacemark *placemark = placemarks.firstObject) {
					result.countryIso2 = NS2QString(placemark.ISOcountryCode);
					result.country = NS2QString(placemark.country);
					result.city = NS2QString(placemark.locality);
					auto parts = QStringList{
						NS2QString(placemark.thoroughfare),
						result.city,
						result.country,
					};
					parts.removeAll(QString());
					result.name = parts.join(u", "_q);
				}
				crl::on_main([=] { callback(result); });
				[geocoder release];
			}];
	}
}

} // namespace Platform
