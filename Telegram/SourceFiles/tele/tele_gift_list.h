#pragma once

namespace Data {
struct GiftCollection;
struct SavedStarGift;
class SavedStarGiftId;
} // namespace Data

namespace Info::PeerGifts {
struct GiftDescriptor;
} // namespace Info::PeerGifts

namespace Ui {
class RpWidget;
class ScrollArea;
} // namespace Ui

namespace Ui::Menu {
struct MenuCallback;
} // namespace Ui::Menu

namespace Window {
class SessionController;
} // namespace Window

namespace Tele {

[[nodiscard]] bool PaintGiftButton(
	QPainter &p,
	not_null<QWidget*> button,
	QRect inner,
	const Info::PeerGifts::GiftDescriptor &descriptor,
	Fn<void(QPainter&)> paint);
[[nodiscard]] float64 HiddenGiftOpacity();
void PaintHiddenGiftBadge(QPainter &p, QRect inner, int scale);

void SetupGiftSelection(
	not_null<Ui::RpWidget*> list,
	Ui::ScrollArea *scroll,
	not_null<Window::SessionController*> window,
	not_null<PeerData*> peer,
	Fn<void()> refresh,
	Fn<std::vector<Data::GiftCollection>()> collections,
	Fn<void(int)> collectionChanged,
	Fn<const Data::SavedStarGift*(const Data::SavedStarGiftId&)> lookup);
void FillGiftSelectionMenu(
	not_null<Ui::RpWidget*> list,
	const Ui::Menu::MenuCallback &addAction);
[[nodiscard]] bool GiftSelectionActive(not_null<Ui::RpWidget*> list);
[[nodiscard]] bool GiftSelectionToggle(
	not_null<Ui::RpWidget*> list,
	const Data::SavedStarGift &gift);
[[nodiscard]] bool GiftSelectionDragBegin(
	not_null<Ui::RpWidget*> list,
	const Data::SavedStarGift &anchor);
void GiftSelectionDragUpdate(
	not_null<Ui::RpWidget*> list,
	int from,
	int till,
	Fn<const Data::SavedStarGift&(int)> giftAt);
void GiftSelectionDragEnd(not_null<Ui::RpWidget*> list);
void GiftSelectionRefresh(not_null<Ui::RpWidget*> list);
void GiftSelectionApply(
	not_null<Ui::RpWidget*> list,
	not_null<QWidget*> button,
	const Data::SavedStarGiftId &id);
[[nodiscard]] int GiftSelectionBottomSkip(not_null<Ui::RpWidget*> list);

} // namespace Tele
