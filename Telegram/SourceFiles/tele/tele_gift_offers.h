#pragma once

class HistoryItem;

namespace HistoryView {
class Element;
} // namespace HistoryView

namespace Main {
class Session;
} // namespace Main

namespace Tele {

[[nodiscard]] bool GiftOfferHidden(not_null<const HistoryItem*> item);
[[nodiscard]] bool GiftOfferServiceHidden(
	not_null<const HistoryView::Element*> view);
void SetupGiftOffers(not_null<Main::Session*> session);

} // namespace Tele
