#pragma once

class PeerListDelegate;
class PeerListRow;

namespace Data {
struct CreditsHistoryEntry;
} // namespace Data

namespace Main {
class SessionShow;
} // namespace Main

namespace Ui {
class VerticalLayout;
} // namespace Ui

namespace Tele {

struct StarsToolsList {
	not_null<Ui::VerticalLayout*> container;
	std::shared_ptr<Main::SessionShow> show;
	Fn<PeerListDelegate*()> delegate;
	Fn<const Data::CreditsHistoryEntry*(not_null<PeerListRow*>)> entry;
	Fn<bool()> requesting;
	Fn<void()> requestNext;
	rpl::producer<bool> sliceApplied;
};

void SetupStarsTools(StarsToolsList list);

} // namespace Tele
