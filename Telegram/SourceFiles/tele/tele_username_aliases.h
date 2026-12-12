#pragma once

class ClickHandler;
class History;
class PeerData;
class UserData;

namespace Main {
class Session;
class SessionShow;
} // namespace Main

namespace Ui {
class FlatLabel;
class PopupMenu;
} // namespace Ui

namespace Ui::Menu {
struct MenuCallback;
} // namespace Ui::Menu

namespace Window {
class SessionController;
class SessionNavigation;
} // namespace Window

namespace Tele {

struct UsernameAlias {
	QString alias;
	PeerId id;
};

struct UsernameAliasMention {
	QString alias;
	not_null<UserData*> user;
};

[[nodiscard]] std::vector<UsernameAlias> UsernameAliases(
	not_null<Main::Session*> session);
[[nodiscard]] rpl::producer<> UsernameAliasesChanges();
[[nodiscard]] rpl::producer<int> UsernameAliasesCountValue(
	not_null<Main::Session*> session);
[[nodiscard]] rpl::producer<TextWithEntities> PeerAliasesTextValue(
	not_null<PeerData*> peer);
void SetupPeerAliasesLabel(
	not_null<Ui::FlatLabel*> label,
	not_null<PeerData*> peer,
	not_null<Window::SessionController*> controller);
void RemoveUsernameAlias(
	not_null<Main::Session*> session,
	const QString &alias);
void AddUsernameAliasAction(
	not_null<Window::SessionController*> controller,
	PeerData *peer,
	const Ui::Menu::MenuCallback &addAction);
[[nodiscard]] bool ResolveUsernameAlias(
	not_null<Window::SessionNavigation*> navigation,
	const QString &username,
	const Fn<void(not_null<PeerData*>)> &done,
	const Fn<void(QString)> &resolveReal);
[[nodiscard]] std::vector<QString> WithServerUsernames(
	not_null<PeerData*> peer,
	const std::vector<QString> &usernames);
[[nodiscard]] bool IsServerUsername(
	not_null<PeerData*> peer,
	const QString &username);
void AddOpenRealUsernameAction(
	not_null<Ui::PopupMenu*> menu,
	const std::shared_ptr<Main::SessionShow> &show,
	const std::shared_ptr<ClickHandler> &link);
void AddAliasMentionActions(
	not_null<Ui::PopupMenu*> menu,
	const std::shared_ptr<Main::SessionShow> &show,
	const std::shared_ptr<ClickHandler> &link);
[[nodiscard]] std::vector<UsernameAliasMention> UsernameAliasMentions(
	not_null<Main::Session*> session,
	const QString &filter);
[[nodiscard]] std::vector<not_null<PeerData*>> UsernameAliasPeers(
	not_null<Main::Session*> session,
	const QString &query,
	bool resolve = false);
[[nodiscard]] rpl::producer<not_null<Main::Session*>> UsernameAliasPeersResolved();
void ReplaceUsernameAliases(
	not_null<History*> history,
	TextWithEntities &text);
[[nodiscard]] QString NormalizeUsernameAliases(const QString &value);
[[nodiscard]] QString InlineBotUsername(
	not_null<Main::Session*> session,
	const QString &username);

} // namespace Tele
