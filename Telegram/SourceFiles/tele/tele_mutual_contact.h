#pragma once

class PeerData;

namespace Tele {

[[nodiscard]] rpl::producer<TextWithEntities> MutualContactTextValue(
	not_null<PeerData*> peer);

} // namespace Tele
