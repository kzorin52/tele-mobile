/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

class HistoryItem;
class UserData;

namespace Tgw {

enum class Permission : uchar {
	Allowed,
	Ask,
	TurnedOff,
	Unavailable,
};

[[nodiscard]] bool AsksToRun();

[[nodiscard]] Permission RunPermission(not_null<HistoryItem*> item);
[[nodiscard]] Permission RunPermission(not_null<UserData*> bot);
void AllowRunning(not_null<HistoryItem*> item);
void SetRunAllowed(not_null<UserData*> bot, bool allowed);
[[nodiscard]] rpl::producer<> RunPermissionChanges();

} // namespace Tgw
