#pragma once

class PeerData;

namespace Data {
class Thread;
} // namespace Data

namespace Main {
class Session;
} // namespace Main

namespace Ui {
class PopupMenu;
} // namespace Ui

namespace Ui::Menu {
struct MenuCallback;
} // namespace Ui::Menu

namespace Tele {

void SetupMute(not_null<Main::Session*> session);
[[nodiscard]] bool MutedByFolder(not_null<const PeerData*> peer);
[[nodiscard]] bool SilencedCompletely(not_null<const Data::Thread*> thread);
void AddMuteFolderAction(
	not_null<Main::Session*> session,
	FilterId id,
	const Ui::Menu::MenuCallback &addAction);
void AddSilenceAction(not_null<Ui::PopupMenu*> menu, Data::Thread *thread);

} // namespace Tele
