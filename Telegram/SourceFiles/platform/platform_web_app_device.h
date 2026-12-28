/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

#include <rpl/producer.h>

namespace Platform::WebAppDevice {

enum class Haptic {
	Light,
	Medium,
	Heavy,
	Rigid,
	Soft,
	Success,
	Warning,
	Error,
	Selection,
};
void PlayHaptic(Haptic haptic);

enum class Motion {
	Accelerometer,
	Gyroscope,
	Orientation,
	AbsoluteOrientation,
};
struct MotionSample {
	double x = 0.;
	double y = 0.;
	double z = 0.;
};
[[nodiscard]] bool MotionSupported(Motion motion);
[[nodiscard]] rpl::producer<MotionSample> MotionValues(
	Motion motion,
	crl::time interval);

enum class Biometry {
	None,
	Finger,
	Face,
};
[[nodiscard]] Biometry BiometryType();

} // namespace Platform::WebAppDevice
