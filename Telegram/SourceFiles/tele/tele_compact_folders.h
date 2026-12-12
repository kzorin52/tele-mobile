#pragma once

namespace style {
struct SideBarButton;
struct SettingsSlider;
} // namespace style

namespace Ui {
class SideBarButton;
} // namespace Ui

namespace Tele {

[[nodiscard]] bool CompactFolderBar();
[[nodiscard]] rpl::producer<bool> CompactFolderBarValue();
[[nodiscard]] bool CompactFolderTabs();
[[nodiscard]] rpl::producer<bool> CompactFolderTabsValue();

[[nodiscard]] int FiltersWidth();
[[nodiscard]] const style::SideBarButton &FolderBarStyle(
	const style::SideBarButton &st);
[[nodiscard]] int FolderBarIconSize(int size);
void SetupFolderBarButton(
	not_null<Ui::SideBarButton*> button,
	const style::SideBarButton &st,
	Fn<bool()> active);
void SetFolderBarIcon(
	not_null<Ui::SideBarButton*> button,
	const style::icon *icon,
	const style::icon *iconActive);
void SetFolderBarIconPainter(
	not_null<Ui::SideBarButton*> button,
	Fn<bool(QPainter&, QRect, QColor)> painter);
void SetFolderBarBadge(
	not_null<Ui::SideBarButton*> button,
	const QString &badge,
	bool muted);

[[nodiscard]] const style::SettingsSlider &FolderTabsStyle(
	const style::SettingsSlider &st);
void SyncFolderTabsStyles();
[[nodiscard]] int FolderTabIconWidth(const style::icon &icon);
[[nodiscard]] std::optional<QRect> FolderTabIconRect(
	const style::icon &icon,
	QPoint position,
	int lineHeight,
	int outerWidth);
[[nodiscard]] bool PaintFolderTabIcon(
	QPainter &p,
	const style::icon &icon,
	QPoint position,
	int lineHeight,
	int outerWidth,
	QColor color);

} // namespace Tele
