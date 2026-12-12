#pragma once

class PeerData;
struct TextWithEntities;

namespace Info::PeerGifts {
struct GiftDescriptor;
struct GiftSendDetails;
} // namespace Info::PeerGifts

namespace Ui {
class GenericBox;
class VerticalLayout;
} // namespace Ui

namespace Window {
class SessionController;
} // namespace Window

namespace Tele {

struct GiftCounter;

[[nodiscard]] GiftCounter *AddGiftQuantity(
	not_null<Ui::GenericBox*> box,
	not_null<Ui::VerticalLayout*> container,
	const Info::PeerGifts::GiftDescriptor &descriptor,
	bool auction);

[[nodiscard]] rpl::producer<TextWithEntities> GiftQuantitySendLabel(
	GiftCounter *counter,
	bool self,
	rpl::producer<Info::PeerGifts::GiftSendDetails> details,
	rpl::producer<TextWithEntities> cost);

[[nodiscard]] bool SendGiftQuantity(
	GiftCounter *counter,
	not_null<Window::SessionController*> window,
	not_null<PeerData*> peer,
	const Info::PeerGifts::GiftSendDetails &details,
	Fn<void()> cancelled);

} // namespace Tele
