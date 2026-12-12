#pragma once

class PeerData;

namespace Data {
struct SavedStarGift;
} // namespace Data

namespace MTP {
class Sender;
} // namespace MTP

namespace Ui {
class RpWidget;
} // namespace Ui

namespace Tele {

struct SavedUniqueGiftsSlice {
	std::vector<Data::SavedStarGift> gifts;
	QString next;
	bool last = false;
};

struct GiftListPrefill {
	QString query;
	QString model;
	QString backdrop;
	QString symbol;
};

[[nodiscard]] mtpRequestId RequestSavedUniqueGifts(
	MTP::Sender &api,
	not_null<PeerData*> peer,
	const QString &offset,
	Fn<void(SavedUniqueGiftsSlice)> done,
	Fn<void()> fail);

void PrefillGiftListSearch(
	not_null<PeerData*> peer,
	GiftListPrefill prefill);

class GiftListSearch final {
public:
	GiftListSearch(
		not_null<Ui::RpWidget*> parent,
		not_null<PeerData*> peer,
		Fn<void()> changed);
	~GiftListSearch();

	[[nodiscard]] bool active() const;
	[[nodiscard]] int resizeGetHeight(int width);
	[[nodiscard]] std::vector<Data::SavedStarGift> found(
		int collectionId,
		bool skipSaved,
		bool skipUnsaved) const;
	[[nodiscard]] std::unique_ptr<Ui::RpWidget> createAbout(
		not_null<Ui::RpWidget*> parent,
		bool empty) const;

private:
	struct State;
	const std::unique_ptr<State> _state;

};

[[nodiscard]] std::unique_ptr<GiftListSearch> MakeGiftListSearch(
	not_null<Ui::RpWidget*> parent,
	not_null<PeerData*> peer,
	Fn<void()> changed);

} // namespace Tele
