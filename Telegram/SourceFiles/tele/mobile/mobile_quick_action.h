#pragma once

#include "base/platform/base_platform_info.h"
#include "history/view/history_view_quick_action.h"

namespace Tele::Mobile {

inline constexpr auto kStoredChosenReply = qint32(3);

[[nodiscard]] inline qint32 StoredQuickAction(
		HistoryView::DoubleClickQuickAction action) {
	using Action = HistoryView::DoubleClickQuickAction;
	return (Platform::IsMobile() && action == Action::Reply)
		? kStoredChosenReply
		: static_cast<qint32>(action);
}

[[nodiscard]] inline qint32 QuickActionFromStored(qint32 stored) {
	using Action = HistoryView::DoubleClickQuickAction;
	if constexpr (Platform::IsMobile()) {
		if (stored == kStoredChosenReply) {
			return static_cast<qint32>(Action::Reply);
		} else if (stored == static_cast<qint32>(Action::Reply)) {
			return static_cast<qint32>(Action::React);
		}
	}
	return stored;
}

} // namespace Tele::Mobile
