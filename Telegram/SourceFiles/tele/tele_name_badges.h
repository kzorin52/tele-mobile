#pragma once

class PeerData;
class ChannelData;

namespace Ui {
class RpWidget;
class FlatLabel;
} // namespace Ui

namespace Window {
class SessionController;
} // namespace Window

namespace Tele {

[[nodiscard]] Fn<void(int left, int top, int available)> SetupNameBadges(
	not_null<Ui::RpWidget*> name,
	not_null<PeerData*> peer,
	not_null<Window::SessionController*> window);
void SetupLabelBadges(
	not_null<Ui::RpWidget*> parent,
	not_null<Ui::FlatLabel*> label,
	rpl::producer<ChannelData*> channel,
	not_null<Window::SessionController*> window);

} // namespace Tele
