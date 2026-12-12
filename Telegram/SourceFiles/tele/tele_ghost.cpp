#include "tele/tele_ghost.h"

#include "api/api_common.h"
#include "api/api_updates.h"
#include "apiwrap.h"
#include "base/timer.h"
#include "base/unixtime.h"
#include "core/application.h"
#include "core/core_settings.h"
#include "data/components/ephemeral_messages.h"
#include "data/data_changes.h"
#include "data/data_channel.h"
#include "data/data_forum_topic.h"
#include "data/data_message_reactions.h"
#include "data/data_peer.h"
#include "data/data_saved_sublist.h"
#include "data/data_session.h"
#include "data/data_history_messages.h"
#include "data/data_user.h"
#include "history/history.h"
#include "history/history_item.h"
#include "main/main_account.h"
#include "main/main_domain.h"
#include "main/main_session.h"
#include "mtproto/mtp_instance.h"
#include "settings/settings_common.h"
#include "tele/tele_deleted.h"
#include "tele/tele_ghost_pending.h"
#include "tele/tele_lowercase.h"
#include "tele/tele_menu_apply.h"
#include "tele/tele_options.h"
#include "ui/chat/attach/attach_prepare.h"
#include "ui/widgets/buttons.h"
#include "ui/widgets/menu/menu_add_action_callback.h"
#include "ui/widgets/menu/menu_toggle.h"
#include "ui/widgets/popup_menu.h"
#include "ui/wrap/vertical_layout.h"
#include "styles/style_media_player.h"
#include "styles/style_menu_icons.h"
#include "styles/style_window.h"

namespace Tele {
namespace {

template <typename Callback>
void EnumerateSessions(Callback &&callback) {
	if (!Core::IsAppLaunched()) {
		return;
	}
	for (const auto &[index, account] : Core::App().domain().accounts()) {
		if (const auto session = account->maybeSession()) {
			callback(not_null<Main::Session*>(session));
		}
	}
}

constexpr auto kLateOfflineDelay = crl::time(700);
constexpr auto kLastOfflineDelay = crl::time(2000);
constexpr auto kTestBit = BareId(1) << 63;
constexpr auto kChannelShift = int64(1000000000000LL);
constexpr auto kScheduleDelay = TimeId(12);
constexpr auto kScheduleProxyDelay = TimeId(15);

using Key = BareId;

struct State {
	State();

