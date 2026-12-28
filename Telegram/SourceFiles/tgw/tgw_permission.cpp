/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "tgw/tgw_permission.h"

#include "base/platform/base_platform_info.h"
#include "base/options.h"
#include "data/data_user.h"
#include "history/history.h"
#include "history/history_item.h"
#include "main/main_account.h"
#include "main/main_session.h"
#include "platform/platform_widget_helper.h"
#include "storage/storage_account.h"
#include "tele/tele_options.h"
#include "tgw/tgw_wallet.h"

namespace Tgw {
namespace {

struct Given {
	base::flat_set<GlobalMsgId> items;
	rpl::event_stream<> changes;
};

[[nodiscard]] Given &AllGiven() {
	static auto result = Given();
	return result;
}

[[nodiscard]] Storage::Account &StorageFor(not_null<UserData*> bot) {
	return bot->session().account().local();
}

[[nodiscard]] Permission Resolve(Fn<bool()> given) {
	return Tele::NoWidgets()
		? Permission::TurnedOff
		: !AsksToRun()
		? Permission::Allowed
		: !Platform::WidgetHelper::Enabled()
		? Permission::Unavailable
		: given()
		? Permission::Allowed
		: Permission::Ask;
}

} // namespace

bool AsksToRun() {
	return Platform::IsMobile();
}

Permission RunPermission(not_null<HistoryItem*> item) {
	return Resolve([&] {
		const auto bot = QueryBot(item);
		return bot
			? StorageFor(bot).isPeerTrustedRunWidgets(bot->id)
			: AllGiven().items.contains(item->globalId());
	});
}

Permission RunPermission(not_null<UserData*> bot) {
	return Resolve([&] {
		return StorageFor(bot).isPeerTrustedRunWidgets(bot->id);
	});
}

void AllowRunning(not_null<HistoryItem*> item) {
	if (const auto bot = QueryBot(item)) {
		SetRunAllowed(bot, true);
	} else if (AllGiven().items.emplace(item->globalId()).second) {
		AllGiven().changes.fire({});
	}
}

void SetRunAllowed(not_null<UserData*> bot, bool allowed) {
	auto &storage = StorageFor(bot);
	if (storage.isPeerTrustedRunWidgets(bot->id) != allowed) {
		storage.setPeerTrustedRunWidgets(bot->id, allowed);
		AllGiven().changes.fire({});
	}
}

rpl::producer<> RunPermissionChanges() {
	return rpl::merge(
		AllGiven().changes.events(),
		base::options::lookup<bool>(Tele::kOptionNoWidgets).changes());
}

} // namespace Tgw
