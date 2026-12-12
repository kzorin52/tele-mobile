#pragma once

class HistoryItem;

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

} // namespace Tele::Scripting
