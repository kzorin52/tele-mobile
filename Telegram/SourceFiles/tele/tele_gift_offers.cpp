#include "tele/tele_gift_offers.h"

#include "data/data_session.h"
#include "history/history.h"
#include "history/history_item.h"
#include "history/history_item_components.h"
#include "history/view/history_view_element.h"
#include "main/main_session.h"
#include "tele/tele_ignored.h"
#include "tele/tele_options.h"

namespace Tele {
namespace {

[[nodiscard]] bool IsIncomingGiftOffer(not_null<const HistoryItem*> item) {
	return !item->out() && item->Has<HistoryServiceGiftOnchainOffer>();
}

void RefreshOfferViews(not_null<Main::Session*> session) {
	auto items = base::flat_set<not_null<HistoryItem*>>();
	EnumerateViews([&](not_null<HistoryView::Element*> view) {
		const auto item = view->data();
		if (&item->history()->session() == session
			&& IsIncomingGiftOffer(item)) {
			items.emplace(item);
		}
	});
	for (const auto &item : items) {
		session->data().requestItemViewRefresh(item);
		item->history()->updateChatListEntry();
	}
}

} // namespace

bool GiftOfferHidden(not_null<const HistoryItem*> item) {
	return (HideGiftOffers() || NoMoney()) && IsIncomingGiftOffer(item);
}

bool GiftOfferServiceHidden(not_null<const HistoryView::Element*> view) {
	return GiftOfferHidden(view->data());
}

void SetupGiftOffers(not_null<Main::Session*> session) {
	HideGiftOffersChanges(
	) | rpl::on_next([=] {
		RefreshOfferViews(session);
	}, session->lifetime());
}

} // namespace Tele
