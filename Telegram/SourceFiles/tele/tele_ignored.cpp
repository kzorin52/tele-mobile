#include "tele/tele_ignored.h"
#include "tele/tele_gift_offers.h"

#include "apiwrap.h"
#include "data/data_forum_topic.h"
#include "data/data_peer.h"
#include "data/data_saved_sublist.h"
#include "data/data_session.h"
#include "data/data_thread.h"
#include "data/data_user.h"
#include "history/history.h"
#include "history/history_item.h"
#include "history/history_item_components.h"
#include "history/view/history_view_element.h"
#include "main/main_session.h"
#include "tele/tele_hidden_words.h"
#include "tele/tele_lowercase.h"
#include "tele/tele_options.h"
#include "ui/widgets/menu/menu_add_action_callback.h"
#include "ui/widgets/menu/menu_add_action_callback_factory.h"
#include "ui/widgets/popup_menu.h"
#include "styles/style_menu_icons.h"
#include "styles/style_widgets.h"

namespace Tele {
namespace {

constexpr auto kFadeOpacity = 0.35;
constexpr auto kMaxPreviewWalk = 512;
constexpr auto kTestBit = BareId(1) << 63;

using Key = BareId;
using HistoryView::Context;
using HistoryView::Element;

struct State {
	State();

	base::flat_set<Key> keys;
	std::unordered_set<not_null<Element*>> views;
	rpl::event_stream<> changes;
	rpl::lifetime lifetime;
};

[[nodiscard]] State &Get() {
	static State state;
	return state;
}

[[nodiscard]] Key MakeKey(UserId id, bool test) {
	return peerFromUser(id).value | (test ? kTestBit : Key());
}

[[nodiscard]] Key PeerKey(not_null<PeerData*> peer) {
	return MakeKey(peerToUser(peer->id), peer->session().isTestMode());
}

[[nodiscard]] UserId KeyUser(Key key) {
	return peerToUser(PeerId(key & ~kTestBit));
}

[[nodiscard]] base::flat_set<Key> Parse(const QString &value) {
	auto result = base::flat_set<Key>();
	for (const auto &part : value.split(QChar(','), Qt::SkipEmptyParts)) {
		auto entry = part.trimmed();
		const auto test = entry.startsWith(u"test:"_q);
		if (test) {
			entry = entry.mid(5);
		}
		auto ok = false;
		const auto id = entry.toULongLong(&ok);
		if (ok && id) {
			result.emplace(MakeKey(UserId(id), test));
		}
	}
	return result;
}

[[nodiscard]] QString Serialize(const base::flat_set<Key> &keys) {
	auto list = QStringList();
	list.reserve(int(keys.size()));
	for (const auto key : keys) {
		const auto id = QString::number(KeyUser(key).bare);
		list.push_back((key & kTestBit) ? (u"test:"_q + id) : id);
	}
	return list.join(QChar(','));
}

void Refresh(
		const State &state,
		const base::flat_set<Key> &changed,
		bool words = false) {
	if (changed.empty() && !words) {
		return;
	}
	auto items = base::flat_set<not_null<HistoryItem*>>();
	for (const auto &view : state.views) {
		const auto item = view->data();
		const auto from = item->from();
		if ((from->isUser() && changed.contains(PeerKey(from)))
			|| (words && HiddenByWords(item))) {
			items.emplace(item);
		}
	}
	for (const auto &item : items) {
		item->history()->owner().requestItemViewRefresh(item);
	}
}

void RefreshData(const State &state) {
	auto items = base::flat_set<not_null<HistoryItem*>>();
	for (const auto &view : state.views) {
		items.emplace(view->data());
	}
	for (const auto &item : items) {
		const auto owner = &item->history()->owner();
		if (item->isService()) {
			owner->requestItemTextRefresh(item);
		}
		owner->notifyItemDataChange(item);
	}
}

void RefreshSizes(const State &state) {
	auto items = base::flat_set<not_null<HistoryItem*>>();
	for (const auto &view : state.views) {
		items.emplace(view->data());
	}
	for (const auto &item : items) {
		item->history()->owner().requestItemResize(item);
	}
}

State::State() {
	IgnoredListValue(
	) | rpl::on_next([=](const QString &value) {
		auto now = Parse(value);
		auto changed = base::flat_set<Key>();
		for (const auto key : keys) {
			if (!now.contains(key)) {
				changed.emplace(key);
			}
		}
		for (const auto key : now) {
			if (!keys.contains(key)) {
				changed.emplace(key);
			}
		}
		keys = std::move(now);
		Refresh(*this, changed);
		changes.fire({});
	}, lifetime);

	HideIgnoredValue(
	) | rpl::skip(1) | rpl::on_next([=] {
		Refresh(*this, keys, true);
	}, lifetime);

	MessageSecondsValue(
	) | rpl::skip(1) | rpl::on_next([=] {
		RefreshData(*this);
	}, lifetime);

	EditTimeValue(
	) | rpl::skip(1) | rpl::on_next([=] {
		RefreshData(*this);
	}, lifetime);

	ForwardOriginalDateValue(
	) | rpl::skip(1) | rpl::on_next([=] {
		RefreshSizes(*this);
	}, lifetime);

	HideBubbleTailsChanges(
	) | rpl::on_next([=] {
		RefreshSizes(*this);
	}, lifetime);

	PromoteReplyQuotesChanges(
	) | rpl::on_next([=] {
		auto items = base::flat_set<not_null<HistoryItem*>>();
		for (const auto &view : views) {
			const auto item = view->data();
			const auto reply = item->Get<HistoryMessageReply>();
			const auto source = reply ? reply->resolvedMessage.get() : nullptr;
			if (source && source->richPage()) {
				items.emplace(item);
			}
		}
		for (const auto &item : items) {
			item->history()->owner().requestItemResize(item);
		}
	}, lifetime);
}

[[nodiscard]] bool Applies(Context context) {
	return (context == Context::History)
		|| (context == Context::Replies)
		|| (context == Context::Pinned)
		|| (context == Context::Monoforum)
		|| (context == Context::SavedSublist)
		|| (context == Context::ChatPreview);
}

[[nodiscard]] bool IgnoredView(not_null<const Element*> view) {
	return Applies(view->context()) && IgnoredItem(view->data());
}

[[nodiscard]] UserData *Ignorable(not_null<PeerData*> peer) {
	const auto user = peer->asUser();
	return (user && !user->isSelf()) ? user : nullptr;
}

} // namespace

bool IsIgnored(not_null<PeerData*> peer) {
	return peer->isUser() && Get().keys.contains(PeerKey(peer));
}

void SetIgnored(not_null<PeerData*> peer, bool ignored) {
	if (!Ignorable(peer)) {
		return;
	}
	auto keys = Get().keys;
	const auto key = PeerKey(peer);
	const auto changed = ignored
		? keys.emplace(key).second
		: keys.remove(key);
	if (changed) {
		SetIgnoredList(Serialize(keys));
	}
}

void SetIgnoredUsers(
		not_null<Main::Session*> session,
		const std::vector<not_null<PeerData*>> &peers) {
	const auto test = session->isTestMode();
	auto keys = Get().keys;
	for (auto i = begin(keys); i != end(keys);) {
		if (((*i & kTestBit) != 0) == test) {
			i = keys.erase(i);
		} else {
			++i;
		}
	}
	for (const auto &peer : peers) {
		if (Ignorable(peer)) {
			keys.emplace(PeerKey(peer));
		}
	}
	if (keys != Get().keys) {
		SetIgnoredList(Serialize(keys));
	}
}

rpl::producer<> IgnoredChanges() {
	return Get().changes.events();
}

std::vector<UserId> IgnoredUsers(not_null<Main::Session*> session) {
	const auto test = session->isTestMode();
	auto result = std::vector<UserId>();
	for (const auto key : Get().keys) {
		if (((key & kTestBit) != 0) == test) {
			result.push_back(KeyUser(key));
		}
	}
	return result;
}

rpl::producer<int> IgnoredCountValue(not_null<Main::Session*> session) {
	return rpl::single(
		rpl::empty
	) | rpl::then(
		IgnoredChanges()
	) | rpl::map([=] {
		return int(IgnoredUsers(session).size());
	});
}

void RegisterView(not_null<HistoryView::Element*> view) {
	Get().views.emplace(view);
}

void UnregisterView(not_null<HistoryView::Element*> view) {
	Get().views.erase(view);
}

void EnumerateViews(Fn<void(not_null<HistoryView::Element*>)> callback) {
	for (const auto &view : Get().views) {
		callback(view);
	}
}

bool IgnoredHidden(not_null<const HistoryView::Element*> view) {
	return HideIgnored() && IgnoredView(view);
}

bool IgnoredItem(const HistoryItem *item) {
	if (!item || item->isService() || item->isSponsored()) {
		return false;
	} else if (HiddenByWords(item)) {
		return true;
	}
	const auto &state = Get();
	if (state.keys.empty()) {
		return false;
	}
	const auto from = item->from();
	return from->isUser()
		&& (item->history()->peer != from)
		&& state.keys.contains(PeerKey(from));
}

bool MutedIgnored(not_null<const HistoryItem*> item) {
	return MuteIgnored() && IgnoredItem(item);
}

HistoryItem *ShownChatListMessage(
		not_null<Dialogs::Entry*> entry,
		HistoryItem *item) {
	if (!item || (!IgnoredItem(item) && !GiftOfferHidden(item))) {
		return item;
	}
	const auto topic = entry->asTopic();
	const auto sublist = entry->asSublist();
	auto view = item->mainView();
	for (auto i = 0; view && i != kMaxPreviewWalk; ++i) {
		view = view->previousInBlocks();
		if (!view) {
			break;
		}
		const auto candidate = view->data();
		if ((!topic || candidate->topic() == topic)
			&& (!sublist || candidate->savedSublist() == sublist)
			&& !IgnoredItem(candidate)
			&& !GiftOfferHidden(candidate)) {
			return candidate;
		}
	}
	return nullptr;
}

MsgId FirstShownUnread(
		not_null<Data::Thread*> thread,
		const base::flat_set<MsgId> &ids) {
	if (ids.empty() || !HideIgnored()) {
		return ids.empty() ? MsgId() : ids.front();
	}
	const auto peer = thread->owningHistory()->peer;
	auto skipped = base::flat_set<not_null<HistoryItem*>>();
	auto result = MsgId();
	for (const auto id : ids) {
		const auto item = thread->owner().message(peer, id);
		if (!item || !IgnoredItem(item)) {
			result = id;
			break;
		} else if (!item->isUnreadMedia()) {
			skipped.emplace(item);
		}
	}
	if (!skipped.empty()) {
		thread->session().api().markContentsRead(skipped);
	}
	return result;
}

IgnoredFade::IgnoredFade(
		QPainter &p,
		not_null<const HistoryView::Element*> view) {
	if (!HideIgnored() && IgnoredView(view)) {
		_painter = &p;
		_opacity = p.opacity();
		p.setOpacity(_opacity * kFadeOpacity);
	}
}

IgnoredFade::~IgnoredFade() {
	if (_painter) {
		_painter->setOpacity(_opacity);
	}
}

void AddIgnoreAction(
		not_null<PeerData*> peer,
		const Ui::Menu::MenuCallback &addAction) {
	const auto user = Ignorable(peer);
	if (!user || !IgnoreInMenu()) {
		return;
	}
	const auto ignored = IsIgnored(user);
	addAction(
		(ignored
			? Lower(u"Stop ignoring this user"_q)
			: Lower(u"Ignore messages from this user"_q)),
		[=] { SetIgnored(user, !ignored); },
		ignored ? &st::menuIconUnmute : &st::menuIconMute);
}

base::unique_qptr<Ui::PopupMenu> IgnoreMenu(
		not_null<QWidget*> parent,
		not_null<PeerData*> peer) {
	if (!Ignorable(peer) || !IgnoreInMenu()) {
		return nullptr;
	}
	auto result = base::make_unique_q<Ui::PopupMenu>(
		parent.get(),
		st::popupMenuWithIcons);
	AddIgnoreAction(peer, Ui::Menu::CreateAddActionCallback(result.get()));
	return result;
}

QString NormalizeIgnoredUsers(const QString &value) {
	return Serialize(Parse(value));
}

} // namespace Tele
