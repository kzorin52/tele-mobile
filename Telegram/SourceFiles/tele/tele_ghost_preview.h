#pragma once

namespace Ui {
class RpWidget;
} // namespace Ui

namespace Window {
class SessionController;
} // namespace Window

namespace Tele {

[[nodiscard]] object_ptr<Ui::RpWidget> CreateGhostPreview(
	not_null<QWidget*> parent,
	not_null<Window::SessionController*> controller);

} // namespace Tele
