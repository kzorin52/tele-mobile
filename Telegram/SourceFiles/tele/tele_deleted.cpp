#include "tele/tele_deleted.h"

#include "base/call_delayed.h"
#include "base/unixtime.h"
#include "core/application.h"
#include "data/data_channel.h"
#include "data/data_histories.h"
#include "data/data_forum.h"
#include "data/data_forum_topic.h"
#include "data/data_groups.h"
#include "data/data_media_types.h"
#include "data/data_session.h"
#include "data/data_user.h"
#include "data/data_saved_sublist.h"
#include "history/history.h"
#include "history/history_item.h"
#include "history/history_item_helpers.h"
#include "history/view/history_view_element.h"
#include "history/history_unread_things.h"
#include "ui/chat/chat_style.h"
#include "ui/painter.h"
#include "main/main_session.h"
#include "window/notifications_manager.h"
#include "tele/scripting/tele_script_hooks.h"
#include "tele/scripting/tele_script_local.h"
#include "tele/tele_drafts_section.h"
#include "tele/tele_kept_chats.h"
#include "tele/tele_kept_store.h"
#include "tele/tele_options.h"
#include "tele/tele_recover_forwarded.h"
#include "tele/tele_shot_sharp.h"
#include "styles/style_chat.h"
#include "styles/style_menu_icons.h"

namespace Tele {
namespace {

constexpr auto kFadeOpacity = 0.5;
constexpr auto kExpiryMargin = TimeId(60);
constexpr auto kExpiryCheckLimit = TimeId(86400);

using Items = base::flat_map<MsgId, not_null<HistoryItem*>>;
using Marks = base::flat_map<
	not_null<Main::Session*>,
	base::flat_map<not_null<History*>, base::flat_set<MsgId>>>;

auto ServerCleanups = 0;

struct Icon {
	QImage image;
	QRgb color = 0;
	int size = 0;
};

struct State {
	State();

