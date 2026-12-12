#pragma once

class DocumentData;

namespace Data {
class StickersSet;
enum class StickersType : uchar;
} // namespace Data

namespace Main {
class Session;
} // namespace Main

namespace Ui {
class RpWidget;
class TabbedSearch;
class PopupMenu;
class VerticalLayout;
} // namespace Ui

namespace style {
struct EmojiPan;
} // namespace style

namespace ChatHelpers {
class Show;
} // namespace ChatHelpers

namespace Window {
class SessionController;
} // namespace Window

namespace Tele {

enum class StickerFormat : uchar {
	All,
	Static,
	Animated,
	Video,
	Mixed,
	Unknown,
};

enum class StickerSetSort : uchar {
	Upstream,
	Format,
	Name,
	Count,
};

struct StickerSetView {
	StickerFormat filter = StickerFormat::All;
	StickerSetSort sort = StickerSetSort::Upstream;

	[[nodiscard]] bool active() const {
		return (filter != StickerFormat::All)
			|| (sort != StickerSetSort::Upstream);
	}

	friend inline bool operator==(
		const StickerSetView &,
		const StickerSetView &) = default;
};

[[nodiscard]] StickerFormat DocumentFormat(
	not_null<DocumentData*> document);
[[nodiscard]] StickerFormat SetFormat(not_null<Data::StickersSet*> set);
[[nodiscard]] StickerFormat SearchSetFormat(
	not_null<Data::StickersSet*> set);
[[nodiscard]] bool FormatMatches(StickerFormat filter, StickerFormat format);
[[nodiscard]] bool SetSortedBefore(
	StickerSetSort sort,
	not_null<Data::StickersSet*> a,
	int aCount,
	not_null<Data::StickersSet*> b,
	int bCount);

struct StickerSetsBarDescriptor {
	not_null<Ui::RpWidget*> parent;
	std::shared_ptr<ChatHelpers::Show> show;
	bool emoji = false;
	Fn<void(StickerSetView)> changed;
	Fn<int()> shownCount;
	Fn<void()> removeShown;
};
[[nodiscard]] Ui::RpWidget *CreateStickerSetsBar(
	StickerSetsBarDescriptor &&descriptor);

void ArchiveStickerSets(
	not_null<Main::Session*> session,
	Data::StickersType type,
	const QList<uint64> &ids,
	Fn<void()> done);

class SearchFormatButton;
[[nodiscard]] SearchFormatButton *AddSearchFormatButton(
	not_null<Ui::RpWidget*> parent,
	not_null<Ui::TabbedSearch*> search,
	const style::EmojiPan &st,
	Fn<void()> changed);
void SetSearchFormatReserved(SearchFormatButton *button, int reserved);
[[nodiscard]] StickerFormat SearchFormat(const SearchFormatButton *button);

void AddEmojiSetsButton(
	not_null<Ui::VerticalLayout*> container,
	not_null<Window::SessionController*> controller);
void AddEmojiSetsAction(
	not_null<Ui::PopupMenu*> menu,
	std::shared_ptr<ChatHelpers::Show> show);

} // namespace Tele
