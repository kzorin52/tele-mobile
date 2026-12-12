#pragma once

#include "tele/tele_menu_layout.h"

namespace Ui {
class GenericBox;
} // namespace Ui

namespace Tele {

void SideMenuItemBox(
	not_null<Ui::GenericBox*> box,
	MenuEntry entry,
	Fn<void(MenuEntry)> done);
void SideMenuItemIconBox(
	not_null<Ui::GenericBox*> box,
	MenuEntry entry,
	Fn<void(MenuEntry)> done);
void TrayMenuItemBox(
	not_null<Ui::GenericBox*> box,
	MenuEntry entry,
	Fn<void(MenuEntry)> done);
void SideMenuBadgeBox(
	not_null<Ui::GenericBox*> box,
	MenuEntry entry,
	Fn<void(MenuEntry)> done);
void SideMenuOptionBox(
	not_null<Ui::GenericBox*> box,
	base::flat_set<QString> taken,
	Fn<void(QString)> chosen);

} // namespace Tele
