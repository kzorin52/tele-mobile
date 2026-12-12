#pragma once

#include "tele/tele_menu_layout.h"
#include "ui/widgets/menu/menu_add_action_callback.h"

namespace style {
struct ComposeIcons;
struct Menu;
struct MenuSeparator;
} // namespace style

namespace Dialogs {
struct EntryState;
} // namespace Dialogs

namespace SendMenu {
struct Details;
} // namespace SendMenu

namespace Ui {
class InputField;
class PopupMenu;
} // namespace Ui

namespace Ui::Menu {
class ItemBase;
class Toggle;
} // namespace Ui::Menu

namespace Tele {

class MenuIcon;

[[nodiscard]] const style::MenuSeparator &MenuSeparatorFor(
	const style::Menu &st,
	MenuSeparatorStyle style,
	bool expandedNext,
	bool top);
void FitMenuToggle(not_null<Ui::Menu::Toggle*> item);
Ui::Menu::ItemBase *TagMenuAction(
	Ui::Menu::ItemBase *action,
	const QString &key,
	const style::icon *icon = nullptr);
Ui::Menu::ItemBase *TagMenuAction(
	Ui::Menu::ItemBase *action,
	const QString &key,
	std::shared_ptr<const MenuIcon> custom);
Ui::Menu::ItemBase *TagMenuSubmenu(
	Ui::Menu::ItemBase *action,
	const QString &key,
	Fn<void(not_null<Ui::PopupMenu*>)> fill);
void TagLastMenuAction(not_null<Ui::PopupMenu*> menu, const QString &key);

struct MenuApplyArgs {
	MenuKind kind = MenuKind::Message;
	int context = -1;
	const style::ComposeIcons *icons = nullptr;
};
void ApplyMenuLayout(not_null<Ui::PopupMenu*> menu, MenuApplyArgs args);

class MenuScope final {
public:
	MenuScope(
		const Dialogs::EntryState &request,
		const Ui::Menu::MenuCallback &callback);

	[[nodiscard]] const Ui::Menu::MenuCallback &callback() const;
	void apply() const;

private:
	struct State;

	std::shared_ptr<State> _state;
	Ui::Menu::MenuCallback _callback;

};

void ApplyFolderMenuLayout(not_null<Ui::PopupMenu*> menu, int32 filterId);
void ApplySendMenuLayout(
	not_null<Ui::PopupMenu*> menu,
	const SendMenu::Details &details,
	const style::ComposeIcons &icons);
void SetupFieldMenuLayout(not_null<Ui::InputField*> field);
[[nodiscard]] bool MenuLayoutHides(MenuKind kind, const QString &key);

} // namespace Tele
