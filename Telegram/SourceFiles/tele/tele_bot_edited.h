#pragma once

class HistoryItem;

namespace Tele {

[[nodiscard]] bool HidesEditedMark(not_null<const HistoryItem*> item);

} // namespace Tele
