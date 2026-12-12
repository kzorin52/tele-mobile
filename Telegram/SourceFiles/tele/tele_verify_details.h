#pragma once

class PeerData;

namespace Ui {
class RpWidget;
class FlatLabel;
} // namespace Ui

namespace Info::Profile {
class Badge;
} // namespace Info::Profile

namespace Tele {

void SetupVerifyTooltip(
	not_null<Ui::RpWidget*> parent,
	not_null<Info::Profile::Badge*> badge,
	not_null<PeerData*> peer,
	rpl::producer<float64> opacity);

[[nodiscard]] Fn<void(not_null<Ui::FlatLabel*>)> VerifyDescriptionSetup(
	not_null<PeerData*> peer);

} // namespace Tele
