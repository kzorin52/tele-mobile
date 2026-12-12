#pragma once

class HistoryItem;

namespace Tele {

[[nodiscard]] bool ForwardSeparately(
	not_null<HistoryItem*> previous,
	not_null<HistoryItem*> item);

} // namespace Tele
