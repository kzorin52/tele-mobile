#pragma once

#include "ui/text/text.h"

class DocumentData;
class HistoryItem;
class PeerData;
class QPainter;

namespace Api {
struct MessageToSend;
struct SendOptions;
} // namespace Api

namespace ChatHelpers {
class Show;
} // namespace ChatHelpers

namespace Data {
class Media;
} // namespace Data

namespace HistoryView {
class Element;
struct SelectedQuote;
struct TextState;
struct StateRequest;
struct ItemPreview;
struct ToPreviewOptions;
enum class PointState : char;
} // namespace HistoryView

namespace SendMenu {
struct Details;
} // namespace SendMenu

namespace Ui {
class GenericBox;
class InputField;
class PopupMenu;
struct ChatPaintContext;
struct PreparedList;
} // namespace Ui

namespace style {
struct ComposeIcons;
} // namespace style

namespace Tele {

class StickerCaption final {
public:
	explicit StickerCaption(not_null<HistoryView::Element*> view);

	void invalidate();
	void refresh();

	[[nodiscard]] int optimalWidth() const;
	[[nodiscard]] int heightFor(int width) const;
	[[nodiscard]] QSize resize(QSize body);
	[[nodiscard]] int bodyHeight(int full) const;
	[[nodiscard]] bool covers(QPoint point) const;

	void draw(QPainter &p, const Ui::ChatPaintContext &context) const;
	[[nodiscard]] HistoryView::PointState pointState(QPoint point) const;
	[[nodiscard]] HistoryView::TextState textState(
		QPoint point,
		const HistoryView::StateRequest &request) const;

	[[nodiscard]] TextForMimeData selectedText(
		TextSelection selection) const;
	[[nodiscard]] HistoryView::SelectedQuote selectedQuote(
		TextSelection selection) const;
	[[nodiscard]] TextSelection selectionFromQuote(
		const HistoryView::SelectedQuote &quote) const;
	[[nodiscard]] TextSelection adjustSelection(
		TextSelection selection,
		TextSelectType type) const;
	[[nodiscard]] uint16 length() const;

private:
	[[nodiscard]] QRect bubble() const;
	[[nodiscard]] QPoint textPosition() const;

	const not_null<HistoryView::Element*> _view;
	Ui::Text::String _text;
	int _outer = 0;
	int _top = 0;
	int _textWidth = 0;
	int _blockHeight = 0;
	bool _dirty = true;

};

void RefreshStickerCaption(
	std::unique_ptr<StickerCaption> &caption,
	not_null<HistoryView::Element*> view,
	bool beside,
	int &maxWidth,
	int &minHeight);
[[nodiscard]] QSize ResizeStickerCaption(
	StickerCaption *caption,
	QSize body);

[[nodiscard]] TextWithEntities StickerCaptionText(
	not_null<const HistoryItem*> item);
[[nodiscard]] HistoryView::ItemPreview StickerPreview(
	not_null<const Data::Media*> media,
	const HistoryView::ToPreviewOptions &options);
[[nodiscard]] bool StickerCaptionEditable(
	not_null<const DocumentData*> document);

enum class StickerCaptionTake {
	None,
	Taken,
	TooLong,
};
[[nodiscard]] bool StickerCaptionTooLong(
	not_null<Ui::InputField*> field,
	const std::shared_ptr<ChatHelpers::Show> &show);
[[nodiscard]] StickerCaptionTake TakeStickerCaption(
	Api::MessageToSend &message,
	not_null<DocumentData*> document,
	Ui::InputField *field,
	bool editing,
	const std::shared_ptr<ChatHelpers::Show> &show);

void AddStickerCaptionAction(
	not_null<Ui::PopupMenu*> menu,
	const SendMenu::Details &details,
	const style::ComposeIcons &icons,
	Fn<void()> callback);
void SendStickerWithCaptionBox(
	not_null<Ui::GenericBox*> box,
	not_null<DocumentData*> document,
	not_null<PeerData*> peer,
	const SendMenu::Details &details,
	TextWithTags initialText,
	Fn<void(Api::SendOptions, TextWithTags, Ui::PreparedList&&)> done,
	Fn<void(TextWithTags)> cancelled);

} // namespace Tele
