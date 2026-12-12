#pragma once

#include "data/data_msg_id.h"

class History;
class HistoryItem;
class PeerData;
class ChannelData;

namespace Data {
class Forum;
class ForumTopic;
class Thread;
} // namespace Data

namespace Dialogs {
class Entry;
} // namespace Dialogs

namespace Main {
class Session;
} // namespace Main

namespace Ui::Menu {
struct MenuCallback;
} // namespace Ui::Menu

namespace Window {
class SessionController;
} // namespace Window

namespace Tele {

std::vector<not_null<HistoryItem*>> HistoryLoadedItems(
	not_null<History*> history);

void SetupKeptChats(not_null<Main::Session*> session);

[[nodiscard]] bool IsKeptChat(const PeerData *peer);
[[nodiscard]] bool IsKeptHistory(not_null<const History*> history);
[[nodiscard]] bool IsKeptThread(const Data::Thread *thread);
[[nodiscard]] bool InKeptThread(not_null<const HistoryItem*> item);
[[nodiscard]] bool KeptChatReadOnly(const PeerData *peer);
[[nodiscard]] bool KeptThreadReadOnly(const Data::Thread *thread);
[[nodiscard]] QString KeptChatError(const PeerData *peer);
[[nodiscard]] QString KeptThreadError(const Data::Thread *thread);

[[nodiscard]] bool KeepConversation(not_null<PeerData*> peer);
[[nodiscard]] bool DeleteKeptChat(not_null<PeerData*> peer);
void NoteLeavingChannel(not_null<ChannelData*> channel);
void LeavingChannelFailed(not_null<ChannelData*> channel);
void KeptDialogApplied(not_null<History*> history, MsgId topMessageId);
void KeptChannelAmInChanged(not_null<ChannelData*> channel);
[[nodiscard]] bool KeepsForbiddenChat(not_null<PeerData*> peer);
void KeptChatsItemsDeleted(const std::vector<not_null<HistoryItem*>> &items);

void SetupKeptTopics(not_null<Data::Forum*> forum);
[[nodiscard]] bool KeepDeletedTopic(
	not_null<Data::Forum*> forum,
	MsgId rootId);
[[nodiscard]] bool HandleTopicDelete(not_null<Data::ForumTopic*> topic);
void NoteOwnTopicDelete(not_null<Data::Forum*> forum, MsgId rootId);
[[nodiscard]] bool KeptTopicIds(
	not_null<History*> history,
	MsgId rootId,
	std::vector<MsgId> &list);

int PaintKeptChatMark(
	QPainter &p,
	not_null<const Dialogs::Entry*> entry,
	QPoint position,
	bool active,
	bool selected);

void AddKeptChatActions(
	not_null<Window::SessionController*> controller,
	Data::Thread *thread,
	const Ui::Menu::MenuCallback &addAction);

} // namespace Tele
