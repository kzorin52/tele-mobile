#include "tele/tele_who_reacted.h"

#include "api/api_chat_participants.h"
#include "api/api_who_reacted.h"
#include "apiwrap.h"
#include "base/timer.h"
#include "data/data_changes.h"
#include "data/data_channel.h"
#include "data/data_chat.h"
#include "data/data_message_reaction_id.h"
#include "data/data_message_reactions.h"
#include "data/data_session.h"
#include "history/history.h"
#include "history/history_item.h"
#include "main/main_session.h"

namespace Tele {
namespace {

constexpr auto kRefreshDelay = crl::time(1000);
constexpr auto kEmptyReuse = crl::time(3000);
constexpr auto kMembersRequestDelay = crl::time(30000);

struct Counted {
	Data::ReactionId id;
	int count = 0;
	bool my = false;
	std::vector<not_null<PeerData*>> recent;

	friend inline bool operator==(
		const Counted &a,
		const Counted &b) = default;
};

[[nodiscard]] std::vector<Counted> Snapshot(not_null<HistoryItem*> item) {
	auto result = std::vector<Counted>();
	const auto &recent = item->recentReactions();
	for (const auto &reaction : item->reactions()) {
		if (reaction.id.paid()) {
			continue;
		}
		auto entry = Counted{
			.id = reaction.id,
			.count = reaction.count,
			.my = reaction.my,
		};
		const auto i = recent.find(reaction.id);
		if (i != end(recent)) {
			entry.recent = i->second
				| ranges::views::transform(&Data::RecentReaction::peer)
				| ranges::to_vector;
		}
		result.push_back(std::move(entry));
	}
	ranges::sort(result, std::less<>(), &Counted::id);
	return result;
}

[[nodiscard]] rpl::event_stream<not_null<HistoryItem*>> &SendsFinished() {
	static auto result = rpl::event_stream<not_null<HistoryItem*>>();
	return result;
}

[[nodiscard]] auto WhoReadRequested()
-> base::flat_map<std::pair<QWidget*, HistoryItem*>, crl::time> & {
	static auto result = base::flat_map<
		std::pair<QWidget*, HistoryItem*>,
		crl::time>();
	return result;
}

[[nodiscard]] auto MembersRequested()
-> base::flat_map<not_null<PeerData*>, crl::time> & {
	static auto result = base::flat_map<not_null<PeerData*>, crl::time>();
	return result;
}

template <typename Key>
void Prune(
		base::flat_map<Key, crl::time> &map,
		crl::time now,
		crl::time delay) {
	for (auto i = begin(map); i != end(map);) {
		if (now - i->second >= delay) {
			i = map.erase(i);
		} else {
			++i;
		}
	}
}

[[nodiscard]] rpl::producer<> ReactionsChanges(not_null<HistoryItem*> item) {
	return [=](auto consumer) {
		auto lifetime = rpl::lifetime();
		const auto snapshot = lifetime.make_state<std::vector<Counted>>(
			Snapshot(item));
		rpl::merge(
			item->history()->owner().itemDataChanges(
			) | rpl::filter([=](not_null<HistoryItem*> changed) {
				if (changed != item) {
					return false;
				}
				auto now = Snapshot(item);
				if (now == *snapshot) {
					return false;
				}
				*snapshot = std::move(now);
				return true;
			}) | rpl::to_empty,
			SendsFinished().events(
			) | rpl::filter([=](not_null<HistoryItem*> finished) {
				return (finished == item);
			}) | rpl::to_empty
		) | rpl::on_next([=] {
			consumer.put_next({});
		}, lifetime);
		return lifetime;
	};
}

[[nodiscard]] rpl::producer<> Refreshes(
		not_null<HistoryItem*> item,
		rpl::producer<> changes) {
	return [=](auto consumer) {
		struct State {
			crl::time fired = 0;
			base::Timer timer;
			rpl::lifetime changes;
		};
		auto lifetime = rpl::lifetime();
		const auto state = lifetime.make_state<State>();
		const auto fire = [=] {
			state->fired = crl::now();
			consumer.put_next({});
		};
		state->timer.setCallback(fire);

		rpl::duplicate(changes) | rpl::on_next([=] {
			if (state->timer.isActive()) {
				return;
			}
			const auto left = state->fired + kRefreshDelay - crl::now();
			if (left > 0) {
				state->timer.callOnce(left);
			} else {
				fire();
			}
		}, state->changes);

		item->history()->owner().itemRemoved(
		) | rpl::filter([=](not_null<const HistoryItem*> removed) {
			return (removed == item);
		}) | rpl::on_next([=] {
			state->changes.destroy();
			state->timer.cancel();
		}, lifetime);

		fire();
		return lifetime;
	};
}

} // namespace

void ReactionSendFinished(
		not_null<Data::Session*> owner,
		FullMsgId itemId,
		bool success) {
	if (const auto item = owner->message(itemId)) {
		if (!success) {
			item->updateReactionsUnknown();
		}
		SendsFinished().fire_copy(item);
	}
}

void CancelWhoReactedRequest(
		not_null<Main::Session*> session,
		mtpRequestId &requestId) {
	if (const auto id = base::take(requestId)) {
		session->api().request(id).cancel();
	}
}

rpl::producer<> WhoReactedRefreshes(not_null<HistoryItem*> item) {
	return Refreshes(item, ReactionsChanges(item));
}

bool RestartWhoReadRequest(
		not_null<QWidget*> context,
		not_null<HistoryItem*> item,
		mtpRequestId &requestId) {
	CancelWhoReactedRequest(&item->history()->session(), requestId);
	const auto now = crl::now();
	auto &requested = WhoReadRequested();
	Prune(requested, now, kEmptyReuse);
	const auto key = std::make_pair(context.get(), item.get());
	const auto stale = !requested.contains(key);
	requested[key] = now;
	return stale;
}

rpl::producer<> WhoReadRefreshes(not_null<HistoryItem*> item) {
	const auto history = item->history();
	const auto peer = history->peer;
	if (peer->isUser()) {
		return Refreshes(item, rpl::never<>());
	}
	const auto changes = &history->session().changes();
	return Refreshes(item, rpl::merge(
		changes->historyUpdates(
			history,
			Data::HistoryUpdate::Flag::OutboxRead
		) | rpl::to_empty,
		changes->peerUpdates(
			peer,
			Data::PeerUpdate::Flag::Members
		) | rpl::to_empty));
}

void LoadWhoReadPeers(
		not_null<HistoryItem*> item,
		const std::vector<Api::WhoReadPeer> &list) {
	const auto peer = item->history()->peer;
	const auto owner = &peer->owner();
	const auto unknown = ranges::any_of(list, [&](
			const Api::WhoReadPeer &entry) {
		return !owner->peerLoaded(entry.peer);
	});
	if (!unknown) {
		return;
	}
	const auto now = crl::now();
	auto &requested = MembersRequested();
	Prune(requested, now, kMembersRequestDelay);
	if (requested.contains(peer)) {
		return;
	}
	requested.emplace(peer, now);
	if (const auto channel = peer->asMegagroup()) {
		peer->session().api().chatParticipants().requestLast(channel);
	} else if (const auto chat = peer->asChat()) {
		peer->session().api().requestFullPeer(chat);
	}
}

} // namespace Tele
