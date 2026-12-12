#pragma once

class HistoryItem;

namespace HistoryView {
class Element;
struct HistoryMessageRichPage;
} // namespace HistoryView

namespace Iv {
struct RichPage;
} // namespace Iv

namespace Iv::Markdown {
struct PreparedBlock;
} // namespace Iv::Markdown

namespace Ui {
class GenericBox;
} // namespace Ui

namespace Tele {

enum class RichButton {
	None,
	More,
	Less,
};

[[nodiscard]] std::shared_ptr<const Iv::RichPage> RichPageToShow(
	not_null<HistoryItem*> item,
	std::shared_ptr<const Iv::RichPage> page);
void CutRichBlocks(
	not_null<HistoryView::Element*> view,
	not_null<HistoryView::HistoryMessageRichPage*> rich,
	std::vector<Iv::Markdown::PreparedBlock> &blocks);
void LoadFullRichPage(
	not_null<const HistoryView::Element*> view,
	not_null<const HistoryView::HistoryMessageRichPage*> rich);
[[nodiscard]] RichButton RichViewButton(
	not_null<HistoryItem*> item,
	const HistoryView::HistoryMessageRichPage *rich);
[[nodiscard]] bool HandleRichShowMore(not_null<HistoryItem*> item);

[[nodiscard]] QString RichMessageLengthLabel(const QString &value);
void RichMessageLengthBox(not_null<Ui::GenericBox*> box);

} // namespace Tele
