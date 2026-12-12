#pragma once

namespace Data {
class ChatFilter;
} // namespace Data

namespace Main {
class Session;
} // namespace Main

namespace Window {
class SessionController;
} // namespace Window

namespace Tele {

[[nodiscard]] int HiddenFolderTabs(not_null<Main::Session*> session);
[[nodiscard]] const std::vector<Data::ChatFilter> &FolderTabs(
	not_null<Main::Session*> session);
[[nodiscard]] std::optional<FilterId> FolderTabId(
	not_null<Main::Session*> session,
	int index);
void RestoreHiddenFolderTabs(
	not_null<Main::Session*> session,
	std::vector<FilterId> &order);
[[nodiscard]] rpl::producer<> FolderTabsChanges(
	not_null<Main::Session*> session);
void SetupFolderTabs(not_null<Window::SessionController*> controller);

} // namespace Tele
