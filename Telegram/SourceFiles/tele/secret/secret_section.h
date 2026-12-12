#pragma once

#include "history/view/history_view_list_widget.h"
#include "window/section_memento.h"
#include "window/section_widget.h"

class History;

namespace Window {
class SessionController;
} // namespace Window

namespace Tele::Secret {

class SecretMemento final : public Window::SectionMemento {
public:
	explicit SecretMemento(not_null<History*> history);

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

} // namespace Tele::Secret
