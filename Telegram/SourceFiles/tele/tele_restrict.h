#pragma once

#include "window/window_peer_menu.h"

class HistoryItem;
class PeerData;
class UserData;

namespace Main {
class Session;
} // namespace Main

namespace Ui {
class PopupMenu;
} // namespace Ui

namespace Window {
class SessionController;
} // namespace Window

namespace Tele {

void AddRestrictAction(
	not_null<Window::SessionController*> controller,
	PeerData *group,
	not_null<PeerData*> participant,
	const Window::PeerMenuCallback &addAction);
[[nodiscard]] UserData *LoadedUserById(
	not_null<Main::Session*> session,
	const QString &query);

void AddRestrictAction(
	not_null<Ui::PopupMenu*> menu,
	not_null<Window::SessionController*> controller,
	not_null<HistoryItem*> item);

} // namespace Tele
