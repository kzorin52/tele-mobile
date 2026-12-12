#pragma once

class HistoryItem;

namespace Window {
class SessionController;
} // namespace Window

namespace Tele::Secret {

void ShowHoldViewer(
	not_null<Window::SessionController*> controller,
	not_null<HistoryItem*> item);

} // namespace Tele::Secret
