#pragma once

#include "data/data_msg_id.h"

class HistoryItem;

namespace HistoryView {
class Element;
class ListWidget;
struct ContextMenuRequest;
} // namespace HistoryView

namespace Ui {
class PopupMenu;
} // namespace Ui

namespace Window {
class SessionController;
} // namespace Window

namespace Tele {

enum class ShotPart : uint16 {
	Names = (1 << 0),
	Userpics = (1 << 1),
	Replies = (1 << 2),
	Forwards = (1 << 3),
	Previews = (1 << 4),
	Buttons = (1 << 5),
	Reactions = (1 << 6),
	Info = (1 << 7),
};

[[nodiscard]] bool ShotHides(
	not_null<const HistoryView::Element*> view,
	ShotPart part);
[[nodiscard]] bool ShotHidesInlineButtons();
[[nodiscard]] bool ShotShowsIncoming(
	not_null<const HistoryView::Element*> view);

void AddShotAction(
	not_null<Ui::PopupMenu*> menu,
	not_null<Window::SessionController*> controller,
	std::vector<FullMsgId> selected,
	HistoryItem *item,
	int chatWidth,
	Fn<void()> clearSelection);
void AddShotAction(
	not_null<Ui::PopupMenu*> menu,
	not_null<HistoryView::ListWidget*> list,
	const HistoryView::ContextMenuRequest &request);

} // namespace Tele
