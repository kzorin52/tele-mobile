#pragma once

namespace Dialogs {
struct BadgesState;
} // namespace Dialogs

namespace HistoryView {
enum class CornerButtonType;
} // namespace HistoryView

namespace Tele {

[[nodiscard]] bool CornerButtonHidden(HistoryView::CornerButtonType type);
[[nodiscard]] rpl::producer<> CornerButtonsHiddenChanges();
[[nodiscard]] Dialogs::BadgesState VisibleUnreadBadges(
	Dialogs::BadgesState state);

} // namespace Tele
