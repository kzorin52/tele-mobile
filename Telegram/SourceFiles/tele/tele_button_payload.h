#pragma once

#include "data/data_msg_id.h"

struct HistoryMessageMarkupButton;

namespace Data {
class Session;
} // namespace Data

namespace Main {
class SessionShow;
} // namespace Main

namespace Ui {
class PopupMenu;
} // namespace Ui

namespace Tele {

[[nodiscard]] QString MarkupButtonTooltip(
	not_null<Data::Session*> owner,
	FullMsgId itemId,
	const HistoryMessageMarkupButton *button,
	bool fullDisplayed);

void AddCopyButtonPayloadAction(
	not_null<Ui::PopupMenu*> menu,
	std::shared_ptr<Main::SessionShow> show,
	const ClickHandlerPtr &link);

} // namespace Tele
