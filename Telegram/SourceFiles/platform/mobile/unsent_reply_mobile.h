/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

#include "platform/platform_mobile_notifications.h"

namespace Platform {

void KeepTypedText(MobileNotifications::Response &response);
void WarnReplyNotSent(
	const MobileNotifications::Response &response,
	crl::time delay = 0,
	bool quiet = false);

} // namespace Platform
