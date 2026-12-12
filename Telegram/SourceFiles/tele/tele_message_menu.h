#pragma once

class DocumentData;
class HistoryItem;

namespace HistoryView {
class Element;
} // namespace HistoryView

namespace Main {
class SessionShow;
} // namespace Main

namespace Ui {
class PopupMenu;
} // namespace Ui

namespace Tele {

void InsertMessageTools(
	not_null<Ui::PopupMenu*> menu,
	std::shared_ptr<Main::SessionShow> show,
	HistoryItem *item,
	HistoryView::Element *view,
	QPoint point);
[[nodiscard]] bool MessageMenuReactions();
void AddCopyEmojiIdAction(
	not_null<Ui::PopupMenu*> menu,
	std::shared_ptr<Main::SessionShow> show,
	DocumentData *document);
void AddCopyFilePathAction(
	not_null<Ui::PopupMenu*> menu,
	not_null<DocumentData*> document,
	Fn<bool()> showCopyRestriction);
bool AddCopyServiceTextAction(
	not_null<Ui::PopupMenu*> menu,
	not_null<const HistoryView::Element*> view,
	Fn<bool()> showCopyRestriction);

} // namespace Tele
