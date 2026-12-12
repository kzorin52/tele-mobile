#pragma once

namespace Window {
class SessionController;
} // namespace Window

namespace Tele::Scripting {

bool OpenScriptInstallLink(
	not_null<Window::SessionController*> controller,
	const QString &url);

} // namespace Tele::Scripting
