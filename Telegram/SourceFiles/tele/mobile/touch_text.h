#pragma once

#include "base/unique_qptr.h"

class QContextMenuEvent;

namespace HistoryView {
class Element;
struct MessageSelection;
struct TextState;
} // namespace HistoryView

namespace Ui {
class PopupMenu;
class RpWidget;
} // namespace Ui

namespace Tele::Mobile {

void ShowHoldMenu(
	not_null<Ui::RpWidget*> list,
	QPoint global,
	Fn<void(not_null<QContextMenuEvent*>)> show);

class TextSelector final {
public:
	using Element = HistoryView::Element;
	using MessageSelection = HistoryView::MessageSelection;
	using TextState = HistoryView::TextState;

	struct Args {
		not_null<Ui::RpWidget*> list;
		Fn<Element*()> view;
		Fn<const MessageSelection&()> selection;
		Fn<QPoint(not_null<const Element*> view)> origin;
		Fn<std::pair<int, int>()> visible;
		Fn<void(not_null<Element*> view, MessageSelection selection)> set;
		Fn<void(not_null<Element*> view, const TextState &anchor)> start;
		Fn<void(QPoint global)> update;
		Fn<void(QPoint global)> finish;
		Fn<bool()> canCopy;
		Fn<void()> copy;
		Fn<void(QPoint global)> menu;
	};

	explicit TextSelector(Args &&args);
	~TextSelector();

	[[nodiscard]] static std::unique_ptr<TextSelector> Create(Args &&args);

	void addAction(
		not_null<Ui::PopupMenu*> menu,
		not_null<Element*> view,
		Fn<Element*()> resolve,
		QPoint global);
	void refresh();

private:
	struct Caret {
		QPoint top;
		int height = 0;
	};
	struct Handle;

	void selectAt(not_null<Element*> view, QPoint point);
	void selectAll(not_null<Element*> view);
	void sync();
	void create();
	void setupHandle(Handle &handle, bool start);
	void placeHandle(Handle &handle, bool start, const Caret &caret);
	void placeBar(const Caret &from, const Caret &till);
	void press(bool start, QPoint global);
	void move(QPoint global);
	void release(QPoint global);

	const Args _args;
	std::unique_ptr<Handle> _from;
	std::unique_ptr<Handle> _till;
	base::unique_qptr<Ui::RpWidget> _bar;
	QPoint _shift;
	QPoint _last;
	bool _dragging = false;
	bool _scheduled = false;

};

} // namespace Tele::Mobile
