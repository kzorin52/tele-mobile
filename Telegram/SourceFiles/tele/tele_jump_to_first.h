#pragma once

namespace Data {
class Thread;
} // namespace Data

namespace Ui::Menu {
struct MenuCallback;
} // namespace Ui::Menu

namespace Window {
class SessionController;
} // namespace Window

namespace Tele {

void AddJumpToFirstAction(
	not_null<Window::SessionController*> controller,
	Data::Thread *thread,
	const Ui::Menu::MenuCallback &addAction);

} // namespace Tele
