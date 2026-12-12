#pragma once

#include "tele/tele_gift_grid_cell.h"

namespace ChatHelpers {
class Show;
} // namespace ChatHelpers

namespace Info::PeerGifts {
struct Descriptor;
} // namespace Info::PeerGifts

namespace Ui::Menu {
struct MenuCallback;
} // namespace Ui::Menu

namespace Window {
class SessionController;
} // namespace Window

namespace Tele::GiftGrid {

struct Source {
	not_null<PeerData*> peer;
	int collectionId = 0;
	bool sortByValue = false;
	bool skipUnlimited = false;
	bool skipLimited = false;
	bool skipUpgradable = false;
	bool skipUnique = false;
	bool skipSaved = false;
	bool skipUnsaved = false;
};

struct ImportResult {
	std::vector<Cell> cells;
	bool failed = false;
	bool capped = false;
	bool stopped = false;
};

void ImportGifts(
	std::shared_ptr<ChatHelpers::Show> show,
	Source source,
	int limit,
	Fn<void(ImportResult)> done);
void ChooseImportSource(
	not_null<Window::SessionController*> controller,
	Fn<void(Source)> chosen);

} // namespace Tele::GiftGrid

namespace Tele {

void AddOpenInGiftGrid(
	const Ui::Menu::MenuCallback &addAction,
	not_null<Window::SessionController*> window,
	not_null<PeerData*> peer,
	const Info::PeerGifts::Descriptor &descriptor);
void AddCollectionToGiftGrid(
	const Ui::Menu::MenuCallback &addAction,
	not_null<Window::SessionController*> window,
	not_null<PeerData*> peer,
	int collectionId);

} // namespace Tele
