#include "tele/tele_min_peers.h"

#include "apiwrap.h"
#include "data/data_channel.h"
#include "data/data_peer.h"
#include "data/data_session.h"
#include "data/data_user.h"
#include "history/history.h"
#include "history/history_item.h"
#include "main/main_session.h"

namespace Tele {
namespace {

using Contexts = base::flat_map<PeerId, FullMsgId>;

struct State {
	base::flat_map<not_null<Main::Session*>, Contexts> contexts;
	base::flat_set<not_null<PeerData*>> resolved;
};

[[nodiscard]] State &Get() {
	static auto result = State();
	return result;
}

[[nodiscard]] bool Minimal(not_null<PeerData*> peer) {
	return peer->loadedStatus() == PeerData::LoadedStatus::Minimal;
}

[[nodiscard]] Contexts &SessionContexts(not_null<Main::Session*> session) {
	auto &contexts = Get().contexts;
	auto i = contexts.find(session);
	if (i == end(contexts)) {
		i = contexts.emplace(session, Contexts()).first;
		session->lifetime().add([=] {
			Get().contexts.remove(session);
			auto &resolved = Get().resolved;
			for (auto j = begin(resolved); j != end(resolved);) {
				j = (&(*j)->session() == session) ? resolved.erase(j) : ++j;
			}
		});
	}
	return i->second;
}

void Remember(not_null<HistoryItem*> item, PeerData *peer) {
	if (!peer
		|| peer == item->history()->peer
		|| !(peer->isUser() || peer->isChannel())
		|| !Minimal(peer)) {
		return;
	}
	SessionContexts(&item->history()->session())[peer->id]
		= item->fullId();
}

[[nodiscard]] std::optional<MTPInputPeer> ContextPeer(
		not_null<PeerData*> peer,
		MsgId &msgId) {
	auto &contexts = SessionContexts(&peer->session());
	const auto i = contexts.find(peer->id);
	if (i == end(contexts)) {
		return std::nullopt;
	}
	const auto chat = peer->owner().peerLoaded(i->second.peer);
	if (!chat || Minimal(chat)) {
		return std::nullopt;
	}
	msgId = i->second.msg;
	return chat->input();
}

[[nodiscard]] bool Resolve(
		not_null<PeerData*> peer,
		Fn<void()> retry) {
	const auto username = peer->username();
	if (username.isEmpty() || !Get().resolved.emplace(peer).second) {
		return false;
	}
	LOG(("Tele Min Peers: resolving %1 by username.").arg(peer->id.value));
	const auto session = &peer->session();
	session->api().request(MTPcontacts_ResolveUsername(
		MTP_flags(0),
		MTP_string(username),
		MTP_string()
	)).done([=](const MTPcontacts_ResolvedPeer &result) {
		session->data().processUsers(result.data().vusers());
		session->data().processChats(result.data().vchats());
		retry();
	}).fail([=] {
		retry();
	}).send();
	return true;
}

} // namespace

void RememberMinPeers(not_null<HistoryItem*> item) {
	if (!IsServerMsgId(item->id)) {
		return;
	}
	Remember(item, item->from());
	Remember(item, item->originalSender());
}

MTPInputUser FullInputUser(not_null<UserData*> user) {
	if (Minimal(user)) {
		auto msgId = MsgId();
		if (const auto peer = ContextPeer(user, msgId)) {
			LOG(("Tele Min Peers: loading user %1 from message %2."
				).arg(user->id.value
				).arg(msgId.bare));
			return MTP_inputUserFromMessage(
				*peer,
				MTP_int(msgId.bare),
				MTP_long(peerToUser(user->id).bare));
		}
	}
	return user->inputUser();
}

MTPInputChannel FullInputChannel(not_null<ChannelData*> channel) {
	if (Minimal(channel)) {
		auto msgId = MsgId();
		if (const auto peer = ContextPeer(channel, msgId)) {
			LOG(("Tele Min Peers: loading channel %1 from message %2."
				).arg(channel->id.value
				).arg(msgId.bare));
			return MTP_inputChannelFromMessage(
				*peer,
				MTP_int(msgId.bare),
				MTP_long(peerToChannel(channel->id).bare));
		}
	}
	return channel->inputChannel();
}

bool ResolveMinPeerFirst(not_null<PeerData*> peer, Fn<void()> retry) {
	if (!Minimal(peer) || !(peer->isUser() || peer->isChannel())) {
		return false;
	}
	auto msgId = MsgId();
	if (ContextPeer(peer, msgId)) {
		return false;
	}
	return Resolve(peer, std::move(retry));
}

bool ResolveMinPeerAfterFail(not_null<PeerData*> peer, Fn<void()> retry) {
	if (!(peer->isUser() || peer->isChannel())) {
		return false;
	}
	if (SessionContexts(&peer->session()).remove(peer->id)) {
		LOG(("Tele Min Peers: loading %1 from a message failed."
			).arg(peer->id.value));
	}
	return Minimal(peer) && Resolve(peer, std::move(retry));
}

} // namespace Tele
