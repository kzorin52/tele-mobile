/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

#include "core/application.h"
#include "core/sandbox.h"
#include "main/main_account.h"
#include "main/main_domain.h"

namespace Platform {

template <typename Callback>
void EnterFromSystem(Callback &&callback) {
	Core::Sandbox::Instance().customEnterFromEventLoop(
		std::forward<Callback>(callback));
}

template <typename Callback>
void EnumerateSessions(Callback &&callback) {
	for (const auto &[index, account] : Core::App().domain().accounts()) {
		if (const auto session = account->maybeSession()) {
			callback(not_null(session));
		}
	}
}

} // namespace Platform
