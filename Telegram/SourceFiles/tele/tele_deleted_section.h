#pragma once

#include "window/section_widget.h"
#include "window/section_memento.h"
#include "history/view/history_view_list_widget.h"

class History;

namespace Data {
class Thread;
} // namespace Data

namespace Ui::Menu {
struct MenuCallback;
} // namespace Ui::Menu

namespace Window {
class SessionController;
} // namespace Window

namespace Tele {

class DeletedMemento final : public Window::SectionMemento {
public:
	explicit DeletedMemento(not_null<History*> history);

	object_ptr<Window::SectionWidget> createWidget(
		QWidget *parent,
		not_null<Window::SessionController*> controller,
		Window::Column column,
		const QRect &geometry) override;

	[[nodiscard]] not_null<History*> history() const {
		return _history;
	}
	[[nodiscard]] not_null<HistoryView::ListMemento*> list() {
		return &_list;
	}

private:
	const not_null<History*> _history;
	HistoryView::ListMemento _list;

};

void AddDeletedActions(
	not_null<Window::SessionController*> controller,
	Data::Thread *thread,
	const Ui::Menu::MenuCallback &addAction);

} // namespace Tele
