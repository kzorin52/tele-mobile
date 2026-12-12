#pragma once

#include "tele/tele_menu_layout.h"

namespace Ui {
class GenericBox;
} // namespace Ui

namespace Tele {

[[nodiscard]] MenuLayout EditableMenuLayout(MenuKind kind);

void MenuEditorBox(
	not_null<Ui::GenericBox*> box,
	MenuKind kind,
	int context);
void ShowMenuEditor(not_null<QWidget*> anchor, MenuKind kind, int context);

} // namespace Tele
