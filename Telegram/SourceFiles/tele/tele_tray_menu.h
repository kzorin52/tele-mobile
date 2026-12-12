#pragma once

#include "tele/tele_menu_layout.h"

namespace Platform {
class Tray;
} // namespace Platform

namespace Ui::Menu {
class ItemBase;
class Menu;
} // namespace Ui::Menu

namespace Tele {

class MenuIcon;

struct TrayMenuHooks {
	Fn<rpl::producer<>()> textUpdates;
	Fn<bool()> windowActive;
	Fn<void()> showHide;
	Fn<void()> toggleNotifications;
};

struct TrayMenuItemDescriptor {
	rpl::producer<QString> text;
	Fn<void()> callback;
	std::shared_ptr<const MenuIcon> icon;
	std::optional<rpl::producer<bool>> checked;
};

[[nodiscard]] bool FillTrayMenu(
	Platform::Tray &tray,
	const TrayMenuHooks &hooks);
[[nodiscard]] rpl::producer<> TrayMenuLayoutChanges();
not_null<Ui::Menu::ItemBase*> AddTrayMenuItem(
	not_null<Ui::Menu::Menu*> menu,
	TrayMenuItemDescriptor &&descriptor);

[[nodiscard]] bool TrayMenuIcons();
[[nodiscard]] bool TrayMenuTwoStates(const QString &key);
[[nodiscard]] std::pair<QString, QString> TrayMenuDefaultStates(
	const QString &key);
[[nodiscard]] QString TrayMenuDefaultTitle(const MenuEntry &entry);
[[nodiscard]] QString TrayMenuEntryTitle(const MenuEntry &entry);
[[nodiscard]] const style::icon *TrayMenuEntryIcon(const MenuEntry &entry);
[[nodiscard]] bool TrayMenuHasIcons(const MenuLayout &layout);
void FillTrayMenuPreview(
	not_null<Ui::Menu::Menu*> menu,
	const MenuLayout &layout);

} // namespace Tele
