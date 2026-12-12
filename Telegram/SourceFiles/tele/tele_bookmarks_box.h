#pragma once

namespace Data {
class Thread;
} // namespace Data

namespace Ui {
class GenericBox;
} // namespace Ui

namespace Window {
class SessionController;
} // namespace Window

namespace Tele {

void BookmarksBox(
	not_null<Ui::GenericBox*> box,
	not_null<Window::SessionController*> controller,
	not_null<Data::Thread*> thread);

} // namespace Tele
