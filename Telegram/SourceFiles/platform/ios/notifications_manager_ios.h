/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

#include "platform/platform_notifications_manager.h"

namespace Platform {
namespace Notifications {

inline bool SkipToastForCustom() {
	return false;
}

inline void MaybePlaySoundForCustom(Fn<void()> playSound) {
	playSound();
}

inline void MaybeFlashBounceForCustom(Fn<void()> flashBounce) {
	flashBounce();
}

inline bool WaitForInputForCustom() {
	return false;
}

inline bool Supported() {
	return false;
}

inline bool Enforced() {
	return true;
}

inline bool ByDefault() {
	return false;
}

inline bool VolumeSupported() {
	return true;
}

inline void Create(Window::Notifications::System *system) {
	system->setManager([] {
		return std::unique_ptr<Window::Notifications::Manager>();
	});
}

} // namespace Notifications
} // namespace Platform
