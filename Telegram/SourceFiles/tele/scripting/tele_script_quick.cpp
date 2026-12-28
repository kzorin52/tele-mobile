#include "tele/scripting/tele_script_quick.h"

#include "history/history_item.h"
#include "tele/mobile/mobile_mode.h"
#include "ui/widgets/popup_menu.h"
#include "styles/style_menu_icons.h"

namespace Tele::Scripting {
namespace {

struct Entry {
	const void *owner = nullptr;
	std::vector<QuickAction> actions;
};

[[nodiscard]] std::vector<Entry> &Entries() {
	static auto result = std::vector<Entry>();
	return result;
}

[[nodiscard]] rpl::event_stream<> &Changes() {
	static auto result = rpl::event_stream<>();
	return result;
}

} // namespace

void SetScriptQuickActions(
		const void *owner,
		std::vector<QuickAction> actions) {
	auto &entries = Entries();
	const auto i = ranges::find(entries, owner, &Entry::owner);
	if (actions.empty()) {
		if (i == end(entries)) {
			return;
		}
		entries.erase(i);
	} else if (i != end(entries)) {
		i->actions = std::move(actions);
	} else {
		entries.push_back({ .owner = owner, .actions = std::move(actions) });
	}
	Changes().fire({});
}

std::vector<QuickAction> ScriptQuickActions(not_null<HistoryItem*> item) {
	const auto &entries = Entries();
	if (entries.empty()) {
		return {};
	}
	auto candidates = std::vector<QuickAction>();
	for (const auto &entry : entries) {
		candidates.insert(
			end(candidates),
			begin(entry.actions),
			end(entry.actions));
	}
	auto result = std::vector<QuickAction>();
	result.reserve(candidates.size());
	for (auto &action : candidates) {
		if (!action.visible || action.visible(item)) {
			result.push_back(std::move(action));
		}
	}
	return result;
}

rpl::producer<> ScriptQuickActionsChanges() {
	return Changes().events();
}

void AppendQuickActions(
		not_null<Ui::PopupMenu*> menu,
		not_null<HistoryItem*> item) {
	if (!Mobile::Enabled()) {
		return;
	}
	const auto id = item->fullId();
	for (const auto &action : ScriptQuickActions(item)) {
		const auto text = action.tooltip.isEmpty()
			? action.emoji
			: (action.emoji + ' ' + action.tooltip);
		menu->addAction(text, [=, callback = action.callback] {
			callback(id);
		}, &st::menuIconExperimental);
	}
}

} // namespace Tele::Scripting
