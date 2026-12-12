#pragma once

#include "history/view/history_view_list_widget.h"
#include "tele/tele_drafts.h"
#include "window/section_memento.h"
#include "window/section_widget.h"

namespace HistoryView {
struct ContextMenuRequest;
} // namespace HistoryView

namespace Ui {
class PopupMenu;
} // namespace Ui

namespace Window {
class SessionController;
} // namespace Window

namespace Tele {

class DraftsMemento final : public Window::SectionMemento {
public:
	DraftsMemento(not_null<History*> history, DraftsThread thread);

	object_ptr<Window::SectionWidget> createWidget(
		QWidget *parent,
		not_null<Window::SessionController*> controller,
		Window::Column column,
		const QRect &geometry) override;

	[[nodiscard]] not_null<History*> history() const {
		return _history;
	}
	[[nodiscard]] DraftsThread thread() const {
		return _thread;
	}
	[[nodiscard]] not_null<HistoryView::ListMemento*> list() {
		return &_list;
	}

private:
	const not_null<History*> _history;
	const DraftsThread _thread;
	HistoryView::ListMemento _list;

};

void ShowDraftsSection(
	not_null<Window::SessionController*> controller,
	DraftsThread thread);

[[nodiscard]] base::unique_qptr<Ui::PopupMenu> DraftsContextMenu(
	not_null<HistoryView::ListWidget*> list,
	const HistoryView::ContextMenuRequest &request);
[[nodiscard]] bool IsFadedDraftItem(not_null<const HistoryItem*> item);

} // namespace Tele
