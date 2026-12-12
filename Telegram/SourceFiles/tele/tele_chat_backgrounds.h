#pragma once

class PeerData;

namespace Main {
class Session;
} // namespace Main

namespace Ui {
class ChatTheme;
} // namespace Ui

namespace Ui::Menu {
struct MenuCallback;
} // namespace Ui::Menu

namespace Window {
class SessionController;
} // namespace Window

namespace Tele {

struct ChatBackground {
	PeerId id;
	bool none = false;
};

[[nodiscard]] auto ChatBackgroundThemeValue(
	not_null<Window::SessionController*> controller,
	not_null<PeerData*> peer,
	rpl::producer<std::shared_ptr<Ui::ChatTheme>> cloud)
-> rpl::producer<std::shared_ptr<Ui::ChatTheme>>;
void AddChatBackgroundAction(
	not_null<Window::SessionController*> controller,
	PeerData *peer,
	const Ui::Menu::MenuCallback &addAction);

[[nodiscard]] std::vector<ChatBackground> ChatBackgrounds(
	not_null<Main::Session*> session);
[[nodiscard]] rpl::producer<> ChatBackgroundsChanges();
[[nodiscard]] rpl::producer<int> ChatBackgroundsCountValue(
	not_null<Main::Session*> session);
void ResetChatBackground(not_null<PeerData*> peer);
[[nodiscard]] QString NormalizeChatBackgrounds(
	const QString &value,
	Fn<bool(const QString &file)> hasFile);
[[nodiscard]] QStringList ChatBackgroundFiles(const QString &value);
[[nodiscard]] QString ChatBackgroundFilePath(const QString &file);

} // namespace Tele
