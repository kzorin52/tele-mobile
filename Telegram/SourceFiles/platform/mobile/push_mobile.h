/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

#include "base/timer.h"
#include "base/weak_ptr.h"
#include "platform/platform_mobile_push.h"

namespace Main {
class Account;
class Session;
} // namespace Main

namespace Platform {

class Push final : public base::has_weak_ptr {
public:
	Push();
	~Push();

	[[nodiscard]] bool deliversFor(uint64 sessionId) const;

private:
	struct Registration {
		MobilePush::Token token;
		std::vector<uint64> others;
		bool noMuted = false;
		crl::time repeatAt = 0;
		bool wanted = true;
		bool confirmed = false;
	};
	using Key = std::pair<uint64, MobilePush::TokenType>;

	void watchAccounts();
	void refresh();
	void refreshDelayed();
	void refreshLocked(not_null<Main::Session*> session);
	void registerToken(
		not_null<Main::Session*> session,
		const MobilePush::Token &token,
		std::vector<uint64> others);
	void unregisterToken(
		not_null<Main::Session*> session,
		const MobilePush::Token &token,
		const std::vector<uint64> &others);

	void retryLater(Key key, const MobilePush::Token &token);

	std::vector<MobilePush::Token> _tokens;
	base::flat_map<Key, Registration> _registered;
	base::flat_map<uint64, int> _lockPeriods;
	bool _allowed = false;
	bool _requested = false;

	base::Timer _refreshTimer;
	rpl::lifetime _accountsLifetime;
	rpl::lifetime _lifetime;

};

[[nodiscard]] Main::Session *PushSession(uint64 sessionId);

} // namespace Platform
