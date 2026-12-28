/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

#include "platform/platform_tray.h"

namespace Platform {

class Tray final {
public:
	[[nodiscard]] rpl::producer<> aboutToShowRequests() const {
		return rpl::never<>();
	}
	[[nodiscard]] rpl::producer<> showFromTrayRequests() const {
		return rpl::never<>();
	}
	[[nodiscard]] rpl::producer<> hideToTrayRequests() const {
		return rpl::never<>();
	}
	[[nodiscard]] rpl::producer<> iconClicks() const {
		return rpl::never<>();
	}

	[[nodiscard]] bool hasIcon() const {
		return false;
	}

	void createIcon() {
	}
	void destroyIcon() {
	}

	void updateIcon() {
	}

	void createMenu() {
	}
	void destroyMenu() {
	}

	void addAction(rpl::producer<QString> text, Fn<void()> &&callback) {
	}
	void addCheckableAction(
		rpl::producer<QString> text,
		rpl::producer<bool> checked,
		Fn<void()> &&callback) {
	}
	void addSeparator() {
	}

	void showTrayMessage() const {
	}
	[[nodiscard]] bool hasTrayMessageSupport() const {
		return false;
	}

	[[nodiscard]] rpl::lifetime &lifetime() {
		return _lifetime;
	}

private:
	rpl::lifetime _lifetime;

};

inline bool HasMonochromeSetting() {
	return false;
}

} // namespace Platform
