#pragma once

namespace Window {
class SessionController;
} // namespace Window

namespace Tele {

[[nodiscard]] QString SupportAppVersion();
[[nodiscard]] QString SupportAppOs();
[[nodiscard]] QString SupportAppUrl(
	const QString &botUsername,
	const QString &url);

void OpenSupportApp(not_null<Window::SessionController*> window);

} // namespace Tele
