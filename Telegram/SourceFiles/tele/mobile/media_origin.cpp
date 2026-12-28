#include "tele/mobile/media_origin.h"

#include "data/data_groups.h"
#include "data/data_session.h"
#include "history/history.h"
#include "history/history_inner_widget.h"
#include "history/history_item.h"
#include "history/view/history_view_element.h"
#include "history/view/history_view_list_widget.h"
#include "history/view/media/history_view_media.h"

#include <QtWidgets/QApplication>

namespace Tele::Mobile {
namespace {

struct Shown {
	HistoryView::Element *view = nullptr;
	int top = -1;
};

[[nodiscard]] Shown FindShown(
		not_null<QWidget*> widget,
		not_null<HistoryItem*> item) {
	auto result = Shown();
	if (const auto inner = dynamic_cast<HistoryInner*>(widget.get())) {
		result.view = inner->viewByItem(item);
		result.top = result.view ? inner->itemTop(result.view) : -1;
	} else if (const auto list = dynamic_cast<HistoryView::ListWidget*>(
			widget.get())) {
		result.view = list->shownView(item);
		result.top = result.view ? list->shownViewTop(result.view) : -1;
	}
	return result;
}

[[nodiscard]] QRect FindIn(
		not_null<QWidget*> widget,
		not_null<HistoryItem*> item,
		int index) {
	const auto shown = FindShown(widget, item);
	const auto media = shown.view ? shown.view->media() : nullptr;
	if (media && shown.top >= 0 && !shown.view->isHiddenByGroup()) {
		const auto position = shown.view->mediaTopLeft();
		const auto full = QRect(0, 0, media->width(), media->height());
		const auto part = (index >= 0) ? media->groupItemRect(index) : full;
		const auto rect = (part.isEmpty() ? full : part).translated(
			position + QPoint(0, shown.top));
		return widget->visibleRegion().intersects(rect)
			? QRect(widget->mapToGlobal(rect.topLeft()), rect.size())
			: QRect();
	}
	for (const auto child : widget->children()) {
		const auto inside = qobject_cast<QWidget*>(child);
		if (inside && inside->isVisible() && !inside->isWindow()) {
			const auto result = FindIn(inside, item, index);
			if (!result.isEmpty()) {
				return result;
			}
		}
	}
	return QRect();
}

} // namespace

QRect MediaOrigin(not_null<HistoryItem*> item) {
	const auto group = item->history()->owner().groups().find(item);
	const auto index = group
		? int(ranges::find(group->items, item) - begin(group->items))
		: -1;
	const auto candidates = group
		? group->items
		: HistoryItemsList{ item };
	for (const auto window : QApplication::topLevelWidgets()) {
		if (!window->isVisible()) {
			continue;
		}
		for (const auto &candidate : candidates) {
			const auto result = FindIn(window, candidate, index);
			if (!result.isEmpty()) {
				return result;
			}
		}
	}
	return QRect();
}

} // namespace Tele::Mobile
