#pragma once

class HistoryItem;
class ReplyKeyboard;

namespace Tele {

[[nodiscard]] bool HasUpdatePostButton(not_null<HistoryItem*> item);
void AppendUpdatePostButton(
	not_null<HistoryItem*> item,
	not_null<ReplyKeyboard*> keyboard);

} // namespace Tele
