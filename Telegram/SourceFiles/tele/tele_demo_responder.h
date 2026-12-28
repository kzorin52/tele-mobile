#pragma once

#include "tele/tele_demo_scenario.h"

namespace MTP {
class Instance;
} // namespace MTP

namespace Main {
class Session;
} // namespace Main

namespace Tele::Demo {

class CallResponder;
class WalletResponder;

class Responder final {
public:
	struct PeerInfo {
		QString key;
		PeerId id = 0;
		QString name;
	};
	struct MessageInfo {
		MsgId id = 0;
		QString label;
		QString text;
		bool out = false;
	};

	explicit Responder(Scenario scenario);
	~Responder();

	[[nodiscard]] const Scenario &scenario() const;
	[[nodiscard]] MTPUser selfUser() const;
	[[nodiscard]] std::vector<PeerInfo> peers() const;
	[[nodiscard]] std::vector<MessageInfo> messages(PeerId peer) const;

	void setMainDc(int dcId);
	void start(not_null<Main::Session*> session);
	void handle(
		not_null<MTP::Instance*> instance,
		mtpRequestId requestId,
		mtpBuffer request);

private:
	struct Peer;
	struct Message;
	struct Chat;
	struct Media;
	class Reader;

	[[nodiscard]] Peer *peer(PeerId id);
	[[nodiscard]] Peer *peer(const QString &key);
	[[nodiscard]] Chat *chat(PeerId id);
	[[nodiscard]] Chat &ensureChat(PeerId id);
	[[nodiscard]] PeerId peerFromInput(const MTPInputPeer &input) const;
	[[nodiscard]] PeerId peerFromInput(const MTPInputUser &input) const;
	[[nodiscard]] PeerId peerFromInput(const MTPInputChannel &input) const;

	void buildPeers();
	void buildMessages();
	[[nodiscard]] MTPUser userMTP(const Peer &peer) const;
	[[nodiscard]] MTPChat chatMTP(const Peer &peer) const;
	[[nodiscard]] MTPMessage messageMTP(
		const Chat &chat,
		const Message &message) const;
	[[nodiscard]] uint64 addMedia(const ScenarioMessage &message);
	[[nodiscard]] MTPMessageMedia mediaMTP(uint64 id) const;
	[[nodiscard]] MTPStoryItem storyMTP(uint64 mediaId) const;
	[[nodiscard]] MTPmessages_AvailableReactions availableReactionsMTP() const;
	[[nodiscard]] MTPMessageReactions reactionsMTP(
		const Message &message) const;
	[[nodiscard]] MTPDialog dialogMTP(const Chat &chat) const;
	[[nodiscard]] MTPPeerNotifySettings notifyMTP(bool muted) const;
	[[nodiscard]] MTPVector<MTPUser> usersMTP() const;
	[[nodiscard]] MTPVector<MTPChat> chatsMTP() const;

	[[nodiscard]] std::optional<mtpBuffer> answer(
		mtpTypeId type,
		Reader &reader,
		crl::time &delay);

	[[nodiscard]] mtpBuffer dialogs(
		bool all,
		bool excludePinned,
		bool archive);
	[[nodiscard]] mtpBuffer forumTopics(PeerId peer);
	[[nodiscard]] mtpBuffer mediaSearch(PeerId peer, mtpTypeId filter);
	[[nodiscard]] mtpBuffer globalSearch(const QString &query);
	[[nodiscard]] mtpBuffer discussion(PeerId peer, MsgId id);
	[[nodiscard]] mtpBuffer peerDialogs(const std::vector<PeerId> &peers);
	[[nodiscard]] mtpBuffer history(
		PeerId peer,
		MsgId offsetId,
		TimeId offsetDate,
		int addOffset,
		int limit,
		MsgId maxId,
		MsgId minId,
		MsgId rootId = 0);
	[[nodiscard]] mtpBuffer messagesById(
		PeerId channel,
		const QVector<MTPInputMessage> &ids);
	[[nodiscard]] mtpBuffer webView(PeerId bot, const QString &url);
	[[nodiscard]] mtpBuffer fullUser(PeerId id);
	[[nodiscard]] mtpBuffer fullChat(PeerId id);
	[[nodiscard]] mtpBuffer file(uint64 photoId, bool big, int64 offset, int limit);
	[[nodiscard]] mtpBuffer config() const;

	void sent(
		not_null<MTP::Instance*> instance,
		mtpRequestId requestId,
		PeerId peer,
		uint64 randomId,
		QString text,
		MTPVector<MTPMessageEntity> entities,
		MsgId replyTo);
	[[nodiscard]] MsgId nextId(PeerId peer);
	[[nodiscard]] int nextPts(PeerId peer, int count = 1);
	[[nodiscard]] MTPUpdates newMessageUpdates(
		const Chat &chat,
		const Message &message,
		std::optional<uint64> randomId);
	void push(const MTPUpdates &updates);
	void pushShort(const MTPUpdate &update);
	void pushRead(PeerId peer);
	void pushTyping(PeerId chat, PeerId from, bool typing);
	void pushReaction(
		PeerId chat,
		MsgId id,
		PeerId from,
		const QString &emoji,
		bool unread);
	void pushAction(int index);
	void pushPeer(PeerId id, const ScenarioPeer &changed);

	void runEvents();
	void startScripts();
	void noteSent(PeerId peer);
	void fireEvent(int index);
	void fireCall(PeerId peer, const QString &kind);
	void postEventMessage(int index);
	[[nodiscard]] MsgId findLabel(PeerId chat, const QString &label) const;
	[[nodiscard]] MsgId lastOutgoing(PeerId chat) const;

	Scenario _scenario;
	std::unique_ptr<WalletResponder> _wallet;
	std::unique_ptr<CallResponder> _calls;
	std::vector<std::unique_ptr<Peer>> _peers;
	std::vector<std::unique_ptr<Chat>> _chats;
	std::vector<std::unique_ptr<Media>> _media;
	std::array<uint64, 4> _reactionMedia = {};
	uint64 _changedPhotos = 0;
	Main::Session *_session = nullptr;
	int _mainDc = 2;
	int _pts = 100;
	MsgId _lastId = 0;
	TimeId _started = 0;
	crl::time _startedAt = 0;

	int _eventCursor = 0;
	bool _eventRunning = false;
	std::vector<std::pair<PeerId, crl::time>> _unconsumedSends;
	base::flat_map<QString, int> _unhandledCounts;
	base::flat_map<QString, std::pair<PeerId, MsgId>> _labels;

};

} // namespace Tele::Demo
