#pragma once

class History;
class HistoryItem;

namespace Ui {
struct WhoReadContent;
} // namespace Ui

namespace Tele {

void LogOutboxRead(not_null<History*> history, MsgId was, MsgId till);
[[nodiscard]] TimeId LoggedReadDate(not_null<HistoryItem*> item);
[[nodiscard]] rpl::producer<Ui::WhoReadContent> LoggedReadContent(
	not_null<HistoryItem*> item,
	TimeId date);
[[nodiscard]] rpl::producer<Ui::WhoReadContent> WithLoggedReadDate(
	not_null<HistoryItem*> item,
	rpl::producer<Ui::WhoReadContent> content);

} // namespace Tele
