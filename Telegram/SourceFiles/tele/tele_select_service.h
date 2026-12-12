#pragma once

#include "base/flat_map.h"
#include "base/flat_set.h"
#include "data/data_msg_id.h"

class HistoryItem;
class QPainter;

namespace Main {
class Session;
} // namespace Main

namespace Ui {
struct ChatPaintContext;
} // namespace Ui

namespace HistoryView {
class Element;
struct SelectionData;
} // namespace HistoryView

namespace Tele {

void DropSelectedService(
	base::flat_set<not_null<HistoryItem*>, std::less<>> &selected);
void DropSelectedService(
	not_null<Main::Session*> session,
	base::flat_map<
		FullMsgId,
		HistoryView::SelectionData,
		std::less<>> &selected);

void PaintServiceSelection(
	QPainter &p,
	const Ui::ChatPaintContext &context,
	not_null<const HistoryView::Element*> view,
	int geometryHeight);

} // namespace Tele
