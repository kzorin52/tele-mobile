#pragma once

class PeerData;
class UserData;

namespace Main {
class Session;
} // namespace Main

namespace Ui::Menu {
struct MenuCallback;
} // namespace Ui::Menu

namespace Tele {

struct TeleNotification {
	not_null<UserData*> user;
	QString title;
	QString text;
	QString fallback;
	MsgId id = 0;
};

bool ShowTeleNotification(const TeleNotification &notification);

void SetupOnlineNotify(not_null<Main::Session*> session);
void AddOnlineNotifyAction(
	PeerData *peer,
	const Ui::Menu::MenuCallback &addAction);
[[nodiscard]] std::vector<UserId> OnlineWatched(
	not_null<Main::Session*> session);
void SetOnlineWatched(
	not_null<Main::Session*> session,
	const std::vector<not_null<PeerData*>> &peers);
[[nodiscard]] rpl::producer<int> OnlineWatchedCountValue(
	not_null<Main::Session*> session);

} // namespace Tele
