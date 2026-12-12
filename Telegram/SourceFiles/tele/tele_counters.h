#pragma once

namespace Data {
class Session;
} // namespace Data

namespace Dialogs {
struct UnreadState;
} // namespace Dialogs

namespace Main {
class Account;
class Session;
} // namespace Main

namespace Ui::Menu {
struct MenuCallback;
} // namespace Ui::Menu

namespace Tele {

[[nodiscard]] rpl::producer<Dialogs::UnreadState> FolderTabUnreadState(
	rpl::producer<Dialogs::UnreadState> state);

[[nodiscard]] int AppUnreadBadge(int badge);
[[nodiscard]] rpl::producer<> AppUnreadBadgeChanges();

[[nodiscard]] Main::Session *CountedSession(
	not_null<Main::Account*> account);
[[nodiscard]] int UnreadBadge(not_null<Data::Session*> data);
[[nodiscard]] bool UnreadBadgeMuted(not_null<Data::Session*> data);

void AddAccountCounterAction(
	not_null<Main::Session*> session,
	const Ui::Menu::MenuCallback &addAction);

} // namespace Tele
