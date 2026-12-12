#pragma once

class History;
class HistoryItem;

namespace Ui {
class PopupMenu;
} // namespace Ui

namespace Tele {

void MarkGhostScheduled(not_null<History*> history, TimeId date);
void AddGhostPendingActions(
	not_null<Ui::PopupMenu*> menu,
	HistoryItem *item);

} // namespace Tele
