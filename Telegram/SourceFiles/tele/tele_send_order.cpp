#include "tele/tele_send_order.h"

#include "base/flat_map.h"
#include "data/data_changes.h"
#include "data/data_document.h"
#include "data/data_forum_topic.h"
#include "data/data_groups.h"
#include "data/data_media_types.h"
#include "data/data_messages.h"
#include "data/data_peer.h"
#include "data/data_saved_sublist.h"
#include "data/data_session.h"
#include "history/history.h"
#include "history/history_item.h"
#include "history/history_item_components.h"
#include "history/view/history_view_element.h"
#include "lang/lang_keys.h"
#include "main/main_session.h"
#include "storage/file_upload.h"
#include "tele/tele_lowercase.h"
#include "tele/tele_options.h"
#include "tele/tele_translations.h"
#include "ui/widgets/popup_menu.h"
#include "styles/style_menu_icons.h"

#include <QtCore/QVarLengthArray>
#include <QtWidgets/QApplication>
#include <algorithm>
#include <array>
#include <span>

namespace Tele {
namespace {

using Element = HistoryView::Element;

auto &ConfirmationRegistry() {
	static auto result = base::flat_map<
		History*,
		std::weak_ptr<base::flat_set<FullMsgId>>>();
	return result;
}

struct HistoryConfirmations {
	explicit HistoryConfirmations(not_null<History*> history) : history(history) {
	}

	~HistoryConfirmations() {
		auto &registry = ConfirmationRegistry();
		const auto i = registry.find(history.get());
		if (i != registry.end() && i->second.expired()) {
			registry.erase(i);
		}
	}

	const not_null<History*> history;
	base::flat_set<FullMsgId> ids;
	rpl::lifetime lifetime;
};

[[nodiscard]] std::vector<not_null<HistoryItem*>> CollectMoving(
		not_null<HistoryItem*> item) {
	const auto group = item->history()->owner().groups().find(item);
	if (!group) {
		return { item };
	}
	auto result = std::vector<not_null<HistoryItem*>>();
	result.reserve(group->items.size());
	for (const auto &member : group->items) {
		if (!IsServerMsgId(member->id) || !member->mainView()) {
			return {};
		}
		result.push_back(member);
	}
	return result;
}

[[nodiscard]] Element *FindLastSent(
		not_null<History*> history,
		const std::vector<not_null<HistoryItem*>> &moving) {
	for (auto i = history->blocks.rbegin(); i != history->blocks.rend(); ++i) {
		const auto &messages = (*i)->messages;
		for (auto j = messages.rbegin(); j != messages.rend(); ++j) {
			const auto view = j->get();
			const auto data = view->data();
			if (IsServerMsgId(data->id) && !ranges::contains(moving, data)) {
				return view;
			}
		}
	}
	return nullptr;
}

[[nodiscard]] bool Below(not_null<Element*> view, not_null<Element*> than) {
	const auto block = view->block()->indexInHistory();
	const auto thanBlock = than->block()->indexInHistory();
	return (block > thanBlock)
		|| (block == thanBlock && view->indexInBlock() > than->indexInBlock());
}

[[nodiscard]] mtpBuffer Serialize(const auto &request) {
	auto result = mtpBuffer();
	request.write(result);
	return result;
}

[[nodiscard]] std::vector<uint64> ForwardRandomIds(
		const MTPmessages_ForwardMessages &request) {
	const auto buffer = Serialize(request);
	auto from = buffer.constData();
	const auto end = from + buffer.size();
	auto type = MTPint();
	auto flags = MTPint();
	auto peer = MTPInputPeer();
	auto ids = MTPVector<MTPint>();
	auto randomIds = MTPVector<MTPlong>();
	if (!type.read(from, end)
		|| !flags.read(from, end)
		|| !peer.read(from, end)
		|| !ids.read(from, end)
		|| !randomIds.read(from, end)) {
		return {};
	}
	auto result = std::vector<uint64>();
	result.reserve(randomIds.v.size());
	for (const auto &randomId : randomIds.v) {
		result.push_back(randomId.v);
	}
	return result;
}

[[nodiscard]] std::vector<uint64> AlbumRandomIds(
		const MTPmessages_SendMultiMedia &request) {
	using Flag = MTPmessages_sendMultiMedia::Flag;
	const auto buffer = Serialize(request);
	auto from = buffer.constData();
	const auto end = from + buffer.size();
	auto type = MTPint();
	auto flags = MTPint();
	auto peer = MTPInputPeer();
	auto replyTo = MTPInputReplyTo();
	auto media = MTPVector<MTPInputSingleMedia>();
	if (!type.read(from, end)
		|| !flags.read(from, end)
		|| !peer.read(from, end)
		|| ((uint32(flags.v) & uint32(Flag::f_reply_to))
			&& !replyTo.read(from, end))
		|| !media.read(from, end)) {
		return {};
	}
	auto result = std::vector<uint64>();
	result.reserve(media.v.size());
	for (const auto &single : media.v) {
		result.push_back(single.data().vrandom_id().v);
	}
	return result;
}

[[nodiscard]] std::vector<uint64> RandomIds(
		uint64 randomId,
		const Data::Histories::PreparedMessage &message) {
	if (randomId) {
		return { randomId };
	}
	return v::match(message, [](const MTPmessages_ForwardMessages &request) {
		return ForwardRandomIds(request);
	}, [](const MTPmessages_SendMultiMedia &request) {
		return AlbumRandomIds(request);
	}, [](const auto &) {
		return std::vector<uint64>();
	});
}

struct Held {
	not_null<History*> history;
	std::vector<FullMsgId> ids;
	FullMsgId reply;
	crl::time at = 0;
	Fn<void()> send;
};

struct Queue {
	std::vector<Held> held;
	base::flat_set<FullMsgId> failed;
	bool scheduled = false;
};

struct QueueState {
	QueueState();

