#pragma once

#include "ui/widgets/menu/menu_action.h"
#include "ui/widgets/menu/menu_add_action_callback.h"

namespace Main {
class Session;
} // namespace Main

namespace Ui {
class PopupMenu;
class RpWidget;
} // namespace Ui

namespace Tele {

class MenuIcon {
public:
	using PaintFn = Fn<void(QPainter&, QRect, QColor)>;

	virtual ~MenuIcon() = default;

	[[nodiscard]] virtual PaintFn bind(Fn<void()> repaint) const = 0;

};

[[nodiscard]] std::shared_ptr<const MenuIcon> MakeStyleMenuIcon(
	not_null<const style::icon*> icon);
[[nodiscard]] std::shared_ptr<const MenuIcon> MakeEmojiMenuIcon(
	const QString &emoji);
[[nodiscard]] std::shared_ptr<const MenuIcon> MakeSvgMenuIcon(
	const QByteArray &svg);
[[nodiscard]] std::shared_ptr<const MenuIcon> MakeImageMenuIcon(
	const QImage &image);
[[nodiscard]] std::shared_ptr<const MenuIcon> MakeCustomEmojiMenuIcon(
	not_null<Main::Session*> session,
	uint64 documentId);

[[nodiscard]] QSize MenuIconSize();
[[nodiscard]] QColor MenuIconColor(const style::Menu &st, bool selected);
[[nodiscard]] bool MenuHasIcons(const style::Menu &st);

class IconMenuAction final : public Ui::Menu::Action {
public:
	IconMenuAction(
		not_null<Ui::Menu::Menu*> parent,
		const style::Menu &st,
		const QString &text,
		Fn<void()> callback,
		std::shared_ptr<const MenuIcon> icon);

	[[nodiscard]] const std::shared_ptr<const MenuIcon> &menuIcon() const;

protected:
	void paintEvent(QPaintEvent *e) override;

private:
	const std::shared_ptr<const MenuIcon> _icon;
	MenuIcon::PaintFn _paint;

};

not_null<Ui::Menu::ItemBase*> AddIconMenuAction(
	not_null<Ui::PopupMenu*> menu,
	const QString &text,
	Fn<void()> callback,
	std::shared_ptr<const MenuIcon> icon);
[[nodiscard]] Ui::Menu::MenuCallback::Args IconMenuArgs(
	const QString &text,
	Fn<void()> callback,
	std::shared_ptr<const MenuIcon> icon);

void AddMenuIconToButton(
	not_null<Ui::RpWidget*> button,
	int left,
	std::shared_ptr<const MenuIcon> icon);

} // namespace Tele
