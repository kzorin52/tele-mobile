#pragma once

namespace Window {
class SessionController;
} // namespace Window

namespace Tele::Scripting {

void ShowScriptsManager(not_null<Window::SessionController*> controller);
void ShowScriptInstallFromLink(
	not_null<Window::SessionController*> controller,
	const QString &url);

} // namespace Tele::Scripting
