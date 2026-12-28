#pragma once

#include "base/weak_ptr.h"

namespace HistoryView {
class Element;
class ListWidget;
} // namespace HistoryView

namespace Ui {
class ChatTheme;
class ElasticScroll;
class RpWidget;
class ScrollLayer;
} // namespace Ui

namespace Window {
class SessionController;
} // namespace Window

namespace Tele::Mobile {

struct ChatLayerArgs {
	not_null<Window::SessionController*> controller;
	not_null<QWidget*> section;
	not_null<Ui::ElasticScroll*> scroll;
	not_null<HistoryView::ListWidget*> list;
	Fn<not_null<Ui::ChatTheme*>()> theme;
};

void SetupChatLayer(ChatLayerArgs &&args);

[[nodiscard]] base::weak_ptr<Ui::ScrollLayer> SetupRowsLayer(
	not_null<Ui::ElasticScroll*> scroll,
	not_null<Ui::RpWidget*> rows);

[[nodiscard]] bool DrawnComplete(not_null<const HistoryView::Element*> view);

} // namespace Tele::Mobile
