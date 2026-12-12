#pragma once

class ChannelData;
class PeerData;

namespace Api {
struct PeerSearchResult;
} // namespace Api

namespace HistoryView {
class Element;
} // namespace HistoryView

namespace Main {
class Session;
} // namespace Main

namespace Window {
class SectionMemento;
} // namespace Window

namespace Tele {

[[nodiscard]] bool CommunityCollapsed(not_null<const ChannelData*> channel);
[[nodiscard]] ChannelId LinkedCommunityId(not_null<PeerData*> peer);
[[nodiscard]] std::vector<not_null<PeerData*>> WithoutCommunities(
	std::vector<not_null<PeerData*>> list);
void StripCommunities(Api::PeerSearchResult &result);
[[nodiscard]] bool BlocksCommunitySection(
	not_null<Window::SectionMemento*> memento);
[[nodiscard]] bool CommunityServiceHidden(
	not_null<const HistoryView::Element*> view);
void SetupCommunities(not_null<Main::Session*> session);

} // namespace Tele
