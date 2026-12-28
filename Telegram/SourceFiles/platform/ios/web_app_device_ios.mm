/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "platform/platform_web_app_device.h"

#include "base/integration.h"

#include <CoreMotion/CoreMotion.h>
#include <LocalAuthentication/LocalAuthentication.h>
#include <UIKit/UIKit.h>

namespace Platform::WebAppDevice {
namespace {

constexpr auto kGravity = 9.80665;
constexpr auto kDegrees = 180. / M_PI;

[[nodiscard]] MotionSample OrientationSample(CMAttitude *attitude) {
	const auto yaw = attitude.yaw * kDegrees;
	return {
		.x = (yaw < 0.) ? (yaw + 360.) : yaw,
		.y = attitude.pitch * kDegrees,
		.z = attitude.roll * kDegrees,
	};
}

} // namespace

void PlayHaptic(Haptic haptic) {
	const auto impact = [](UIImpactFeedbackStyle style) {
		const auto generator = [[UIImpactFeedbackGenerator alloc]
			initWithStyle:style];
		[generator impactOccurred];
		[generator release];
	};
	const auto notify = [](UINotificationFeedbackType type) {
		const auto generator = [[UINotificationFeedbackGenerator alloc] init];
		[generator notificationOccurred:type];
		[generator release];
	};
	switch (haptic) {
	case Haptic::Light: return impact(UIImpactFeedbackStyleLight);
	case Haptic::Medium: return impact(UIImpactFeedbackStyleMedium);
	case Haptic::Heavy: return impact(UIImpactFeedbackStyleHeavy);
	case Haptic::Rigid: return impact(UIImpactFeedbackStyleRigid);
	case Haptic::Soft: return impact(UIImpactFeedbackStyleSoft);
	case Haptic::Success: return notify(UINotificationFeedbackTypeSuccess);
	case Haptic::Warning: return notify(UINotificationFeedbackTypeWarning);
	case Haptic::Error: return notify(UINotificationFeedbackTypeError);
	case Haptic::Selection: {
		const auto generator = [[UISelectionFeedbackGenerator alloc] init];
		[generator selectionChanged];
		[generator release];
	} return;
	}
}

bool MotionSupported(Motion motion) {
	const auto manager = [[[CMMotionManager alloc] init] autorelease];
	switch (motion) {
	case Motion::Accelerometer: return manager.accelerometerAvailable;
	case Motion::Gyroscope: return manager.gyroAvailable;
	case Motion::Orientation: return manager.deviceMotionAvailable;
	case Motion::AbsoluteOrientation:
		return ([CMMotionManager availableAttitudeReferenceFrames]
			& CMAttitudeReferenceFrameXMagneticNorthZVertical) != 0;
	}
	return false;
}

rpl::producer<MotionSample> MotionValues(Motion motion, crl::time interval) {
	return [=](auto consumer) {
		auto result = rpl::lifetime();

		const auto manager = [[CMMotionManager alloc] init];
		const auto queue = [NSOperationQueue mainQueue];
		const auto seconds = interval / 1000.;
		const auto put = [=](MotionSample sample) {
			base::Integration::Instance().enterFromEventLoop([&] {
				consumer.put_next_copy(sample);
			});
		};
		if (motion == Motion::Accelerometer) {
			manager.accelerometerUpdateInterval = seconds;
			[manager
				startAccelerometerUpdatesToQueue:queue
				withHandler:^(CMAccelerometerData *data, NSError *error) {
					if (data && manager.accelerometerActive) {
						put({
							-data.acceleration.x * kGravity,
							-data.acceleration.y * kGravity,
							-data.acceleration.z * kGravity,
						});
					}
				}];
		} else if (motion == Motion::Gyroscope) {
			manager.gyroUpdateInterval = seconds;
			[manager
				startGyroUpdatesToQueue:queue
				withHandler:^(CMGyroData *data, NSError *error) {
					if (data && manager.gyroActive) {
						put({
							data.rotationRate.x,
							data.rotationRate.y,
							data.rotationRate.z,
						});
					}
				}];
		} else {
			manager.deviceMotionUpdateInterval = seconds;
			[manager
				startDeviceMotionUpdatesUsingReferenceFrame:((motion == Motion::AbsoluteOrientation)
						? CMAttitudeReferenceFrameXMagneticNorthZVertical
						: CMAttitudeReferenceFrameXArbitraryZVertical)
				toQueue:queue
				withHandler:^(CMDeviceMotion *data, NSError *error) {
					if (data && manager.deviceMotionActive) {
						put(OrientationSample(data.attitude));
					}
				}];
		}
		result.add([=] {
			[manager stopAccelerometerUpdates];
			[manager stopGyroUpdates];
			[manager stopDeviceMotionUpdates];
			[manager release];
		});
		return result;
	};
}

Biometry BiometryType() {
	const auto context = [[[LAContext alloc] init] autorelease];
	if (![context
			canEvaluatePolicy:LAPolicyDeviceOwnerAuthenticationWithBiometrics
			error:nil]) {
		return Biometry::None;
	}
	return (context.biometryType == LABiometryTypeTouchID)
		? Biometry::Finger
		: Biometry::Face;
}

} // namespace Platform::WebAppDevice
