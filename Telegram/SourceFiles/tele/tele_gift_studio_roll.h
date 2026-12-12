#pragma once

#include "tele/tele_gift_studio_store.h"

namespace Ui {
class VerticalLayout;
} // namespace Ui

namespace Window {
class SessionController;
} // namespace Window

namespace Tele::GiftStudio {

struct RollArgs {
	not_null<Window::SessionController*> controller;
	Fn<QString()> collection;
	Fn<void(Combo)> open;
	int width = 0;
};

[[nodiscard]] Fn<void()> SetupRoll(
	not_null<Ui::VerticalLayout*> container,
	RollArgs &&args);

} // namespace Tele::GiftStudio
