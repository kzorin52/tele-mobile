#pragma once

namespace style {
struct DialogRow;
} // namespace style

namespace Dialogs {
class Entry;
} // namespace Dialogs

namespace Tele {

[[nodiscard]] const style::DialogRow *CompactListRowSt(
	not_null<const Dialogs::Entry*> entry);
[[nodiscard]] bool CompactListRow(const style::DialogRow &st);
[[nodiscard]] int ListRowNameLeft(const style::DialogRow &st);
[[nodiscard]] int ListRowMinHeight(int height);
[[nodiscard]] QRect ListRowCornerRect(QRect rect);
void PaintCompactDraft(
	QPainter &p,
	QRect &rectForName,
	bool active,
	bool selected);

} // namespace Tele
