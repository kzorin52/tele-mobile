#pragma once

class HistoryItem;

namespace Ui {
class PopupMenu;
} // namespace Ui

namespace Tele {

[[nodiscard]] bool KeepsSecretMedia(not_null<const HistoryItem*> item);
[[nodiscard]] bool ForbidsCapture(not_null<const HistoryItem*> item);

void AddMarkViewedAction(not_null<Ui::PopupMenu*> menu, HistoryItem *item);

} // namespace Tele
