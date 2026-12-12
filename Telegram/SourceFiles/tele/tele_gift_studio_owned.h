#pragma once

namespace Main {
class Session;
} // namespace Main

namespace Window {
class SessionController;
} // namespace Window

namespace Tele::GiftStudio {

struct OwnedQuery {
	QString collection;
	QString model;
	QString backdrop;
	QString symbol;
};

struct OwnedCounts {
	bool ready = false;
	int collection = 0;
	int model = 0;
	int backdrop = 0;
	int symbol = 0;
	int exact = 0;
};

[[nodiscard]] rpl::producer<OwnedCounts> OwnedGiftCounts(
	not_null<Main::Session*> session,
	rpl::producer<OwnedQuery> query);

void RefreshOwnedGifts(not_null<Main::Session*> session);

void ShowOwnedGifts(
	not_null<Window::SessionController*> controller,
	const OwnedQuery &query);

} // namespace Tele::GiftStudio