	base::flat_map<
		not_null<Main::Session*>,
		base::flat_map<not_null<History*>, Items>> sessions;
	Marks withChat;
	Marks inferred;
	base::flat_map<
		not_null<Main::Session*>,
		base::flat_set<not_null<const HistoryItem*>>> restored;
	Icon icon;
	rpl::event_stream<not_null<History*>> changes;
	rpl::event_stream<KeptDeletedEvent> added;
	rpl::lifetime lifetime;
};

[[nodiscard]] State &Get() {
	static State state;
	return state;
}

[[nodiscard]] const Data::Group *FindGroup(
		not_null<const HistoryItem*> item) {
	return item->history()->owner().groups().find(item);
}

void RefreshViews(not_null<const HistoryItem*> item) {
	const auto owner = &item->history()->owner();
	owner->requestItemViewRefresh(item);
	if (const auto group = FindGroup(item)) {
		const auto leader = group->items.front();
		if (leader != item) {
			owner->requestItemViewRefresh(leader);
		}
	}
}

void RefreshAll() {
	for (const auto &[session, histories] : Get().sessions) {
		for (const auto &[history, items] : histories) {
			for (const auto &[id, item] : items) {
				RefreshViews(item);
			}
		}
	}
}

void LeaveLists(not_null<HistoryItem*> item) {
	if (const auto thread = item->maybeNotificationThread()) {
		thread->removeNotification(item);
	}
	if (CanHoldItemNotification(item)) {
		Core::App().notifications().clearFromItem(item);
	}
	const auto history = item->history();
	const auto topic = item->topic();
	if (item->isUnreadMention()) {
		history->unreadMentions().erase(item->id);
		if (topic) {
			topic->unreadMentions().erase(item->id);
		}
	}
	if (item->hasUnreadReaction()) {
		history->unreadReactions().erase(item->id);
		if (topic) {
			topic->unreadReactions().erase(item->id);
		} else if (const auto sublist = item->savedSublist()) {
			sublist->unreadReactions().erase(item->id);
		}
	}
	if (item->hasUnreadPollVote()) {
		history->unreadPollVotes().erase(item->id);
		if (topic) {
			topic->unreadPollVotes().erase(item->id);
		}
	}
	if (topic) {
		topic->applyItemRemoved(item->id);
	}
	if (const auto sublist = item->savedSublist()) {
		sublist->applyItemRemoved(item->id);
	}
}

void LeaveLists(const std::vector<not_null<HistoryItem*>> &items) {
	auto histories = base::flat_set<not_null<History*>>();
	auto topics = base::flat_set<not_null<Data::ForumTopic*>>();
	for (const auto &item : items) {
		const auto history = item->history();
		const auto unread = !item->out() && item->unread(history);
		if (unread
			|| history->lastMessage() == item
			|| history->chatListMessage() == item) {
			histories.emplace(history);
		}
		if (const auto topic = item->topic(); topic && unread) {
			topics.emplace(topic);
		}
		LeaveLists(item);
	}
	for (const auto &history : histories) {
		history->owner().histories().requestDialogEntry(history);
	}
	for (const auto &topic : topics) {
		topic->forum()->requestTopic(topic->rootId());
	}
}

void LeaveAllLists() {
	auto items = std::vector<not_null<HistoryItem*>>();
	for (const auto &[session, histories] : Get().sessions) {
		for (const auto &[history, kept] : histories) {
			for (const auto &[id, item] : kept) {
				items.push_back(item);
			}
		}
	}
	LeaveLists(items);
}

State::State() {
	DeletedTrashIconValue(
	) | rpl::skip(1) | rpl::on_next([] {
		RefreshAll();
	}, lifetime);
	DeletedOutOfListsValue(
	) | rpl::skip(1) | rpl::filter(
		rpl::mappers::_1
	) | rpl::on_next([] {
		LeaveAllLists();
	}, lifetime);
}

[[nodiscard]] const base::flat_set<MsgId> *FindMarks(
		const Marks &all,
		not_null<History*> history) {
	const auto i = all.find(not_null<Main::Session*>(&history->session()));
	if (i == end(all)) {
		return nullptr;
	}
	const auto j = i->second.find(history);
	return (j != end(i->second)) ? &j->second : nullptr;
}

void ForgetMark(
		Marks &all,
		not_null<Main::Session*> session,
		not_null<History*> history,
		MsgId id) {
	const auto i = all.find(session);
	if (i == end(all)) {
		return;
	}
	const auto j = i->second.find(history);
	if (j == end(i->second)) {
		return;
	}
	j->second.remove(id);
	if (j->second.empty()) {
		i->second.erase(j);
		if (i->second.empty()) {
			all.erase(i);
		}
	}
}

void Forget(
		not_null<Main::Session*> session,
		not_null<const HistoryItem*> item) {
	auto &sessions = Get().sessions;
	const auto i = sessions.find(session);
	if (i == end(sessions)) {
		return;
	}
	const auto history = item->history();
	const auto j = i->second.find(history);
	if (j == end(i->second)) {
		return;
	}
	const auto k = j->second.find(item->id);
	if (k == end(j->second) || k->second.get() != item.get()) {
		return;
	}
	j->second.erase(k);
	if (j->second.empty()) {
		i->second.erase(j);
	}
	if (const auto r = Get().restored.find(session)
		; r != end(Get().restored)) {
		r->second.remove(item);
	}
	ForgetMark(Get().withChat, session, history, item->id);
	ForgetMark(Get().inferred, session, history, item->id);
	ForgetKeptDeleted(item);
	Get().changes.fire_copy(history);
}

[[nodiscard]] base::flat_map<not_null<History*>, Items> &SessionItems(
		not_null<Main::Session*> session) {
	auto &sessions = Get().sessions;
	if (const auto i = sessions.find(session); i != end(sessions)) {
		return i->second;
	}
	session->data().itemRemoved(
	) | rpl::on_next([=](not_null<const HistoryItem*> item) {
		Forget(session, item);
	}, session->lifetime());
	session->data().sessionDataAboutToBeCleared(
	) | rpl::on_next([=] {
		Get().sessions.remove(session);
		Get().withChat.remove(session);
		Get().inferred.remove(session);
		Get().restored.remove(session);
	}, session->lifetime());
	session->lifetime().add([=] {
		Get().sessions.remove(session);
		Get().withChat.remove(session);
		Get().inferred.remove(session);
		Get().restored.remove(session);
	});
	return sessions[session];
}

[[nodiscard]] const Items *Find(not_null<History*> history) {
	auto &sessions = Get().sessions;
	const auto session = not_null<Main::Session*>(&history->session());
	const auto i = sessions.find(session);
	if (i == end(sessions)) {
		return nullptr;
	}
	const auto j = i->second.find(history);
	return (j != end(i->second)) ? &j->second : nullptr;
}

[[nodiscard]] bool HidesDeletedMark(not_null<const HistoryItem*> item) {
	return KeptWithChat(item) && InKeptThread(item);
}

[[nodiscard]] bool MarkedDeleted(not_null<const HistoryItem*> item) {
	return IsKeptDeleted(item) && !HidesDeletedMark(item);
}

[[nodiscard]] bool WholeDeleted(not_null<const HistoryItem*> item) {
	if (const auto group = FindGroup(item)) {
		return ranges::all_of(group->items, [](not_null<HistoryItem*> part) {
			return MarkedDeleted(part);
		});
	}
	return MarkedDeleted(item);
}

[[nodiscard]] bool PartDeleted(not_null<const HistoryItem*> item) {
	return MarkedDeleted(item) && !WholeDeleted(item);
}

[[nodiscard]] bool ExpiresSoon(not_null<HistoryItem*> item) {
	const auto expires = item->ttlDestroyAt();
	return expires && (expires <= base::unixtime::now() + kExpiryMargin);
}

[[nodiscard]] bool Keepable(not_null<HistoryItem*> item) {
	const auto media = item->media();
	return item->isRegular()
		&& !item->isSending()
		&& !item->hasFailed()
		&& !item->isSponsored()
		&& !ExpiresSoon(item)
		&& !(media && media->ttlSeconds());
}

void ScheduleExpiry(
		not_null<Main::Session*> session,
		FullMsgId id,
		TimeId expires) {
	const auto left = expires - base::unixtime::now();
	const auto wait = std::clamp(left, TimeId(1), kExpiryCheckLimit);
	base::call_delayed(crl::time(wait) * 1000, session, [=] {
		if (expires > base::unixtime::now()) {
			ScheduleExpiry(session, id, expires);
		} else if (const auto item = session->data().message(id)) {
			if (IsKeptDeleted(item)) {
				session->data().destroyMessageWithCacheCleanup(item);
			}
		}
	});
}

[[nodiscard]] bool WantedIn(not_null<History*> history) {
	const auto peer = history->peer;
	if (peer->isSelf()) {
		return KeepDeletedSaved();
	}
	const auto user = peer->asUser();
	return !user || !user->isBot() || KeepDeletedBots();
}

[[nodiscard]] bool Wanted(not_null<HistoryItem*> item) {
	return WantedIn(item->history());
}

[[nodiscard]] HistoryItem *FirstLoaded(not_null<History*> history) {
	for (const auto &block : history->blocks) {
		for (const auto &view : block->messages) {
			if (view->data()->isRegular()) {
				return view->data().get();
			}
		}
	}
	return nullptr;
}

[[nodiscard]] HistoryItem *LastLoaded(not_null<History*> history) {
	for (const auto &block : ranges::views::reverse(history->blocks)) {
		for (const auto &view : ranges::views::reverse(block->messages)) {
			if (view->data()->isRegular()) {
				return view->data().get();
			}
		}
	}
	return nullptr;
}

[[nodiscard]] int IconSize() {
	return st::msgDateFont->height;
}

void Keep(
		std::vector<not_null<HistoryItem*>> &items,
		bool own,
		bool withChat,
		bool inferred = false) {
	if (!KeepDeletedMessages() || (own && !KeepDeletedOwn())) {
		return;
	}
	auto kept = std::vector<not_null<HistoryItem*>>();
	items.erase(ranges::remove_if(items, [&](not_null<HistoryItem*> item) {
		if (!Keepable(item)
			|| !Wanted(item)
			|| (own && IsKeptDeleted(item))) {
			return false;
		}
		const auto history = item->history();
		const auto session = not_null<Main::Session*>(&history->session());
		SessionItems(session)[history].emplace(item->id, item);
		if (withChat) {
			Get().withChat[session][history].emplace(item->id);
		}
		if (inferred) {
			Get().inferred[session][history].emplace(item->id);
		} else {
			ForgetMark(Get().inferred, session, history, item->id);
		}
		StoreKeptDeleted(item, own, withChat, inferred);
		kept.push_back(item);
		return true;
	}), end(items));
	auto histories = base::flat_set<not_null<History*>>();
	for (const auto &item : kept) {
		if (!inferred && item->isPinned()) {
			item->setIsPinned(false);
		}
		RefreshViews(item);
		histories.emplace(item->history());
	}
	for (const auto &history : histories) {
		Get().changes.fire_copy(history);
	}
	if (inferred) {
		return;
	}
	if (DeletedOutOfLists()) {
		LeaveLists(kept);
	}
	if (!own) {
		KeptChatsItemsDeleted(kept);
	}
	if (!kept.empty()) {
		Get().added.fire({ .items = kept, .own = own });
	}
}

void Restore(not_null<History*> history) {
	if (!KeepDeletedMessages() || !WantedIn(history)) {
		return;
	}
	const auto restored = RestoreKeptDeleted(history, KeepDeletedOwn());
	if (restored.empty()) {
		return;
	}
	const auto session = not_null<Main::Session*>(&history->session());
	auto &items = SessionItems(session)[history];
	auto &fromDisk = Get().restored[session];
	for (const auto &[item, withChat, expires, inferred] : restored) {
		items.emplace(item->id, item);
		fromDisk.emplace(item);
		if (withChat) {
			Get().withChat[session][history].emplace(item->id);
		}
		if (inferred) {
			Get().inferred[session][history].emplace(item->id);
		}
		if (expires) {
			ScheduleExpiry(session, item->fullId(), expires);
		}
	}
	Get().changes.fire_copy(history);
}

} // namespace

void KeepDeleted(std::vector<not_null<HistoryItem*>> &items) {
	Keep(items, false, false);
}

void KeepOwnDeleted(std::vector<not_null<HistoryItem*>> &items) {
	Keep(items, true, false);
}

void KeepWithChat(std::vector<not_null<HistoryItem*>> &items, bool own) {
	Keep(items, own, true);
}

void MarkKeptWithChat(
		not_null<History*> history,
		const std::vector<MsgId> &ids) {
	Restore(history);
	const auto kept = Find(history);
	if (!kept) {
		return;
	}
	auto marked = std::vector<not_null<HistoryItem*>>();
	for (const auto &id : ids) {
		const auto i = kept->find(id);
		if (i != end(*kept) && !KeptWithChat(i->second)) {
			marked.push_back(i->second);
		}
	}
	if (marked.empty()) {
		return;
	}
	const auto session = not_null<Main::Session*>(&history->session());
	auto &set = Get().withChat[session][history];
	for (const auto &item : marked) {
		set.emplace(item->id);
		MarkKeptDeletedWithChat(session, item->fullId());
		RefreshViews(item);
	}
	Get().changes.fire_copy(history);
}

void KeepRecovered(std::vector<not_null<HistoryItem*>> &items) {
	if (!KeepDeletedMessages()) {
		return;
	}
	auto histories = base::flat_set<not_null<History*>>();
	items.erase(ranges::remove_if(items, [&](not_null<HistoryItem*> item) {
		if (!Keepable(item) || !Wanted(item)) {
			return false;
		}
		const auto history = item->history();
		SessionItems(&history->session())[history].emplace(item->id, item);
		StoreKeptDeleted(item, false);
		histories.emplace(history);
		return true;
	}), end(items));
	for (const auto &history : histories) {
		Get().changes.fire_copy(history);
	}
}

void UnkeepDeleted(not_null<HistoryItem*> item) {
	if (!IsKeptDeleted(item)) {
		return;
	}
	Forget(&item->history()->session(), item);
	RefreshViews(item);
}

bool IsKeptDeleted(not_null<const HistoryItem*> item) {
	if (Get().sessions.empty()) {
		return false;
	}
	const auto items = Find(item->history());
	if (!items) {
		return false;
	}
	const auto i = items->find(item->id);
	return (i != end(*items)) && (i->second.get() == item.get());
}

bool KeptWithChat(not_null<const HistoryItem*> item) {
	const auto &all = Get().withChat;
	if (all.empty() || !IsKeptDeleted(item)) {
		return false;
	}
	const auto history = item->history();
	const auto i = all.find(not_null<Main::Session*>(&history->session()));
	if (i == end(all)) {
		return false;
	}
	const auto j = i->second.find(history);
	return (j != end(i->second)) && j->second.contains(item->id);
}

bool KeptInferred(not_null<const HistoryItem*> item) {
	if (!IsKeptDeleted(item)) {
		return false;
	}
	const auto marks = FindMarks(Get().inferred, item->history());
	return marks && marks->contains(item->id);
}

bool LeftOutOfLists(not_null<const HistoryItem*> item) {
	return DeletedOutOfLists() && IsKeptDeleted(item);
}

std::optional<HistoryItem*> LastListedMessage(
		not_null<const History*> history) {
	if (!DeletedOutOfLists() || Get().sessions.empty()) {
		return std::nullopt;
	}
	const auto kept = Find(const_cast<History*>(history.get()));
	if (!kept || kept->empty()) {
		return std::nullopt;
	}
	for (const auto &block : ranges::views::reverse(history->blocks)) {
		for (const auto &view : ranges::views::reverse(block->messages)) {
			const auto item = view->data();
			const auto i = kept->find(item->id);
			if (i == end(*kept) || i->second.get() != item.get()) {
				return item.get();
			}
		}
	}
	return nullptr;
}

bool DeletedIconShown(not_null<const HistoryItem*> item) {
	return DeletedTrashIcon() && WholeDeleted(item);
}

int DeletedIconWidth() {
	return IconSize() + style::ConvertScale(1);
}

int PaintDeletedIcon(QPainter &p, int right, int top) {
	const auto size = IconSize();
	const auto ratio = ShotPixelRatio();
	const auto color = p.pen().color();
	auto &icon = Get().icon;
	if (icon.image.isNull()
		|| icon.color != color.rgba()
		|| icon.size != size * ratio) {
		icon.color = color.rgba();
		icon.size = size * ratio;
		icon.image = st::menuIconDelete.instance(
			color,
			std::max(int(style::kScaleMax), style::Scale() * ratio),
			true
		).scaled(
			icon.size,
			icon.size,
			Qt::IgnoreAspectRatio,
			Qt::SmoothTransformation);
		icon.image.setDevicePixelRatio(ratio);
	}
	right -= DeletedIconWidth();
	p.drawImage(
		right,
		top + (st::msgDateFont->height - size) / 2,
		icon.image);
	return right;
}

void PaintDeletedServiceIcon(
		QPainter &p,
		const Ui::ChatPaintContext &context,
		not_null<const HistoryView::Element*> view,
		QRect geometry) {
	if (!DeletedIconShown(view->data())) {
		return;
	}
	const auto size = st::msgServicePadding.top()
		+ st::msgServiceFont->height
		+ st::msgServicePadding.bottom();
	const auto skip = st::msgServiceMargin.top();
	const auto after = geometry.x() + geometry.width() + skip;
	const auto rect = QRect(
		((after + size <= view->width())
			? after
			: std::max(geometry.x() - skip - size, 0)),
		geometry.y(),
		size,
		size);
	{
		auto hq = PainterHighQualityEnabler(p);
		p.setPen(Qt::NoPen);
		p.setBrush(context.st->msgServiceBg());
		p.drawEllipse(rect);
	}
	const auto icon = IconSize();
	p.setPen(context.st->msgServiceFg());
	PaintDeletedIcon(
		p,
		rect.x() + (rect.width() - icon) / 2 + DeletedIconWidth(),
		rect.y() + (rect.height() - icon) / 2);
}

std::vector<not_null<HistoryItem*>> WithKeptDeleted(
		not_null<History*> history,
		std::vector<not_null<HistoryItem*>> items,
		bool older) {
	Restore(history);
	const auto kept = Find(history);
	if (!kept) {
		return items;
	}
	const auto first = FirstLoaded(history);
	const auto last = LastLoaded(history);
	auto from = MsgId(0);
	auto till = ServerMaxMsgId;
	if (items.empty()) {
		if (older && first) {
			till = first->id;
		} else if (!older && last) {
			from = last->id;
		}
	} else {
		auto lo = items.front()->id;
		auto hi = items.front()->id;
		for (const auto &item : items) {
			lo = std::min(lo, item->id);
			hi = std::max(hi, item->id);
		}
		const auto newest = history->lastMessage();
		const auto bottom = newest && (newest->id <= hi);
		from = (!older && last) ? last->id : MsgId(lo.bare - 1);
		till = (older && first)
			? first->id
			: bottom
			? ServerMaxMsgId
			: MsgId(hi.bare + 1);
	}
	auto present = base::flat_set<MsgId>();
	present.reserve(items.size());
	for (const auto &item : items) {
		present.emplace(item->id);
	}
	auto add = std::vector<not_null<HistoryItem*>>();
	for (const auto &[id, item] : *kept) {
		if (id > from
			&& id < till
			&& !item->mainView()
			&& !present.contains(id)) {
			add.push_back(item);
		}
	}
	if (add.empty()) {
		return items;
	}
	items.insert(end(items), begin(add), end(add));
	ranges::stable_sort(items, [](
			not_null<HistoryItem*> a,
			not_null<HistoryItem*> b) {
		return a->id < b->id;
	});
	return items;
}

void KeepMissingFromSlice(
		not_null<History*> history,
		const QVector<MTPMessage> &slice,
		const std::unordered_set<std::unique_ptr<HistoryItem>> &loaded) {
	if (const auto marks = FindMarks(Get().inferred, history)) {
		auto present = std::vector<not_null<HistoryItem*>>();
		for (const auto &message : slice) {
			const auto id = IdFromMessage(message);
			if (message.type() != mtpc_messageEmpty && marks->contains(id)) {
				if (const auto item = history->owner().message(
						history->peer->id,
						id)) {
					present.push_back(item);
				}
			}
		}
		for (const auto &item : present) {
			UnkeepDeleted(item);
		}
	}
	if (slice.size() < 2
		|| !KeepDeletedMessages()
		|| !WantedIn(history)
		|| history->peer->isMonoforum()
		|| Scripting::RewritesResults(
			&history->session(),
			"messages.getHistory")) {
		return;
	}
	auto present = base::flat_set<MsgId>();
	present.reserve(slice.size());
	for (const auto &message : slice) {
		present.emplace(IdFromMessage(message));
	}
	const auto from = present.front();
	const auto till = present.back();
	const auto channel = history->peer->asChannel();
	const auto cleared = channel ? channel->availableMinId() : MsgId();
	auto missing = std::vector<not_null<HistoryItem*>>();
	for (const auto &item : loaded) {
		const auto id = item->id;
		if (id > from
			&& id < till
			&& id > cleared
			&& item->isRegular()
			&& !present.contains(id)
			&& !IsKeptDeleted(item.get())
			&& !Scripting::IsScriptLocal(item.get())
			&& !RecoveredFrom(item.get())) {
			missing.push_back(item.get());
		}
	}
	if (!missing.empty()) {
		Keep(missing, false, false, true);
	}
}

int AddKeptToSlice(
		not_null<History*> history,
		std::vector<FullMsgId> &ids,
		const std::vector<MsgId> &list,
		int windowFrom,
		int windowTill,
		bool loadedFromStart,
		bool loadedTillEnd,
		Fn<bool(not_null<const HistoryItem*>)> belongs) {
	if (!KeepDeletedMessages() || !WantedIn(history)) {
		return 0;
	} else if (windowFrom >= windowTill
		&& !(list.empty() && loadedFromStart && loadedTillEnd)) {
		return 0;
	}
	const auto after = (windowTill == int(list.size()) && loadedFromStart)
		? MsgId(0)
		: list[windowTill - 1];
	const auto before = (windowFrom == 0 && loadedTillEnd)
		? ServerMaxMsgId
		: list[windowFrom];
	Restore(history);
	const auto kept = Find(history);
	if (!kept) {
		return 0;
	}
	auto present = base::flat_set<MsgId>();
	present.reserve(ids.size());
	for (const auto &id : ids) {
		present.emplace(id.msg);
	}
	auto add = std::vector<FullMsgId>();
	for (auto i = kept->upper_bound(after)
		; i != end(*kept) && i->first < before
		; ++i) {
		const auto item = i->second;
		if (belongs(item) && !present.contains(i->first)) {
			add.push_back(item->fullId());
		}
	}
	if (add.empty()) {
		return 0;
	}
	ids.insert(end(ids), begin(add), end(add));
	ranges::stable_sort(ids, [](const FullMsgId &a, const FullMsgId &b) {
		return a.msg > b.msg;
	});
	return int(add.size());
}

bool SparesKeptOnMinId(MsgId was, MsgId now) {
	return KeepDeletedMessages() && (now > 0) && (now <= was);
}

void ClearUpTillFromServer(
		not_null<History*> history,
		MsgId availableMinId,
		bool spareKept) {
	if (!spareKept) {
		ForgetKeptDeletedBelow(
			&history->session(),
			history->peer->id,
			availableMinId);
		history->clearUpTill(availableMinId);
		return;
	}
	++ServerCleanups;
	const auto guard = gsl::finally([] { --ServerCleanups; });
	history->clearUpTill(availableMinId);
}

bool SparingKeptInCleanup() {
	return (ServerCleanups > 0);
}

bool SparedFromCleanup(not_null<const HistoryItem*> item) {
	return (ServerCleanups > 0)
		&& KeepDeletedMessages()
		&& IsKeptDeleted(item);
}

void ClearKeptHistory(not_null<History*> history) {
	ForgetKeptDeletedBelow(
		&history->session(),
		history->peer->id,
		ServerMaxMsgId);
	const auto kept = Find(history);
	if (!kept || kept->empty()) {
		return;
	}
	auto items = std::vector<not_null<HistoryItem*>>();
	items.reserve(kept->size());
	for (const auto &[id, item] : *kept) {
		items.push_back(item);
	}
	history->owner().notifyItemsAboutToBeDestroyed(items);
	for (const auto &item : items) {
		item->destroy();
	}
}

bool RestoredFromDisk(not_null<const HistoryItem*> item) {
	const auto &all = Get().restored;
	const auto i = all.find(
		not_null<Main::Session*>(&item->history()->session()));
	return (i != end(all)) && i->second.contains(item);
}

std::vector<not_null<HistoryItem*>> KeptDeletedItems(
		not_null<History*> history) {
	Restore(history);
	auto result = std::vector<not_null<HistoryItem*>>();
	if (const auto kept = Find(history)) {
		result.reserve(kept->size());
		for (const auto &[id, item] : *kept) {
			result.push_back(item);
		}
	}
	return result;
}

int KeptDeletedCount(not_null<History*> history) {
	Restore(history);
	const auto kept = Find(history);
	return kept ? int(kept->size()) : 0;
}

std::vector<not_null<HistoryItem*>> ListedDeletedItems(
		not_null<History*> history) {
	auto result = KeptDeletedItems(history);
	result.erase(ranges::remove_if(result, [](not_null<HistoryItem*> item) {
		return KeptWithChat(item);
	}), end(result));
	return result;
}

int ListedDeletedCount(not_null<History*> history) {
	Restore(history);
	const auto kept = Find(history);
	if (!kept) {
		return 0;
	}
	return int(ranges::count_if(*kept, [](const auto &pair) {
		return !KeptWithChat(pair.second);
	}));
}

rpl::producer<> KeptDeletedChanges(not_null<History*> history) {
	return Get().changes.events(
	) | rpl::filter(
		rpl::mappers::_1 == history
	) | rpl::to_empty;
}

void ClearKeptDeleted(not_null<History*> history) {
	const auto kept = Find(history);
	if (!kept) {
		return;
	}
	auto ids = MessageIdsList();
	ids.reserve(kept->size());
	for (const auto &[id, item] : *kept) {
		ids.push_back(item->fullId());
	}
	history->owner().histories().deleteMessages(ids, false);
}

void ClearListedDeleted(not_null<History*> history) {
	auto ids = MessageIdsList();
	for (const auto &item : ListedDeletedItems(history)) {
		ids.push_back(item->fullId());
	}
	if (!ids.empty()) {
		history->owner().histories().deleteMessages(ids, false);
	}
}

void RefreshKeptWithChat(not_null<History*> history) {
	const auto kept = Find(history);
	if (!kept) {
		return;
	}
	auto items = std::vector<not_null<HistoryItem*>>();
	for (const auto &[id, item] : *kept) {
		if (KeptWithChat(item)) {
			items.push_back(item);
		}
	}
	for (const auto &item : items) {
		RefreshViews(item);
	}
}

rpl::producer<KeptDeletedEvent> KeptDeletedAdded() {
	return Get().added.events();
}

DeletedFade::DeletedFade(
		QPainter &p,
		not_null<const HistoryView::Element*> view) {
	const auto item = view->data();
	if ((!DeletedTrashIcon() && WholeDeleted(item))
		|| IsFadedDraftItem(item)) {
		_painter = &p;
		_opacity = p.opacity();
		p.setOpacity(_opacity * kFadeOpacity);
	}
}

DeletedFade::~DeletedFade() {
	if (_painter) {
		_painter->setOpacity(_opacity);
	}
}

DeletedPartFade::DeletedPartFade(
		QPainter &p,
		not_null<const HistoryItem*> item) {
	if (!DeletedTrashIcon() && PartDeleted(item)) {
		_painter = &p;
		_opacity = p.opacity();
		p.setOpacity(_opacity * kFadeOpacity);
	}
}

DeletedPartFade::~DeletedPartFade() {
	if (_painter) {
		_painter->setOpacity(_opacity);
	}
}

void PaintDeletedPartIcon(
		QPainter &p,
		not_null<const HistoryItem*> item,
		QRect geometry) {
	if (!DeletedTrashIcon() || !PartDeleted(item)) {
		return;
	}
	const auto padding = st::msgDateImgPadding;
	const auto size = IconSize();
	const auto badge = QRect(
		(geometry.x()
			+ geometry.width()
			- st::msgDateImgDelta
			- size
			- padding.x() * 2),
		geometry.y() + st::msgDateImgDelta,
		size + padding.x() * 2,
		st::msgDateFont->height + padding.y() * 2);
	{
		auto hq = PainterHighQualityEnabler(p);
		p.setPen(Qt::NoPen);
		p.setBrush(st::msgDateImgBg);
		const auto radius = badge.height() / 2.;
		p.drawRoundedRect(badge, radius, radius);
	}
	p.setPen(st::msgDateImgFg);
	PaintDeletedIcon(
		p,
		badge.x() + padding.x() + DeletedIconWidth(),
		badge.y() + padding.y());
}

} // namespace Tele
