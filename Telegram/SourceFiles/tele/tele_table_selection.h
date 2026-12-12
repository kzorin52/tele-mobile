#pragma once

#include "iv/iv_rich_page.h"

#include <QtCore/QRect>

#include <optional>
#include <vector>

class QPainter;
class QPainterPath;

namespace Iv::Markdown {
struct LaidOutBlock;
struct PaintSelectionState;
} // namespace Iv::Markdown

namespace Tele {

struct TableCellRange {
	const Iv::Markdown::LaidOutBlock *block = nullptr;
	int tableSegmentIndex = -1;
	int rowFrom = 0;
	int rowTill = 0;
	int columnFrom = 0;
	int columnTill = 0;
};

[[nodiscard]] int TableCellRangeTable(
	const Iv::Markdown::PaintSelectionState &state);
[[nodiscard]] std::optional<TableCellRange> FindTableCellRange(
	const Iv::Markdown::PaintSelectionState &state);
[[nodiscard]] std::optional<bool> TableCellRangeContains(
	const Iv::Markdown::PaintSelectionState &state,
	int segmentIndex);
[[nodiscard]] std::optional<std::vector<Iv::RichPage::Block>> TableCellRangeBlocks(
	const Iv::RichPage &page,
	const Iv::Markdown::PaintSelectionState &state);
void PaintTableCellRange(
	QPainter &p,
	const Iv::Markdown::LaidOutBlock &block,
	const QPainterPath &shape,
	QRect clip,
	const Iv::Markdown::PaintSelectionState &state,
	const QColor &overlay);

} // namespace Tele
