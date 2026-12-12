#pragma once

#include "data/data_msg_id.h"
#include "iv/iv_rich_page.h"
#include "iv/markdown/iv_markdown_prepare.h"

class History;
class HistoryItem;
struct HistoryMessageReply;
class QMimeData;

namespace HistoryView {
class Element;
class ListWidget;
struct ContextMenuRequest;
struct MessageSelection;
struct SelectedQuote;
} // namespace HistoryView

namespace Ui {
class InputField;
} // namespace Ui

namespace Tele {

struct QuoteRequest {
	Iv::RichPageBlocksSlice slice;
	TextWithEntities text;

	[[nodiscard]] bool empty() const {
		return slice.empty() && text.empty();
	}
};

struct RichQuoteCompose {
	Fn<void(std::shared_ptr<QMimeData>)> rich;
	not_null<Ui::InputField*> field;
};

struct MultiQuoteCompose {
	FullReplyTo current;
	bool editing = false;
	bool editorOpen = false;
	Fn<void(std::shared_ptr<QMimeData>)> rich;
	not_null<Ui::InputField*> field;
};

struct PromotedReplyQuote {
	std::shared_ptr<const Iv::RichQuote> quote;
	int textPrefix = 0;
	bool richBlock = false;
	std::shared_ptr<const Iv::RichPage> preview;
	std::shared_ptr<const Iv::RichPage> sourcePage;
	std::vector<Iv::Markdown::PreparedEditBlockPath> sourcePaths;
};

[[nodiscard]] PromotedReplyQuote PromoteReplyQuote(
	not_null<const HistoryItem*> item,
	not_null<const HistoryMessageReply*> reply);

[[nodiscard]] QuoteRequest TakeRichQuote(
	HistoryView::SelectedQuote &quote,
	HistoryView::Element *view,
	const HistoryView::MessageSelection &selection);
[[nodiscard]] QuoteRequest TakeRichQuote(
	HistoryView::SelectedQuote &quote,
	not_null<HistoryView::ListWidget*> list,
	const HistoryView::ContextMenuRequest &request);
void RequestRichQuote(FullMsgId itemId, QuoteRequest request);
void ApplyRichQuote(
	not_null<History*> history,
	const FullReplyTo &replyTo,
	bool editing,
	RichQuoteCompose compose);
[[nodiscard]] bool AppendQuote(
	not_null<History*> history,
	const FullReplyTo &replyTo,
	MultiQuoteCompose compose);

} // namespace Tele
