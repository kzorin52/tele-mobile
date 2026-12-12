#pragma once

class History;

namespace Data {
class ChatFilter;
} // namespace Data

namespace Main {
class Session;
} // namespace Main

namespace Ui::Menu {
struct MenuCallback;
} // namespace Ui::Menu

namespace Window {
class SessionController;
} // namespace Window

namespace Tele {

inline constexpr auto kUnsortedFolderId = FilterId(0x7FFFFF00);

[[nodiscard]] bool IsUnsortedFolder(FilterId id);
[[nodiscard]] Data::ChatFilter UnsortedFolderFilter();
[[nodiscard]] std::optional<bool> UnsortedFolderContains(
	const Data::ChatFilter &filter,
	not_null<History*> history);
void RefreshUnsortedFolder(not_null<Main::Session*> session);
void AddUnsortedFolderActions(
	not_null<Window::SessionController*> controller,
	const Ui::Menu::MenuCallback &addAction);

} // namespace Tele
