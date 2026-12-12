#pragma once

class HistoryItem;
struct TextWithEntities;

namespace Ui {
class PopupMenu;
} // namespace Ui

namespace Tele {

[[nodiscard]] QString TextToMarkdown(const TextWithEntities &text);
[[nodiscard]] QString TextToHtml(const TextWithEntities &text);

void AddCopyMarkupActions(
	not_null<Ui::PopupMenu*> menu,
	const TextWithEntities &text);
void AddCopyMarkupActions(
	not_null<Ui::PopupMenu*> menu,
	not_null<HistoryItem*> item,
	bool asGroup = true);

} // namespace Tele
