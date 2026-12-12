#pragma once

namespace Ui {
class GenericBox;
} // namespace Ui

namespace Window {
class SessionController;
} // namespace Window

namespace Tele {

void ReactionMenuBox(
	not_null<Ui::GenericBox*> box,
	not_null<Window::SessionController*> controller);
[[nodiscard]] rpl::producer<QString> ReactionMenuLabelValue();

} // namespace Tele
