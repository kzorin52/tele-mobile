#pragma once

namespace Window {
class SessionController;
} // namespace Window

namespace Tele {

void ShowGiftStudio(
	not_null<Window::SessionController*> controller,
	const QString &slug = QString());

} // namespace Tele
