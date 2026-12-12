#pragma once

class PeerData;

namespace Tele {

[[nodiscard]] QString TopBarNameText(not_null<PeerData*> peer);
[[nodiscard]] rpl::producer<TextWithEntities> ProfilePhoneValue(
	rpl::producer<TextWithEntities> phone);

} // namespace Tele
