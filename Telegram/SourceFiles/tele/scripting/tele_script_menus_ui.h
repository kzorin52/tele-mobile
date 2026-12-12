#pragma once

namespace Ui {
class VerticalLayout;
} // namespace Ui

namespace Platform {
class Tray;
} // namespace Platform

namespace Window {
class SessionController;
} // namespace Window

namespace Tele::Scripting {

void AddScriptMainMenuItems(
	not_null<Ui::VerticalLayout*> menu,
	not_null<Window::SessionController*> controller,
	Fn<void()> close);

[[nodiscard]] rpl::producer<> ScriptTrayMenuChanges();
void FillScriptTrayMenu(Platform::Tray &tray);

} // namespace Tele::Scripting
