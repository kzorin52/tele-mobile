#pragma once

#include "tele/tele_menu_layout.h"

namespace Main {
class Session;
} // namespace Main

namespace Ui {
class PopupMenu;
class RpWidget;
class SettingsButton;
class VerticalLayout;
} // namespace Ui

namespace Window {
class SessionController;
} // namespace Window

namespace Tele {

class MenuIcon;

enum class SideMenuExtra : uchar {
	None,
	Option,
	Page,
	Switch,
	Link,
};

struct SideMenuChoice {
	QString key;
	QString title;
	const style::icon *icon = nullptr;
};

void MarkSideMenuItem(
	not_null<Ui::VerticalLayout*> menu,
	const QString &key);
void ApplySideMenuLayout(
	not_null<Ui::VerticalLayout*> menu,
	not_null<Window::SessionController*> controller);
[[nodiscard]] bool SideMenuArranged(not_null<Ui::VerticalLayout*> menu);
void AddSideMenuRowActions(
	not_null<Ui::PopupMenu*> menu,
	const QString &key,
	not_null<Window::SessionController*> controller);
void SetupSideMenuRowMenu(
	not_null<Ui::SettingsButton*> button,
	const QString &key,
	not_null<Window::SessionController*> controller);

[[nodiscard]] SideMenuExtra SideMenuExtraOf(const QString &key);
[[nodiscard]] bool SideMenuEntryValid(const MenuEntry &entry);
[[nodiscard]] bool SideMenuBadgeColorValid(const QString &color);
[[nodiscard]] QColor SideMenuBadgeColor(const QString &color);
[[nodiscard]] std::vector<QString> SideMenuBadgePresets();
[[nodiscard]] QString SideMenuLinkKey(const MenuLayout &layout);
[[nodiscard]] QString SideMenuNormalizedLink(const QString &target);

[[nodiscard]] QString SideMenuDefaultTitle(const MenuEntry &entry);
[[nodiscard]] QString SideMenuEntryTitle(const MenuEntry &entry);
[[nodiscard]] const style::icon *SideMenuEntryIcon(const MenuEntry &entry);
[[nodiscard]] std::shared_ptr<const MenuIcon> SideMenuIcon(
	const QString &spec,
	Main::Session *session = nullptr);
[[nodiscard]] Main::Session *SideMenuSession();

[[nodiscard]] std::vector<SideMenuChoice> SideMenuOptionChoices();
[[nodiscard]] std::vector<SideMenuChoice> SideMenuPageChoices();
[[nodiscard]] std::vector<SideMenuChoice> SideMenuSwitchChoices();

[[nodiscard]] rpl::producer<bool> SideMenuToggleValue(const QString &key);
void SideMenuFlipToggle(const QString &key, Fn<void()> restartNeeded);
void SideMenuOpenPage(
	const QString &key,
	not_null<Window::SessionController*> controller);

[[nodiscard]] QSize SideMenuBadgeSize(const QString &text);
void PaintSideMenuBadge(
	QPainter &p,
	QPoint position,
	const QString &text,
	const QString &color);
void AddSideMenuBadge(
	not_null<Ui::SettingsButton*> button,
	const QString &text,
	const QString &color,
	bool toggle);
void FillSideMenuPreview(
	not_null<Ui::VerticalLayout*> container,
	const MenuLayout &layout);

} // namespace Tele
