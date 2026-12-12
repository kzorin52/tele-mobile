#pragma once

struct TextWithEntities;

namespace HistoryView {
class Element;
} // namespace HistoryView

namespace Iv::Markdown {
struct LaidOutBlock;
struct PreparedBlock;
} // namespace Iv::Markdown

namespace style {
struct Markdown;
struct TextStyle;
} // namespace style

namespace Ui::Text {
class String;
} // namespace Ui::Text

namespace Tele {

[[nodiscard]] const style::TextStyle &CodeLinesTextStyle(
	not_null<HistoryView::Element*> view,
	const TextWithEntities &text);
void PaintCodeLineNumbers(
	QPainter &p,
	not_null<const HistoryView::Element*> view,
	const Ui::Text::String &text,
	QPoint position,
	int width,
	const QColor &color);

[[nodiscard]] QString CodeLinesInfo(int start, int total);
[[nodiscard]] QString TakeCodeLines(QString info, int *start, int *total);
[[nodiscard]] QMargins RichCodeLinesPadding(
	const Iv::Markdown::PreparedBlock &block,
	const style::TextStyle &st);
[[nodiscard]] QMargins RichCodeLinesPadding(
	const Iv::Markdown::LaidOutBlock &block,
	const style::TextStyle &st);
void TrackRichCodeLines(not_null<HistoryView::Element*> view);
void PaintRichCodeLineNumbers(
	QPainter &p,
	const Iv::Markdown::LaidOutBlock &block,
	const style::Markdown &st,
	QRect clip,
	const QColor &color);

} // namespace Tele
