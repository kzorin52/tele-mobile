#pragma once

#include "data/data_histories.h"
#include "base/flat_set.h"
#include <memory>

class History;
class HistoryItem;

namespace Data {
struct MessagesSlice;
} // namespace Data

namespace Main {
class Session;
} // namespace Main

namespace Ui {
class PopupMenu;
} // namespace Ui

namespace Tele {

void RewriteMessageIds(
	not_null<Data::MessagesSlice*> slice,
	FullMsgId oldId,
	FullMsgId newId);

[[nodiscard]] std::shared_ptr<base::flat_set<FullMsgId>> UnindexedSentMessageIds(
	not_null<History*> history);

class PendingMessageOrder final {
public:
	PendingMessageOrder(
		not_null<History*> history,
		not_null<Data::MessagesSlice*> previous,
		bool mainHistory);

	[[nodiscard]] History *history() const { return _history; }
	void apply(not_null<Data::MessagesSlice*> slice);

private:
	void observeLocalIds(bool rememberNew);

	const not_null<History*> _history;
	const not_null<Data::MessagesSlice*> _previous;
	MsgId _knownLocalId;
	base::flat_set<MsgId> _unseenLocalIds;
	std::shared_ptr<base::flat_set<FullMsgId>> _confirmations;
	rpl::lifetime _lifetime;
};

void MoveSentToBottom(not_null<HistoryItem*> item);
void ApplySentDate(
	not_null<HistoryItem*> item,
	TimeId date,
	TimeId &field);
[[nodiscard]] bool HoldBehindMedia(
	not_null<History*> history,
	const FullReplyTo &replyTo,
	uint64 randomId,
	const Data::Histories::PreparedMessage &message,
	Fn<void()> send);
[[nodiscard]] bool SendHeldOnDoubleEnter(History *history, bool empty);
[[nodiscard]] bool IsHeldBehindMedia(not_null<HistoryItem*> item);
[[nodiscard]] QString HeldBehindMediaText(not_null<HistoryItem*> item);
void AddSendHeldNowAction(not_null<Ui::PopupMenu*> menu, HistoryItem *item);
[[nodiscard]] rpl::producer<QString> WithHeldLossWarning(
	not_null<Main::Session*> session,
	rpl::producer<QString> text);

} // namespace Tele
