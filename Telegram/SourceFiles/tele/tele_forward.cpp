#include "tele/tele_forward.h"

#include "history/history_item.h"
#include "tele/tele_options.h"

namespace Tele {

bool ForwardSeparately(
		not_null<HistoryItem*> previous,
		not_null<HistoryItem*> item) {
	if (!ForwardOneByOne()) {
		return false;
	}
	const auto group = item->groupId();
	return !group || (previous->groupId() != group);
}

} // namespace Tele
