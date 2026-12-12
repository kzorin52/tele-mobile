#pragma once

namespace Window {
class SessionController;
} // namespace Window

namespace Tele {

[[nodiscard]] bool RefuseMoney(
	not_null<Window::SessionController*> controller);

} // namespace Tele
