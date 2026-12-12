#pragma once

namespace Data {
class Forum;
} // namespace Data

namespace Dialogs {
class Entry;
class Key;
} // namespace Dialogs

namespace Main {
class Session;
} // namespace Main

namespace MTP {
class Error;
} // namespace MTP

namespace Window {
class SessionController;
} // namespace Window

namespace Tele {

void SetupLocalPins(not_null<Main::Session*> session);
[[nodiscard]] bool ToggleLocalPin(
	not_null<Window::SessionController*> controller,
	not_null<Dialogs::Entry*> entry,
	FilterId filterId,
	Fn<void()> onToggled);
[[nodiscard]] Fn<void(const MTP::Error&)> LocalPinFallback(
	not_null<Dialogs::Entry*> entry);
[[nodiscard]] bool ReorderLocalPins(
	FilterId filterId,
	Dialogs::Key key1,
	Dialogs::Key key2);
[[nodiscard]] bool ReorderLocalTopicPins(
	not_null<Data::Forum*> forum,
	const QVector<MTPint> &ids);
[[nodiscard]] bool KeepPinnedOrderLocal(not_null<Main::Session*> session);
[[nodiscard]] int PinnedSortIndex(
	not_null<const Dialogs::Entry*> entry,
	FilterId filterId,
	int index);
[[nodiscard]] std::vector<PeerId> LocalPinnedChats(
	not_null<Main::Session*> session,
	FilterId filterId);
[[nodiscard]] bool SetLocalPin(
	not_null<Dialogs::Entry*> entry,
	FilterId filterId,
	bool pinned);

class LocalPinPaint final {
public:
	LocalPinPaint(not_null<Dialogs::Entry*> entry, FilterId filterId);
	LocalPinPaint(const LocalPinPaint &) = delete;
	LocalPinPaint &operator=(const LocalPinPaint &) = delete;
	~LocalPinPaint();

private:
	bool _was = false;

};

void PaintPinnedIcon(
	QPainter &p,
	const style::icon &icon,
	int x,
	int y,
	int outerWidth);

} // namespace Tele
