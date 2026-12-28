#pragma once

class HistoryItem;

namespace Ui {
class PopupMenu;
} // namespace Ui

namespace Tele {

[[nodiscard]] bool CanSendTextAgain(not_null<HistoryItem*> item);
void PaintFailedIcon(
	QPainter &p,
	const style::icon &clock,
	QPoint position,
	QPoint offset,
	int outerWidth);
void AddRetryFailedActions(
	not_null<Ui::PopupMenu*> menu,
	HistoryItem *item);

} // namespace Tele
