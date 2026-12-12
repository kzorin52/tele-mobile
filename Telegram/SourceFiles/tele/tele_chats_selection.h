#pragma once

namespace Dialogs {
class IndexedList;
class Row;
} // namespace Dialogs

namespace Ui {
class RpWidget;
} // namespace Ui

namespace Window {
class SessionController;
} // namespace Window

namespace Tele {

void SetupChatsSelection(
	not_null<Window::SessionController*> controller,
	not_null<Ui::RpWidget*> list,
	not_null<Ui::RpWidget*> area);
[[nodiscard]] bool ChatsSelectionClick(
	not_null<Ui::RpWidget*> list,
	not_null<Dialogs::IndexedList*> rows,
	Dialogs::Row *row,
	Qt::MouseButton button,
	Qt::KeyboardModifiers modifiers);
[[nodiscard]] bool ChatsSelectionActive(
	not_null<Ui::RpWidget*> list,
	not_null<Dialogs::Row*> row,
	bool active);
void ClearChatsSelection(not_null<Ui::RpWidget*> list);

} // namespace Tele
