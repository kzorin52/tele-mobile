#include "tele/tele_corner_buttons.h"

#include "dialogs/dialogs_common.h"
#include "history/view/history_view_corner_buttons.h"
#include "tele/tele_options.h"

namespace Tele {

bool CornerButtonHidden(HistoryView::CornerButtonType type) {
	using Type = HistoryView::CornerButtonType;
	switch (type) {
	case Type::Mentions: return HideMentionsButton();
	case Type::Reactions: return HideReactionsButton();
	default: return false;
	}
}

rpl::producer<> CornerButtonsHiddenChanges() {
	return rpl::merge(
		HideMentionsButtonChanges(),
		HideReactionsButtonChanges());
}

Dialogs::BadgesState VisibleUnreadBadges(Dialogs::BadgesState state) {
	if (HideMentionsButton()) {
		state.mention = false;
	}
	if (HideReactionsButton()) {
		state.reaction = false;
	}
	return state;
}

} // namespace Tele
