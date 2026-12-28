/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "platform/mobile/pushed_calls_mobile.h"

#include "base/call_delayed.h"
#include "core/application.h"
#include "main/main_domain.h"
#include "platform/mobile/push_mobile.h"

namespace Platform {
namespace {

constexpr auto kAccountCheckDelay = 5 * crl::time(1000);

[[nodiscard]] bool AccountMissing(uint64 selfId) {
	return Core::IsAppLaunched()
		&& Core::App().domain().started()
		&& !PushSession(selfId);
}

} // namespace

void WatchPushedCall(uint64 selfId, Fn<void()> expired) {
	base::call_delayed(kAccountCheckDelay, [=] {
		if (AccountMissing(selfId)) {
			expired();
		}
	});
	base::call_delayed(kPushedCallLimit, expired);
}

} // namespace Platform
