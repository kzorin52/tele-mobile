#pragma once

#include "base/unique_qptr.h"

class PeerData;

namespace Ui {
class PopupMenu;
} // namespace Ui

namespace Ui::Menu {
struct MenuCallback;
} // namespace Ui::Menu

namespace Window {
class SessionController;
} // namespace Window

namespace Tele {

void AddCollectionCopyLink(
	const Ui::Menu::MenuCallback &addAction,
	not_null<Window::SessionController*> window,
	not_null<PeerData*> peer,
	int id);
void ShowCollectionLinkMenu(
	base::unique_qptr<Ui::PopupMenu> &menu,
	not_null<QWidget*> parent,
	not_null<Window::SessionController*> window,
	not_null<PeerData*> peer,
	const QString &id);

} // namespace Tele