	base::flat_map<Key, GhostOverride> overrides;
	rpl::event_stream<> changes;
	rpl::lifetime lifetime;
};

[[nodiscard]] Key MakeKey(PeerId id, bool test) {
	return id.value | (test ? kTestBit : Key());
}

[[nodiscard]] Key PeerKey(not_null<PeerData*> peer) {
	return MakeKey(peer->id, peer->session().isTestMode());
}

[[nodiscard]] PeerId KeyPeer(Key key) {
	return PeerId(key & ~kTestBit);
}

[[nodiscard]] PeerId ParseBotApiId(const QString &text) {
	auto ok = false;
	const auto id = text.toLongLong(&ok);
	if (!ok || !id) {
		return PeerId();
	} else if (id > 0) {
		return peerFromUser(UserId(uint64(id)));
	} else if (id > -kChannelShift) {
		return peerFromChat(ChatId(uint64(-id)));
	}
	return peerFromChannel(ChannelId(uint64(-id - kChannelShift)));
}

[[nodiscard]] QString BotApiId(PeerId id) {
	const auto bare = int64(id.value & PeerId::kChatTypeMask);
	return QString::number(peerIsChat(id)
		? -bare
		: peerIsChannel(id)
		? -(kChannelShift + bare)
		: bare);
}

[[nodiscard]] base::flat_map<Key, GhostOverride> Parse(
		const QString &value) {
	auto result = base::flat_map<Key, GhostOverride>();
	for (const auto &part : value.split(QChar(','), Qt::SkipEmptyParts)) {
		auto entry = part.trimmed();
		const auto test = entry.startsWith(u"test:"_q);
		if (test) {
			entry = entry.mid(5);
		}
		const auto pair = entry.split(QChar('='));
		if (pair.size() != 2) {
			continue;
		}
		const auto text = pair[1].trimmed();
		const auto mode = (text == u"always"_q)
			? GhostOverride::Always
			: (text == u"never"_q)
			? GhostOverride::Never
			: GhostOverride::Default;
		const auto id = ParseBotApiId(pair[0].trimmed());
		if (id && mode != GhostOverride::Default) {
			result[MakeKey(id, test)] = mode;
		}
	}
	return result;
}

[[nodiscard]] QString Serialize(
		const base::flat_map<Key, GhostOverride> &overrides) {
	auto list = QStringList();
	list.reserve(int(overrides.size()));
	for (const auto &[key, mode] : overrides) {
		const auto id = BotApiId(KeyPeer(key));
		const auto text = (mode == GhostOverride::Always)
			? u"always"_q
			: u"never"_q;
		list.push_back(((key & kTestBit) ? u"test:"_q : QString())
			+ id
			+ '='
			+ text);
	}
	return list.join(QChar(','));
}

State::State() {
	GhostChatsValue(
	) | rpl::on_next([=](const QString &value) {
		overrides = Parse(value);
		changes.fire({});
	}, lifetime);

	GhostOnlineChanges(
	) | rpl::on_next([] {
		EnumerateSessions([](not_null<Main::Session*> session) {
			session->updates().updateOnline();
		});
	}, lifetime);
}

State &Get() {
	static State state;
	return state;
}

[[nodiscard]] bool Ghosted(not_null<PeerData*> peer) {
	switch (ChatGhostOverride(peer)) {
	case GhostOverride::Always: return true;
	case GhostOverride::Never: return false;
	case GhostOverride::Default: break;
	}
	return Ghost();
}

void SendRead(
		not_null<History*> history,
		MsgId rootId,
		PeerData *sublistPeer,
		MsgId tillId) {
	if (!IsServerMsgId(tillId)) {
		return;
	}
	const auto peer = history->peer;
	auto &api = peer->session().api();
	if (rootId) {
		api.request(MTPmessages_ReadDiscussion(
			peer->input(),
			MTP_int(rootId),
			MTP_int(tillId)
		)).send();
	} else if (sublistPeer) {
		api.request(MTPmessages_ReadSavedHistory(
			peer->input(),
			sublistPeer->input(),
			MTP_int(tillId)
		)).send();
	} else if (const auto channel = peer->asChannel()) {
		api.request(MTPchannels_ReadHistory(
			channel->inputChannel(),
			MTP_int(tillId)
		)).send();
	} else {
		api.request(MTPmessages_ReadHistory(
			peer->input(),
			MTP_int(tillId)
		)).done([=](const MTPmessages_AffectedMessages &result) {
			peer->session().api().applyAffectedMessages(peer, result);
		}).send();
	}
}

void MarkReadTill(not_null<HistoryItem*> item) {
	const auto history = item->history();
	if (history->isForum()) {
		SendRead(history, item->topicRootId(), nullptr, item->id);
	} else if (history->amMonoforumAdmin()) {
		if (const auto sublistPeerId = item->sublistPeerId()) {
			SendRead(
				history,
				0,
				history->owner().peer(sublistPeerId),
				item->id);
		}
	} else {
		SendRead(history, 0, nullptr, item->id);
	}
}

[[nodiscard]] MsgId LastServerId(not_null<History*> history) {
	if (history->lastServerMessageKnown()) {
		const auto last = history->lastServerMessage();
		return last ? last->id : MsgId();
	}
	return history->maxMsgId();
}

[[nodiscard]] TimeId ScheduleDelay() {
	return Core::App().settings().proxy().isEnabled()
		? kScheduleProxyDelay
		: kScheduleDelay;
}

[[nodiscard]] bool CanGhostSchedule(
		const Api::SendAction &action,
		const QString &caption) {
	const auto peer = action.history->peer;
	const auto &options = action.options;
	const auto &replyTo = action.replyTo;
	return GhostSchedule()
		&& Ghosted(peer)
		&& !options.scheduled
		&& !options.shortcutId
		&& !options.welcomeTemplate
		&& !options.suggest
		&& !options.price
		&& !options.ttlSeconds
		&& !options.stakeNanoTon
		&& !action.replaceMediaOf
		&& !replyTo.storyId
		&& !replyTo.monoforumPeerId
		&& (!replyTo.topicRootId || peer->isForum())
		&& !peer->isSelf()
		&& !peer->isBot()
		&& !peer->starsPerMessageChecked()
		&& !peer->session().ephemeralMessages().wouldSendMedia(
			peer,
			replyTo,
			caption);
}

using ReadReaction = std::pair<PeerId, Data::ReactionId>;
using ReadReactions = base::flat_map<
	FullMsgId,
	base::flat_set<ReadReaction>>;
using ReadReactionsMap = base::flat_map<
	not_null<Main::Session*>,
	ReadReactions>;

[[nodiscard]] ReadReactionsMap &LocalReadReactions() {
	static auto result = ReadReactionsMap();
	return result;
}

void RememberReadReactions(not_null<HistoryItem*> item) {
	auto pairs = base::flat_set<ReadReaction>();
	for (const auto &[id, list] : item->recentReactions()) {
		for (const auto &reaction : list) {
			if (!reaction.my) {
				pairs.emplace(reaction.peer->id, id);
			}
		}
	}
	if (pairs.empty()) {
		return;
	}
	const auto session = &item->history()->session();
	auto &map = LocalReadReactions();
	auto i = map.find(session);
	if (i == end(map)) {
		i = map.emplace(session, ReadReactions()).first;
		session->lifetime().add([=] {
			LocalReadReactions().remove(session);
		});
	}
	auto &already = i->second[item->fullId()];
	for (const auto &pair : pairs) {
		already.emplace(pair);
	}
}

[[nodiscard]] bool CountsAsActivity(mtpTypeId type) {
	switch (type) {
	case mtpc_messages_readHistory:
	case mtpc_channels_readHistory:
	case mtpc_messages_readDiscussion:
	case mtpc_messages_readSavedHistory:
	case mtpc_messages_readMessageContents:
	case mtpc_channels_readMessageContents:
	case mtpc_messages_readMentions:
	case mtpc_messages_readReactions:
	case mtpc_messages_readPollVotes:
	case mtpc_messages_readEncryptedHistory:
	case mtpc_stories_readStories:
	case mtpc_messages_sendMessage:
	case mtpc_messages_sendMedia:
	case mtpc_messages_sendMultiMedia:
	case mtpc_messages_sendInlineBotResult:
	case mtpc_messages_forwardMessages:
	case mtpc_messages_sendScheduledMessages:
	case mtpc_messages_sendQuickReplyMessages:
	case mtpc_messages_sendScreenshotNotification:
	case mtpc_messages_sendEncrypted:
	case mtpc_messages_sendEncryptedFile:
	case mtpc_messages_sendEncryptedService:
	case mtpc_messages_startBot:
		return true;
	}
	return false;
}

void ShowSelfOffline(not_null<MTP::Instance*> instance) {
	auto session = (Main::Session*)nullptr;
	EnumerateSessions([&](not_null<Main::Session*> each) {
		if (&each->account().mtp() == instance.get()) {
			session = each;
		}
	});
	if (!session) {
		return;
	}
	const auto self = session->user();
	self->updateLastseen(Data::LastseenStatus::OnlineTill(
		base::unixtime::now() - 1));
	session->changes().peerUpdated(
		self,
		Data::PeerUpdate::Flag::OnlineStatus);
}

void SendLateOffline(not_null<MTP::Instance*> instance) {
	if (!HideOnline()) {
		return;
	}
	instance->send(MTPaccount_UpdateStatus(MTP_bool(true)));
	ShowSelfOffline(instance);
}

struct LateOfflineTimers {
	base::Timer late;
	base::Timer last;
};

void ScheduleLateOffline(not_null<MTP::Instance*> instance) {
	static auto timers = base::flat_map<
		not_null<MTP::Instance*>,
		std::unique_ptr<LateOfflineTimers>>();
	auto i = timers.find(instance);
	if (i == end(timers)) {
		const auto send = [=] { SendLateOffline(instance); };
		i = timers.emplace(
			instance,
			std::make_unique<LateOfflineTimers>()).first;
		i->second->late.setCallback(send);
		i->second->last.setCallback(send);
		QObject::connect(instance.get(), &QObject::destroyed, [=] {
			timers.remove(instance);
		});
	}
	i->second->late.callOnce(kLateOfflineDelay);
	i->second->last.callOnce(kLastOfflineDelay);
}

} // namespace

bool HideRead(not_null<PeerData*> peer) {
	return GhostRead() && Ghosted(peer);
}

bool HideTyping(not_null<PeerData*> peer) {
	return GhostTyping() && Ghosted(peer);
}

bool InvisibleStories(not_null<PeerData*> peer) {
	return WatchStoriesInvisibly() || (GhostStories() && Ghosted(peer));
}

bool HideOnline() {
	Get();
	return Ghost() && GhostOnline();
}

namespace {

[[nodiscard]] std::optional<int> LocalStillUnread(
		not_null<History*> history,
		MsgId tillId) {
	if (const auto local = history->countStillUnreadLocal(tillId)) {
		return local;
	}
	const auto from = history->inboxReadTillId();
	const auto messages = history->maybeMessages();
	if (!history->unreadCountKnown() || tillId <= from || !messages) {
		return std::nullopt;
	}
	const auto ids = messages->snapshot({ tillId, 10000, 0 }).messageIds;
	auto read = 0;
	for (const auto id : ids) {
		if (id <= from || id > tillId) {
			continue;
		}
		const auto item = history->owner().message(history->peer->id, id);
		if (item
			&& item->isRegular()
			&& !item->out()
			&& !LeftOutOfLists(item)) {
			++read;
		}
	}
	return std::max(history->unreadCount() - read, 0);
}

} // namespace

bool SkipReadInbox(not_null<History*> history, MsgId tillId) {
	if (!HideRead(history->peer)) {
		return false;
	}
	crl::on_main(&history->session(), [=] {
		history->inboxRead(tillId, LocalStillUnread(history, tillId));
	});
	return true;
}

bool HideContentsRead(not_null<HistoryItem*> item) {
	if (!HideRead(item->history()->peer)) {
		return false;
	}
	RememberReadReactions(item);
	return true;
}

void ApplyLocalReactionsRead(
		not_null<HistoryItem*> item,
		base::flat_map<
			Data::ReactionId,
			std::vector<Data::RecentReaction>> &recent,
		bool min) {
	auto &map = LocalReadReactions();
	const auto i = map.find(&item->history()->session());
	if (i == end(map)) {
		return;
	}
	auto &items = i->second;
	const auto j = items.find(item->fullId());
	if (j == end(items)) {
		return;
	}
	const auto hide = HideRead(item->history()->peer);
	auto kept = base::flat_set<ReadReaction>();
	for (auto &[id, list] : recent) {
		for (auto &reaction : list) {
			const auto key = ReadReaction(reaction.peer->id, id);
			if (!reaction.unread || !j->second.contains(key)) {
				continue;
			}
			kept.emplace(key);
			if (hide) {
				reaction.unread = false;
			}
		}
	}
	if (min) {
		return;
	} else if (kept.empty()) {
		items.erase(j);
	} else {
		j->second = std::move(kept);
	}
}

void ReadOnSend(const Api::SendAction &action) {
	const auto history = action.history;
	const auto peer = history->peer;
	if (!GhostReadOnReply() || !HideRead(peer)) {
		return;
	}
	const auto topicRootId = action.replyTo.topicRootId;
	const auto monoforumPeerId = action.replyTo.monoforumPeerId;
	const auto topic = topicRootId
		? peer->forumTopicFor(topicRootId)
		: nullptr;
	const auto sublist = monoforumPeerId
		? peer->monoforumSublistFor(monoforumPeerId)
		: nullptr;
	if (topic) {
		SendRead(
			history,
			topicRootId,
			nullptr,
			topic->lastKnownServerMessageId());
	} else if (sublist) {
		SendRead(
			history,
			0,
			sublist->sublistPeer(),
			sublist->lastKnownServerMessageId());
	} else {
		SendRead(history, 0, nullptr, LastServerId(history));
	}
}

void OfflineAfterActivity(
		not_null<MTP::Instance*> instance,
		mtpRequestId requestId,
		mtpTypeId type,
		bool toMainDc) {
	if (!toMainDc || !CountsAsActivity(type) || !HideOnline()) {
		return;
	}
	crl::on_main(instance.get(), [=] {
		if (!HideOnline()) {
			return;
		}
		instance->send(
			MTPaccount_UpdateStatus(MTP_bool(true)),
			MTP::ResponseHandler(),
			0,
			0,
			requestId);
		ShowSelfOffline(instance);
		ScheduleLateOffline(instance);
	});
}

void ApplyGhostSchedule(Api::SendAction &action, const QString &caption) {
	if (CanGhostSchedule(action, caption)) {
		action.options.scheduled = base::unixtime::now() + ScheduleDelay();
		MarkGhostScheduled(action.history, action.options.scheduled);
	}
}

void ApplyGhostSchedule(
		Api::SendAction &action,
		const Ui::PreparedList &list) {
	for (const auto &file : list.files) {
		if (file.ttlSeconds || !CanGhostSchedule(action, file.caption.text)) {
			return;
		}
	}
	ApplyGhostSchedule(action);
}

Api::SendAction WithGhostSchedule(Api::SendAction action) {
	ApplyGhostSchedule(action);
	return action;
}

bool IsGhostScheduled(const Api::SendAction &action) {
	const auto scheduled = action.options.scheduled;
	return scheduled
		&& GhostSchedule()
		&& Ghosted(action.history->peer)
		&& (scheduled <= base::unixtime::now() + kScheduleProxyDelay);
}

void RefreshGhostSchedule(
		not_null<PeerData*> peer,
		Api::SendOptions &options) {
	if (!options.scheduled || !GhostSchedule() || !Ghosted(peer)) {
		return;
	}
	const auto now = base::unixtime::now();
	const auto earliest = now + ScheduleDelay();
	if (options.scheduled < earliest) {
		options.scheduled = earliest;
	}
	if (options.scheduled <= now + kScheduleProxyDelay) {
		MarkGhostScheduled(
			peer->owner().history(peer),
			options.scheduled);
	}
}

void AddMarkReadAction(not_null<Ui::PopupMenu*> menu, HistoryItem *item) {
	if (!item
		|| !item->isRegular()
		|| !IsServerMsgId(item->id)
		|| item->history()->peer->isSelf()
		|| !HideRead(item->history()->peer)) {
		return;
	}
	const auto session = &item->history()->session();
	const auto itemId = item->fullId();
	menu->addAction(Lower(u"Mark as read up to here"_q), [=] {
		if (const auto item = session->data().message(itemId)) {
			MarkReadTill(item);
		}
	}, &st::menuIconMarkRead);
}

void AddGhostMenuToggle(not_null<Ui::VerticalLayout*> container) {
	const auto button = Settings::AddButtonWithIcon(
		container,
		rpl::single(Lower(u"Ghost mode"_q)),
		st::mainMenuButton,
		{ &st::menuIconStealth });
	button->toggleOn(GhostValue());
	button->toggledChanges(
	) | rpl::filter([](bool enabled) {
		return (enabled != Ghost());
	}) | rpl::on_next([](bool enabled) {
		SetGhost(enabled);
	}, button->lifetime());
}

GhostOverride ChatGhostOverride(not_null<PeerData*> peer) {
	const auto &overrides = Get().overrides;
	if (overrides.empty()) {
		return GhostOverride::Default;
	}
	const auto i = overrides.find(PeerKey(peer));
	return (i != end(overrides)) ? i->second : GhostOverride::Default;
}

void SetChatGhostOverride(
		not_null<PeerData*> peer,
		GhostOverride mode) {
	auto overrides = Get().overrides;
	const auto key = PeerKey(peer);
	if (mode == GhostOverride::Default) {
		if (!overrides.remove(key)) {
			return;
		}
	} else if (const auto i = overrides.find(key); i != end(overrides)) {
		if (i->second == mode) {
			return;
		}
		i->second = mode;
	} else {
		overrides.emplace(key, mode);
	}
	SetGhostChats(Serialize(overrides));
}

void SetChatsGhostOverride(
		not_null<Main::Session*> session,
		GhostOverride mode,
		const std::vector<not_null<PeerData*>> &peers) {
	const auto test = session->isTestMode();
	auto overrides = Get().overrides;
	for (auto i = begin(overrides); i != end(overrides);) {
		if ((((i->first & kTestBit) != 0) == test) && (i->second == mode)) {
			i = overrides.erase(i);
		} else {
			++i;
		}
	}
	if (mode != GhostOverride::Default) {
		for (const auto &peer : peers) {
			if (!peer->isSelf()) {
				overrides[PeerKey(peer)] = mode;
			}
		}
	}
	if (overrides != Get().overrides) {
		SetGhostChats(Serialize(overrides));
	}
}

std::vector<GhostChat> GhostChats(not_null<Main::Session*> session) {
	const auto test = session->isTestMode();
	auto result = std::vector<GhostChat>();
	for (const auto &[key, mode] : Get().overrides) {
		if (((key & kTestBit) != 0) == test) {
			result.push_back({ KeyPeer(key), mode });
		}
	}
	return result;
}

std::vector<not_null<PeerData*>> GhostChatPeers(
		not_null<Main::Session*> session,
		GhostOverride mode) {
	auto result = std::vector<not_null<PeerData*>>();
	for (const auto &chat : GhostChats(session)) {
		if (chat.mode == mode) {
			result.push_back(session->data().peer(chat.id));
		}
	}
	return result;
}

rpl::producer<> GhostChatsChanges() {
	return Get().changes.events();
}

rpl::producer<int> GhostChatsCountValue(
		not_null<Main::Session*> session,
		GhostOverride mode) {
	return rpl::single(
		rpl::empty
	) | rpl::then(
		GhostChatsChanges()
	) | rpl::map([=] {
		return int(ranges::count(
			GhostChats(session),
			mode,
			&GhostChat::mode));
	});
}

void AddGhostChatAction(
		PeerData *peer,
		const Ui::Menu::MenuCallback &addAction) {
	if (!peer || peer->isSelf()) {
		return;
	}
	const auto now = ChatGhostOverride(peer);
	if (!Ghost()) {
		const auto always = (now == GhostOverride::Always);
		addAction({ .make = [=](not_null<Ui::PopupMenu*> menu) {
			auto result = base::make_unique_q<Ui::Menu::Toggle>(
				menu->menu(),
				menu->st().menu,
				Lower(u"Always ghost here"_q),
				[=] {
					SetChatGhostOverride(peer, always
						? GhostOverride::Default
						: GhostOverride::Always);
				},
				&st::menuIconStealth,
				&st::menuIconStealth);
			result->setCheckable(true);
			result->setChecked(always);
			FitMenuToggle(result.get());
			return base::unique_qptr<Ui::Menu::ItemBase>(std::move(result));
		} });
		return;
	}
	const auto fill = [=](not_null<Ui::PopupMenu*> menu) {
		const auto add = [&](const QString &text, GhostOverride value) {
			menu->addAction(text, [=] {
				SetChatGhostOverride(peer, value);
			}, (now == value) ? &st::mediaPlayerMenuCheck : nullptr);
		};
		add(
			(Ghost() ? Lower(u"Default (on)"_q) : Lower(u"Default (off)"_q)),
			GhostOverride::Default);
		add(Lower(u"Always ghost"_q), GhostOverride::Always);
		add(Lower(u"Never ghost"_q), GhostOverride::Never);
	};
	TagMenuSubmenu(addAction({
		.text = Lower(u"Ghost mode in this chat"_q),
		.handler = nullptr,
		.icon = &st::menuIconStealth,
		.fillSubmenu = fill,
	}), u"ghost"_q, fill);
}

QString NormalizeGhostChats(const QString &value) {
	return Serialize(Parse(value));
}

} // namespace Tele
