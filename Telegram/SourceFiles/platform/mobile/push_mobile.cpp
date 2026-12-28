/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "platform/mobile/push_mobile.h"

#include "apiwrap.h"
#include "base/call_delayed.h"
#include "base/qt_signal_producer.h"
#include "core/application.h"
#include "core/core_settings.h"
#include "main/main_account.h"
#include "main/main_domain.h"
#include "main/main_session.h"
#include "platform/mobile/helpers_mobile.h"
#include "platform/platform_mobile_notifications.h"
#include "storage/storage_domain.h"
#include "window/notifications_manager.h"

#include <QtGui/QGuiApplication>

namespace Platform {
namespace {

constexpr auto kRefreshDelay = crl::time(500);
constexpr auto kRepeatEach = 24 * 60 * 60 * crl::time(1000);
constexpr auto kRetryAfter = 5 * 60 * crl::time(1000);
constexpr auto kNeverLocked = -1;

[[nodiscard]] int LockPeriod() {
	const auto &settings = Core::App().settings();
	using View = Core::Settings::NotifyView;
	return (settings.notifyView() != View::ShowPreview)
		? 0
		: !Core::App().domain().local().hasLocalPasscode()
		? kNeverLocked
		: Core::App().passcodeLocked()
		? 0
		: settings.autoLock();
}

[[nodiscard]] QVector<MTPlong> Wrap(const std::vector<uint64> &ids) {
	auto result = QVector<MTPlong>();
	result.reserve(ids.size());
	for (const auto id : ids) {
		result.push_back(MTP_long(id));
	}
	return result;
}

[[nodiscard]] bool NotificationsSelected(not_null<Main::Session*> session) {
	const auto &system = Core::App().notifications();
	return system.accountSelected(session)
		|| (&session->account() == &Core::App().domain().active()
			&& !system.otherAccountSelected(session));
}

} // namespace

Main::Session *PushSession(uint64 sessionId) {
	auto result = (Main::Session*)nullptr;
	EnumerateSessions([&](not_null<Main::Session*> session) {
		if (session->uniqueId() == sessionId
			|| session->userId().bare == sessionId) {
			result = session;
		}
	});
	return result;
}

Push::Push()
: _refreshTimer([=] { refresh(); }) {
	MobilePush::TokensValue(
	) | rpl::on_next([=](const std::vector<MobilePush::Token> &tokens) {
		_tokens = tokens;
		refreshDelayed();
	}, _lifetime);

	MobileNotifications::PermissionValue(
	) | rpl::on_next([=](MobileNotifications::Permission permission) {
		_allowed = (permission == MobileNotifications::Permission::Allowed);
		refreshDelayed();
	}, _lifetime);

	Core::App().domain().accountsChanges(
	) | rpl::on_next([=] {
		watchAccounts();
	}, _lifetime);

	rpl::merge(
		Core::App().notifications().settingsChanged() | rpl::to_empty,
		Core::App().passcodeLockChanges() | rpl::to_empty,
		Core::App().domain().local().localPasscodeChanged(),
		base::qt_signal_producer(
			qGuiApp,
			&QGuiApplication::applicationStateChanged
		) | rpl::filter(
			rpl::mappers::_1 == Qt::ApplicationActive
		) | rpl::to_empty
	) | rpl::on_next([=] {
		refreshDelayed();
	}, _lifetime);

	base::qt_signal_producer(
		qGuiApp,
		&QGuiApplication::applicationStateChanged
	) | rpl::filter(
		rpl::mappers::_1 == Qt::ApplicationSuspended
	) | rpl::on_next([=] {
		refresh();
	}, _lifetime);

	watchAccounts();
}

Push::~Push() = default;

bool Push::deliversFor(uint64 sessionId) const {
	return ranges::any_of(_registered, [&](const auto &entry) {
		return (entry.first.first == sessionId)
			&& (entry.first.second != MobilePush::TokenType::ApnsVoip)
			&& entry.second.confirmed;
	});
}

void Push::watchAccounts() {
	_accountsLifetime.destroy();
	for (const auto &[index, account] : Core::App().domain().accounts()) {
		account->sessionChanges(
		) | rpl::on_next([=](Main::Session*) {
			refreshDelayed();
		}, _accountsLifetime);
	}
	refreshDelayed();
}

void Push::refreshDelayed() {
	if (!_refreshTimer.isActive()) {
		_refreshTimer.callOnce(kRefreshDelay);
	}
}

void Push::refresh() {
	auto ids = std::vector<uint64>();
	EnumerateSessions([&](not_null<Main::Session*> session) {
		ids.push_back(session->uniqueId());
	});
	for (auto i = begin(_registered); i != end(_registered);) {
		if (ranges::contains(ids, i->first.first)) {
			++i;
		} else {
			_lockPeriods.remove(i->first.first);
			i = _registered.erase(i);
		}
	}
	if (ids.empty()) {
		return;
	}
	if (_allowed && !_requested) {
		_requested = true;
		MobilePush::Request();
	}
	const auto show = _allowed && Core::App().settings().desktopNotify();
	EnumerateSessions([&](not_null<Main::Session*> session) {
		const auto id = session->uniqueId();
		for (const auto &token : _tokens) {
			const auto wanted
				= (token.type == MobilePush::TokenType::ApnsVoip)
				|| (show && NotificationsSelected(session));
			auto others = ids;
			others.erase(ranges::find(others, id));
			if (!wanted) {
				unregisterToken(session, token, others);
				continue;
			}
			registerToken(session, token, std::move(others));
		}
		refreshLocked(session);
	});
}

void Push::refreshLocked(not_null<Main::Session*> session) {
	const auto id = session->uniqueId();
	const auto period = LockPeriod();
	const auto i = _lockPeriods.find(id);
	if (!deliversFor(id)
		|| (i != end(_lockPeriods) && i->second == period)) {
		return;
	}
	_lockPeriods[id] = period;
	session->api().request(MTPaccount_UpdateDeviceLocked(
		MTP_int(period)
	)).fail(crl::guard(this, [=](const MTP::Error &error) {
		LOG(("Push Error: Could not update the lock period: %1"
			).arg(error.type()));
		_lockPeriods.remove(id);
	})).send();
}

void Push::registerToken(
		not_null<Main::Session*> session,
		const MobilePush::Token &token,
		std::vector<uint64> others) {
	const auto key = Key(session->uniqueId(), token.type);
	const auto noMuted = !Core::App().settings().includeMutedCounter();
	const auto now = crl::now();
	const auto i = _registered.find(key);
	if (i != end(_registered)
		&& i->second.wanted
		&& i->second.token == token
		&& i->second.others == others
		&& i->second.noMuted == noMuted
		&& now < i->second.repeatAt) {
		return;
	}
	const auto confirmed = (i != end(_registered)) && i->second.confirmed;
	const auto list = Wrap(others);
	_registered[key] = Registration{
		.token = token,
		.others = std::move(others),
		.noMuted = noMuted,
		.repeatAt = now + kRepeatEach,
		.confirmed = confirmed,
	};
	using Flag = MTPaccount_RegisterDevice::Flag;
	session->api().request(MTPaccount_RegisterDevice(
		MTP_flags(noMuted ? Flag::f_no_muted : Flag()),
		MTP_int(int(token.type)),
		MTP_string(token.value),
		MTP_bool(token.sandbox),
		MTP_bytes(),
		MTP_vector<MTPlong>(list)
	)).done(crl::guard(this, [=] {
		const auto i = _registered.find(key);
		if (i != end(_registered)
			&& i->second.wanted
			&& i->second.token == token) {
			i->second.confirmed = true;
			refreshDelayed();
		}
	})).fail(crl::guard(this, [=](const MTP::Error &error) {
		LOG(("Push Error: Could not register a token of type %1: %2"
			).arg(int(token.type)
			).arg(error.type()));
		retryLater(key, token);
	})).send();
}

void Push::unregisterToken(
		not_null<Main::Session*> session,
		const MobilePush::Token &token,
		const std::vector<uint64> &others) {
	const auto key = Key(session->uniqueId(), token.type);
	const auto now = crl::now();
	const auto i = _registered.find(key);
	if (i != end(_registered)
		&& !i->second.wanted
		&& i->second.token == token
		&& now < i->second.repeatAt) {
		return;
	}
	_registered[key] = Registration{
		.token = token,
		.repeatAt = now + kRepeatEach,
		.wanted = false,
	};
	_lockPeriods.remove(session->uniqueId());
	session->api().request(MTPaccount_UnregisterDevice(
		MTP_int(int(token.type)),
		MTP_string(token.value),
		MTP_vector<MTPlong>(Wrap(others))
	)).fail(crl::guard(this, [=](const MTP::Error &error) {
		LOG(("Push Error: Could not unregister a token of type %1: %2"
			).arg(int(token.type)
			).arg(error.type()));
		retryLater(key, token);
	})).send();
}

void Push::retryLater(Key key, const MobilePush::Token &token) {
	const auto i = _registered.find(key);
	if (i == end(_registered) || i->second.token != token) {
		return;
	}
	i->second.confirmed = false;
	i->second.repeatAt = crl::now() + kRetryAfter;
	base::call_delayed(kRetryAfter, this, [=] {
		refreshDelayed();
	});
}

} // namespace Platform
