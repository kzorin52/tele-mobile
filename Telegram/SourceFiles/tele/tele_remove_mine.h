#pragma once

namespace Data {
class Thread;
} // namespace Data

namespace MTP {
class Error;
} // namespace MTP

namespace Ui::Menu {
struct MenuCallback;
} // namespace Ui::Menu

namespace Window {
class SessionController;
} // namespace Window

namespace Tele {

using DeleteTracker = Fn<void(const MTP::Error *error)>;

void AddRemoveMyMessagesAction(
	not_null<Window::SessionController*> controller,
	Data::Thread *thread,
	const Ui::Menu::MenuCallback &addAction);

[[nodiscard]] DeleteTracker TakeDeleteTracker();

} // namespace Tele
