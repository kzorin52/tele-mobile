#pragma once

#include "tele/tele_gift_grid_import.h"
#include "tele/tele_gift_studio_store.h"

namespace Window {
class SessionController;
} // namespace Window

namespace Tele {

void ShowGiftGrid(
	not_null<Window::SessionController*> controller,
	Fn<std::optional<GiftStudio::Combo>()> studio);
void ShowGiftGridFrom(
	not_null<Window::SessionController*> controller,
	GiftGrid::Source source);

} // namespace Tele
