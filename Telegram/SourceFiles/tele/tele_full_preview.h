#pragma once

class QContextMenuEvent;

namespace Data {
class Thread;
} // namespace Data

namespace HistoryView {
class ListWidget;
} // namespace HistoryView

namespace Window {
class SessionController;
} // namespace Window

namespace Tele {

[[nodiscard]] bool ShowFullChatPreview(
	not_null<Window::SessionController*> controller,
	Data::Thread *thread,
	Fn<void(bool shown)> callback);
[[nodiscard]] bool FullPreviewMenu(
	not_null<HistoryView::ListWidget*> list,
	not_null<QContextMenuEvent*> e);

} // namespace Tele
