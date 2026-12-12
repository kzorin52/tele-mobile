#pragma once

class PeerData;

namespace Tele {

[[nodiscard]] int OnlinesCount(not_null<PeerData*> peer);
[[nodiscard]] rpl::producer<> OnlinesChanges(not_null<PeerData*> peer);

} // namespace Tele
