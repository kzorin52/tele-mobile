#pragma once

class PeerData;
class UserData;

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

struct LocalNameEntry {
	PeerId id;
	QString name;
};

[[nodiscard]] QString ApplyLocalName(
	not_null<const UserData*> user,
	const QString &name);
[[nodiscard]] bool HasLocalName(not_null<const UserData*> user);
[[nodiscard]] QString LocalRealName(not_null<const UserData*> user);
[[nodiscard]] rpl::producer<TextWithEntities> LocalRealNameValue(
	not_null<PeerData*> peer);
[[nodiscard]] std::vector<LocalNameEntry> LocalNames(
	not_null<Main::Session*> session);
[[nodiscard]] rpl::producer<> LocalNamesChanges();
[[nodiscard]] rpl::producer<int> LocalNamesCountValue(
	not_null<Main::Session*> session);
void RemoveLocalName(not_null<Main::Session*> session, PeerId id);
void SetUserLocalName(not_null<UserData*> user, const QString &name);
void AddLocalNameAction(
	not_null<Window::SessionController*> controller,
	PeerData *peer,
	const Ui::Menu::MenuCallback &addAction);
[[nodiscard]] QString NormalizeLocalNames(const QString &value);

} // namespace Tele
