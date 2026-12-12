#pragma once

#include "window/section_widget.h"
#include "window/section_memento.h"
#include "history/view/history_view_list_widget.h"

class History;
class QContextMenuEvent;

namespace Window {
class SessionController;
} // namespace Window

namespace Tele {

class EditHistoryMemento final : public Window::SectionMemento {
public:
	EditHistoryMemento(not_null<History*> history, FullMsgId itemId);

	object_ptr<Window::SectionWidget> createWidget(
		QWidget *parent,
		not_null<Window::SessionController*> controller,
		Window::Column column,
		const QRect &geometry) override;

	[[nodiscard]] not_null<History*> history() const {
		return _history;
	}
	[[nodiscard]] FullMsgId itemId() const {
		return _itemId;
	}
	[[nodiscard]] not_null<HistoryView::ListMemento*> list() {
		return &_list;
	}

private:
	const not_null<History*> _history;
	const FullMsgId _itemId;
	HistoryView::ListMemento _list;

};

[[nodiscard]] bool EditHistoryMenu(
	not_null<HistoryView::ListWidget*> list,
	not_null<QContextMenuEvent*> e);

} // namespace Tele
