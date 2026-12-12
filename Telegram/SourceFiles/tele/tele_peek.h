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

void SetupPeekLastSeen(not_null<Main::Session*> session);
void AddPeekLastSeenAction(
	PeerData *peer,
	const Ui::Menu::MenuCallback &addAction);
[[nodiscard]] rpl::producer<TextWithEntities> PeekedStatusValue(
	not_null<PeerData*> peer);
[[nodiscard]] QString WithPeekedStatus(
	not_null<UserData*> user,
	const QString &status,
	TimeId now);
void PeekChatOpened(PeerData *peer);

} // namespace Tele
