#pragma once

#include "data/data_msg_id.h"
#include "tele/tele_options.h"

class ChatData;
class ChannelData;
class PeerData;

namespace Api {
struct SendAction;
struct SendOptions;
} // namespace Api

namespace ChatHelpers {
class Show;
} // namespace ChatHelpers

namespace Ui {
class InputField;
} // namespace Ui

namespace Tele {

void MarkShortcutsActionable(
	not_null<QObject*> autocomplete,
	not_null<Ui::InputField*> field,
	Fn<void(QString)> process);
[[nodiscard]] bool ShortcutsInChat(
	not_null<const QObject*> autocomplete,
	ChatData *chat,
	ChannelData *channel);

[[nodiscard]] bool SendShortcut(
	std::shared_ptr<ChatHelpers::Show> show,
	Api::SendAction action,
	BusinessShortcutId id);
[[nodiscard]] bool MatchesShortcutByName(
	not_null<PeerData*> peer,
	const QString &command);
[[nodiscard]] bool SendShortcutByName(
	Ui::InputField *field,
	not_null<PeerData*> peer,
	const Api::SendOptions &options);

template <typename Rows>
void PreferExactShortcut(Rows &rows, int from, const QString &filter) {
	if (!QuickRepliesByName()
		|| filter.isEmpty()
		|| from < 0
		|| from + 1 >= int(rows.size())) {
		return;
	}
	const auto first = begin(rows) + from + 1;
	const auto exact = std::find_if(first, end(rows), [&](const auto &row) {
		return !row.command.compare(filter, Qt::CaseInsensitive);
	});
	if (exact == end(rows)) {
		return;
	}
	std::rotate(first, exact, exact + 1);
	std::rotate(begin(rows), begin(rows) + from, end(rows));
}

} // namespace Tele
