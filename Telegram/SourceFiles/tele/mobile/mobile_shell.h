#pragma once

namespace Window {
class Controller;
class SessionController;
struct SeparateId;
} // namespace Window

namespace Tele::Mobile {

[[nodiscard]] int ColumnWidth(int bodyWidth);
[[nodiscard]] QRect InitialGeometry(QRect geometry);
[[nodiscard]] bool SkipAutoFocus(bool focused);
void RememberInput();
[[nodiscard]] bool RestoreInput();

bool ShowInSameWindow(
	not_null<Window::SessionController*> controller,
	const Window::SeparateId &id,
	MsgId msgId);
[[nodiscard]] Window::Controller *RedirectSeparateWindow(
	const Window::SeparateId &id,
	MsgId msgId);

} // namespace Tele::Mobile
