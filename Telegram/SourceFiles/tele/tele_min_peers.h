#pragma once

class ChannelData;
class HistoryItem;
class PeerData;
class UserData;

namespace Tele {

void RememberMinPeers(not_null<HistoryItem*> item);
[[nodiscard]] MTPInputUser FullInputUser(not_null<UserData*> user);
[[nodiscard]] MTPInputChannel FullInputChannel(not_null<ChannelData*> channel);
[[nodiscard]] bool ResolveMinPeerFirst(
	not_null<PeerData*> peer,
	Fn<void()> retry);
[[nodiscard]] bool ResolveMinPeerAfterFail(
	not_null<PeerData*> peer,
	Fn<void()> retry);

} // namespace Tele
