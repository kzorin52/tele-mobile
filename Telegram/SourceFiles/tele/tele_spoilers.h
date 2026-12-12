#pragma once

class HistoryItem;

namespace Data {
class Media;
} // namespace Data

namespace HistoryView {
class Element;
class Media;
struct MediaSpoiler;
struct ToPreviewOptions;
} // namespace HistoryView

namespace Ui::Text {
class String;
} // namespace Ui::Text

namespace Tele {

void InvalidateAllPreviews();
void RevealTextSpoilers(Ui::Text::String &text);
void RevealElementSpoilers(
	not_null<HistoryView::Element*> view,
	Ui::Text::String &text);
void RevealMediaSpoiler(
	not_null<HistoryView::Media*> media,
	not_null<HistoryItem*> item,
	not_null<HistoryView::MediaSpoiler*> spoiler);
void RevealPreviewSpoilers(
	not_null<const HistoryItem*> item,
	Ui::Text::String &text);
[[nodiscard]] bool RevealPreviewSpoiler(
	not_null<const Data::Media*> media,
	const HistoryView::ToPreviewOptions &options);

} // namespace Tele
