#pragma once

class HistoryItem;

namespace Ui {
class PopupMenu;
} // namespace Ui

namespace Tele::Scripting {

struct QuickAction {
	QString key;
	QString emoji;
	QString tooltip;
	Fn<bool(not_null<HistoryItem*>)> visible;
	Fn<void(FullMsgId)> callback;
};

void SetScriptQuickActions(const void *owner, std::vector<QuickAction> actions);
[[nodiscard]] std::vector<QuickAction> ScriptQuickActions(
	not_null<HistoryItem*> item);
[[nodiscard]] rpl::producer<> ScriptQuickActionsChanges();
void AppendQuickActions(
	not_null<Ui::PopupMenu*> menu,
	not_null<HistoryItem*> item);

} // namespace Tele::Scripting