	base::flat_map<not_null<Main::Session*>, Queue> sessions;
	crl::time lastEnter = 0;
	bool releasing = false;
	rpl::lifetime lifetime;
};

[[nodiscard]] QueueState &Queues() {
	static QueueState state;
	return state;
}

void Check(not_null<Main::Session*> session);

void Schedule(not_null<Main::Session*> session) {
	auto &sessions = Queues().sessions;
	const auto i = sessions.find(session);
	if (i == end(sessions) || i->second.scheduled) {
		return;
	}
	i->second.scheduled = true;
	crl::on_main(session, [=] {
		Check(session);
	});
}

QueueState::QueueState() {
	rpl::merge(
		QueueBehindMediaChanges(),
		SendOlderRepliesChanges()
	) | rpl::on_next([] {
		for (const auto &[session, queue] : Queues().sessions) {
			Schedule(session);
		}
	}, lifetime);
}

void MarkFailed(not_null<Main::Session*> session, FullMsgId id) {
	auto &sessions = Queues().sessions;
	const auto i = sessions.find(session);
	if (i != end(sessions)) {
		i->second.failed.emplace(id);
		Schedule(session);
	}
}

[[nodiscard]] Queue &SessionQueue(not_null<Main::Session*> session) {
	auto &sessions = Queues().sessions;
	if (const auto i = sessions.find(session); i != end(sessions)) {
		return i->second;
	}
	session->changes().historyUpdates(
		Data::HistoryUpdate::Flag::ClientSideMessages
	) | rpl::on_next([=] {
		Schedule(session);
	}, session->lifetime());
	rpl::merge(
		session->uploader().photoFailed(),
		session->uploader().documentFailed()
	) | rpl::on_next([=](FullMsgId id) {
		MarkFailed(session, id);
	}, session->lifetime());
	session->data().sessionDataAboutToBeCleared(
	) | rpl::on_next([=] {
		Queues().sessions.remove(session);
	}, session->lifetime());
	session->lifetime().add([=] {
		Queues().sessions.remove(session);
	});
	return sessions[session];
}

[[nodiscard]] bool IsHeld(const Queue *queue, FullMsgId id) {
	if (!queue) {
		return false;
	}
	for (const auto &entry : queue->held) {
		if (ranges::contains(entry.ids, id)) {
			return true;
		}
	}
	return false;
}

[[nodiscard]] bool IsSendingMedia(
		const Queue *queue,
		not_null<HistoryItem*> item) {
	const auto media = item->media();
	return media
		&& !media->webpage()
		&& (media->photo() || media->document())
		&& !(queue && queue->failed.contains(item->fullId()));
}

[[nodiscard]] bool Older(
		not_null<HistoryItem*> reply,
		not_null<HistoryItem*> than) {
	if (!IsServerMsgId(reply->id)) {
		return false;
	} else if (reply->date() != than->date()) {
		return (reply->date() < than->date());
	}
	const auto view = reply->mainView();
	const auto thanView = than->mainView();
	return view
		&& thanView
		&& (reply->history() == than->history())
		&& Below(thanView, view);
}

[[nodiscard]] FullMsgId ExplicitReply(
		not_null<History*> history,
		const FullReplyTo &replyTo) {
	const auto id = replyTo.messageId;
	if (!id || (id.msg == replyTo.topicRootId)) {
		return {};
	}
	const auto item = history->owner().message(id);
	return (item
		&& !item->isDiscussionPost()
		&& !item->Has<HistoryServiceTopicInfo>())
		? id
		: FullMsgId();
}

[[nodiscard]] HistoryItem *Blocker(
		not_null<History*> history,
		const std::vector<FullMsgId> &ids,
		FullMsgId replyId,
		const Queue *queue) {
	const auto &owner = history->owner();
	auto first = (HistoryItem*)nullptr;
	for (const auto &id : ids) {
		const auto item = owner.message(id);
		if (item && (!first || item->id < first->id)) {
			first = item;
		}
	}
	if (!first) {
		return nullptr;
	}
	const auto topicRootId = first->topicRootId();
	const auto sublistPeerId = first->sublistPeerId();
	const auto reply = (replyId && SendOlderReplies())
		? owner.message(replyId)
		: nullptr;
	auto media = (HistoryItem*)nullptr;
	auto held = (HistoryItem*)nullptr;
	for (const auto &item : history->clientSideMessages()) {
		if (item->id >= first->id
			|| !item->isSending()
			|| ranges::contains(ids, item->fullId())
			|| item->topicRootId() != topicRootId
			|| item->sublistPeerId() != sublistPeerId
			|| (reply && Older(reply, item))) {
			continue;
		} else if (IsSendingMedia(queue, item)) {
			if (!media || item->id < media->id) {
				media = item;
			}
		} else if (IsHeld(queue, item->fullId())) {
			if (!held || item->id < held->id) {
				held = item;
			}
		}
	}
	return media ? media : held;
}

[[nodiscard]] bool Blocked(
		not_null<History*> history,
		const std::vector<FullMsgId> &ids,
		FullMsgId replyId,
		const Queue *queue) {
	return Blocker(history, ids, replyId, queue) != nullptr;
}

[[nodiscard]] bool AnyAlive(const Held &entry) {
	const auto &owner = entry.history->owner();
	return ranges::any_of(entry.ids, [&](FullMsgId id) {
		return owner.message(id) != nullptr;
	});
}

void Check(not_null<Main::Session*> session) {
	auto &sessions = Queues().sessions;
	auto i = sessions.find(session);
	if (i == end(sessions)) {
		return;
	}
	i->second.scheduled = false;
	const auto &owner = session->data();
	for (auto j = begin(i->second.failed); j != end(i->second.failed);) {
		if (owner.message(*j)) {
			++j;
		} else {
			j = i->second.failed.erase(j);
		}
	}
	const auto enabled = QueueBehindMedia();
	auto index = 0;
	while (true) {
		i = sessions.find(session);
		if (i == end(sessions) || index >= int(i->second.held.size())) {
			return;
		}
		auto &queue = i->second;
		const auto &entry = queue.held[index];
		if (enabled
			&& AnyAlive(entry)
			&& Blocked(entry.history, entry.ids, entry.reply, &queue)) {
			++index;
			continue;
		}
		auto taken = std::move(queue.held[index]);
		queue.held.erase(begin(queue.held) + index);
		if (AnyAlive(taken)) {
			taken.send();
		}
	}
}

[[nodiscard]] Queue *FindQueue(not_null<Main::Session*> session) {
	auto &sessions = Queues().sessions;
	const auto i = sessions.find(session);
	return (i != end(sessions)) ? &i->second : nullptr;
}

[[nodiscard]] const Held *FindHeld(
		const Queue *queue,
		not_null<HistoryItem*> item) {
	if (!queue) {
		return nullptr;
	}
	const auto id = item->fullId();
	for (const auto &entry : queue->held) {
		if (ranges::contains(entry.ids, id)) {
			return &entry;
		}
	}
	return nullptr;
}

[[nodiscard]] QString MediaName(not_null<HistoryItem*> item) {
	const auto media = item->media();
	const auto document = media ? media->document() : nullptr;
	if (!document) {
		return Lower(u"a photo"_q);
	} else if (const auto name = document->filename(); !name.isEmpty()) {
		return name;
	} else if (document->isVoiceMessage()) {
		return Lower(u"a voice message"_q);
	} else if (document->isVideoMessage()) {
		return Lower(u"a video message"_q);
	} else if (document->isVideoFile() || document->isAnimation()) {
		return Lower(u"a video"_q);
	}
	return Lower(u"a file"_q);
}

void SendHeldNow(not_null<Main::Session*> session, FullMsgId id) {
	auto &state = Queues();
	const auto i = state.sessions.find(session);
	if (i == end(state.sessions)) {
		return;
	}
	auto &held = i->second.held;
	const auto j = ranges::find_if(held, [&](const Held &entry) {
		return ranges::contains(entry.ids, id);
	});
	if (j == end(held)) {
		return;
	}
	auto taken = std::move(*j);
	held.erase(j);
	state.releasing = true;
	if (AnyAlive(taken)) {
		taken.send();
	}
	state.releasing = false;
	Schedule(session);
}

} // namespace

std::shared_ptr<base::flat_set<FullMsgId>> UnindexedSentMessageIds(
		not_null<History*> history) {
	auto &weak = ConfirmationRegistry()[history.get()];
	if (auto existing = weak.lock()) {
		return existing;
	}
	const auto state = std::make_shared<HistoryConfirmations>(history);
	auto result = std::shared_ptr<base::flat_set<FullMsgId>>(state, &state->ids);
	weak = result;
	const auto raw = state.get();
	history->owner().itemIdChanged(
	) | rpl::on_next([history, raw](const Data::Session::IdChange &event) {
		if (event.newId.peer == history->peer->id
			&& IsClientMsgId(event.oldId)
			&& IsServerMsgId(event.newId.msg)) {
			raw->ids.emplace(event.newId);
		}
	}, state->lifetime);
	history->owner().itemRemoved(
	) | rpl::on_next([raw](not_null<const HistoryItem*> item) {
		const auto i = raw->ids.find(item->fullId());
		if (i != raw->ids.end()) {
			raw->ids.erase(i);
		}
	}, state->lifetime);
	return result;
}

void RewriteMessageIds(
		not_null<Data::MessagesSlice*> slice,
		FullMsgId oldId,
		FullMsgId newId) {
	if (slice->nearestToAround == oldId) {
		slice->nearestToAround = newId;
	}
	for (auto &fullId : slice->ids) {
		if (fullId == oldId) {
			fullId = newId;
		}
	}
}

PendingMessageOrder::PendingMessageOrder(
	not_null<History*> history,
	not_null<Data::MessagesSlice*> previous,
	bool mainHistory)
: _history(history)
, _previous(previous)
, _knownLocalId(MsgId(StartClientMsgId.bare - 1))
, _confirmations(mainHistory ? UnindexedSentMessageIds(history) : nullptr) {
	observeLocalIds(false);
	_history->session().data().itemIdChanged(
	) | rpl::on_next([=](const Data::Session::IdChange &change) {
		if (change.newId.peer == _history->peer->id) {
			const auto unseen = _unseenLocalIds.find(change.oldId);
			if (unseen != _unseenLocalIds.end()) {
				_unseenLocalIds.erase(unseen);
			}
			RewriteMessageIds(
				_previous,
				FullMsgId(change.newId.peer, change.oldId),
				change.newId);
		}
	}, _lifetime);
	_history->owner().itemRemoved(
	) | rpl::on_next([=](not_null<const HistoryItem*> item) {
		if (item->history() == _history) {
			const auto unseen = _unseenLocalIds.find(item->id);
			if (unseen != _unseenLocalIds.end()) {
				_unseenLocalIds.erase(unseen);
			}
		}
	}, _lifetime);
}

void PendingMessageOrder::observeLocalIds(bool rememberNew) {
	const auto known = _knownLocalId;
	for (const auto item : _history->clientSideMessages()) {
		if (IsClientMsgId(item->id)) {
			if (rememberNew && item->id > known) {
				_unseenLocalIds.emplace(item->id);
			}
			accumulate_max(_knownLocalId, item->id);
		}
	}
}

// Keep local messages between old neighbours where confirmed order permits it.
// A genuinely late send can reverse those neighbours; predecessors win then.
void PendingMessageOrder::apply(not_null<Data::MessagesSlice*> slice) {
	const auto &previous = _previous->ids;
	observeLocalIds(true);
	if (&previous == &slice->ids || previous == slice->ids) {
		return;
	}
	auto fresh = QVarLengthArray<FullMsgId, 16>();
	for (const auto id : slice->ids) {
		const auto unseen = _unseenLocalIds.find(id.msg);
		if (unseen == _unseenLocalIds.end()) {
			continue;
		}
		_unseenLocalIds.erase(unseen);
		const auto item = _history->owner().message(id);
		if (item && item->isSending()) {
			fresh.push_back(id);
		}
	}
	std::sort(fresh.begin(), fresh.end());
	const auto parts = std::array{
		std::span<const FullMsgId>(previous.data(), previous.size()),
		std::span<const FullMsgId>(fresh.data(), fresh.size()),
	};
	const auto pending = ranges::count_if(previous, [](FullMsgId id) {
		return IsClientMsgId(id.msg);
	}) + fresh.size();
	if (!pending) {
		return;
	}
	auto &ids = slice->ids;
	auto positions = base::flat_map<FullMsgId, int>();
	positions.reserve(ids.size());
	for (auto i = 0; i != ids.size(); ++i) {
		positions.emplace(ids[i], i);
	}
	auto following = positions.end();
	auto bounds = QVarLengthArray<FullMsgId, 16>();
	bounds.reserve(pending);
	for (const auto part : parts | ranges::views::reverse) {
		for (const auto &id : part | ranges::views::reverse) {
			const auto i = positions.find(id);
			if (i == positions.end()) {
				continue;
			}
			if (IsClientMsgId(id.msg)) {
				bounds.push_back((following == positions.end())
					? FullMsgId()
					: following->first);
			}
			if (following == positions.end() || i->second < following->second) {
				following = i;
			}
		}
	}
	auto preceding = positions.end();
	if (!fresh.empty() && ranges::none_of(previous, [&](FullMsgId id) {
			return positions.find(id) != positions.end();
		})) {
		// The first loaded slice, or a disjoint window, has no old anchors.
		for (auto i = ids.rbegin(); i != ids.rend(); ++i) {
			if (!std::binary_search(fresh.begin(), fresh.end(), *i)) {
				preceding = positions.find(*i);
				break;
			}
		}
	}
	for (const auto part : parts) {
		for (const auto &id : part) {
			const auto i = positions.find(id);
			if (i == positions.end()) {
				continue;
			}
			if (IsClientMsgId(id.msg)) {
				const auto next = positions.find(bounds.back());
				bounds.pop_back();
				const auto from = i->second;
				const auto lower = (preceding == positions.end())
					? -1
					: preceding->second;
				const auto upper = (next == positions.end())
					? int(ids.size())
					: next->second;
				const auto to = (from < lower)
					? lower
					: (from > upper && lower < upper)
					? upper
					: from;
				if (from < to) {
					std::rotate(begin(ids) + from, begin(ids) + from + 1, begin(ids) + to + 1);
				} else if (from > to) {
					std::rotate(begin(ids) + to, begin(ids) + from, begin(ids) + from + 1);
				}
				for (auto j = std::min(from, to); j <= std::max(from, to); ++j) {
					positions.find(ids[j])->second = j;
				}
			}
			if (preceding == positions.end() || i->second > preceding->second) {
				preceding = i;
			}
		}
	}
}

void MoveSentToBottom(not_null<HistoryItem*> item) {
	if (!SentToBottom() || !item->mainView()) {
		return;
	}
	const auto history = item->history();
	if (history->isBuildingFrontBlock()) {
		return;
	}
	const auto moving = CollectMoving(item);
	if (moving.empty()) {
		return;
	}
	auto anchor = FindLastSent(history, moving);
	if (!anchor) {
		return;
	}
	const auto below = [&](not_null<HistoryItem*> member) {
		return Below(member->mainView(), anchor);
	};
	if (ranges::all_of(moving, below)) {
		return;
	}
	for (const auto member : moving) {
		member->removeMainView(Data::ViewRemovalReason::Detached);
		history->addNewInTheMiddle(
			member,
			anchor->block()->indexInHistory(),
			anchor->indexInBlock() + 1);
		anchor = member->mainView();
	}
	if (moving.size() > 1) {
		history->owner().groups().refreshMessage(moving.back(), true);
	}
	history->owner().notifyHistoryChangeDelayed(history);
}

void ApplySentDate(
		not_null<HistoryItem*> item,
		TimeId date,
		TimeId &field) {
	if (!SentToBottom()
		|| field == date
		|| !item->isRegular()
		|| !(item->out() || item->history()->peer->isSelf())) {
		return;
	}
	field = date;
	const auto refresh = [&](Dialogs::Entry *entry) {
		if (entry && entry->chatListMessage() == item) {
			entry->setChatListTimeId(date);
		}
	};
	refresh(item->history());
	refresh(item->topic());
	refresh(item->savedSublist());
	item->history()->owner().requestItemViewRefresh(item);
}

bool HoldBehindMedia(
		not_null<History*> history,
		const FullReplyTo &replyTo,
		uint64 randomId,
		const Data::Histories::PreparedMessage &message,
		Fn<void()> send) {
	if (!QueueBehindMedia() || Queues().releasing) {
		return false;
	}
	const auto session = &history->session();
	const auto &owner = history->owner();
	auto ids = std::vector<FullMsgId>();
	for (const auto id : RandomIds(randomId, message)) {
		const auto itemId = owner.messageIdByRandomId(id);
		const auto item = itemId ? owner.message(itemId) : nullptr;
		if (item
			&& item->history() == history
			&& item->isHistoryEntry()
			&& item->isSending()
			&& IsClientMsgId(item->id)) {
			ids.push_back(itemId);
		}
	}
	if (ids.empty()) {
		return false;
	}
	const auto &sessions = Queues().sessions;
	const auto i = sessions.find(session);
	const auto queue = (i != end(sessions)) ? &i->second : nullptr;
	const auto reply = ExplicitReply(history, replyTo);
	if (!Blocked(history, ids, reply, queue)) {
		return false;
	}
	SessionQueue(session).held.push_back({
		.history = history,
		.ids = std::move(ids),
		.reply = reply,
		.at = crl::now(),
		.send = std::move(send),
	});
	return true;
}

bool SendHeldOnDoubleEnter(History *history, bool empty) {
	auto &state = Queues();
	const auto now = crl::now();
	const auto since = std::exchange(state.lastEnter, now);
	if (!history
		|| !empty
		|| !DoubleEnterSend()
		|| !QueueBehindMedia()
		|| (now - since > QApplication::doubleClickInterval())) {
		return false;
	}
	const auto session = &history->session();
	const auto i = state.sessions.find(session);
	if (i == end(state.sessions)) {
		return false;
	}
	auto &held = i->second.held;
	auto taken = std::vector<Held>();
	for (auto j = begin(held); j != end(held);) {
		if (j->history == history && j->at >= since) {
			taken.push_back(std::move(*j));
			j = held.erase(j);
		} else {
			++j;
		}
	}
	if (taken.empty()) {
		return false;
	}
	state.lastEnter = 0;
	state.releasing = true;
	for (const auto &entry : taken) {
		if (AnyAlive(entry)) {
			entry.send();
		}
	}
	state.releasing = false;
	Schedule(session);
	return true;
}

bool IsHeldBehindMedia(not_null<HistoryItem*> item) {
	return FindHeld(FindQueue(&item->history()->session()), item) != nullptr;
}

QString HeldBehindMediaText(not_null<HistoryItem*> item) {
	const auto queue = FindQueue(&item->history()->session());
	const auto entry = FindHeld(queue, item);
	if (!entry) {
		return QString();
	}
	const auto blocker = Blocker(
		entry->history,
		entry->ids,
		entry->reply,
		queue);
	const auto name = !blocker
		? Lower(u"earlier messages"_q)
		: IsSendingMedia(queue, blocker)
		? MediaName(blocker)
		: Lower(u"an earlier message"_q);
	return Lower(u"Queued, waiting for %1"_q).arg(name);
}

void AddSendHeldNowAction(not_null<Ui::PopupMenu*> menu, HistoryItem *item) {
	if (!item || !IsHeldBehindMedia(item)) {
		return;
	}
	const auto session = &item->history()->session();
	const auto id = item->fullId();
	menu->addAction(tr::lng_context_send_now_msg(tr::now), [=] {
		SendHeldNow(session, id);
	}, &st::menuIconSend);
}

rpl::producer<QString> WithHeldLossWarning(
		not_null<Main::Session*> session,
		rpl::producer<QString> text) {
	auto count = 0;
	if (const auto queue = FindQueue(session)) {
		const auto &owner = session->data();
		for (const auto &entry : queue->held) {
			for (const auto &id : entry.ids) {
				if (owner.message(id)) {
					++count;
				}
			}
		}
	}
	if (!count) {
		return text;
	}
	const auto warning = Lower(Plural(
		u"%1 queued message will be lost."_q,
		u"%1 queued messages will be lost."_q,
		count)).arg(count);
	return std::move(text) | rpl::map([=](const QString &text) {
		return text + u"\n\n"_q + warning;
	});
}

} // namespace Tele
