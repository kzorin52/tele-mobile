#pragma once

#include "base/timer.h"
#include "base/weak_ptr.h"
#include "data/data_msg_id.h"
#include "tele/secret/secret_protocol.h"
#include "tele/secret/secret_vault.h"
#include "ui/text/text_entity.h"

#include <QtGui/QImage>

#include <deque>
#include <map>

class History;
class HistoryItem;
class UserData;
class DocumentData;
class PhotoData;

namespace Data {
class DocumentMedia;
class PhotoMedia;
struct FileOrigin;
} // namespace Data

namespace Main {
class Session;
} // namespace Main

namespace Tele::Secret {

enum class ChatState : int {
	Requested = 0,
	Waiting = 1,
	Ready = 2,
	Discarded = 3,
};

enum class MessageState : int {
	Sending = 0,
	Sent = 1,
	Read = 2,
	Failed = 3,
};

struct Message {
	int64 randomId = 0;
	bool out = false;
	bool note = false;
	TimeId date = 0;
	MessageState state = MessageState::Sent;
	TextWithEntities text;
	int64 replyTo = 0;
	Media media;
	int ttl = 0;
	TimeId destroyAt = 0;
};

[[nodiscard]] bool IsHoldMedia(const Message &message);
[[nodiscard]] bool IsViewTriggered(const Message &message);
[[nodiscard]] QString TimerTinyText(int seconds);
[[nodiscard]] QString TimerFullText(int seconds);

struct Packet {
	int seqOut = 0;
	int64 randomId = 0;
	bool service = false;
	bool acked = false;
	QByteArray object;
	bool file = false;
	bool big = false;
	uint64 uploadId = 0;
	int parts = 0;
	int32 fingerprint = 0;
	QByteArray md5;
	uint64 fileId = 0;
	uint64 fileAccessHash = 0;
};

struct Early {
	TimeId date = 0;
	QByteArray bytes;
	std::optional<MTPEncryptedFile> file;
};

struct Binding {
	UserData *user = nullptr;
	UserData *real = nullptr;
	History *history = nullptr;
	base::flat_map<int64, MsgId> items;
	base::flat_map<MsgId, int64> randomIds;
	base::flat_map<int64, not_null<DocumentData*>> documents;
	base::flat_map<int64, not_null<PhotoData*>> photos;
	rpl::lifetime lifetime;
};

struct OutgoingFile {
	QString path;
	QByteArray content;
	QString name;
	QString mime;
	MediaType type = MediaType::Document;
	int width = 0;
	int height = 0;
	int duration = 0;
	QImage image;
	QString title;
	QString performer;
	QByteArray waveform;
	TextWithEntities caption;
	int64 replyTo = 0;
};

struct Chat {
	int id = 0;
	uint64 accessHash = 0;
	uint64 peerUserId = 0;
	uint64 peerAccessHash = 0;
	QString peerName;
	bool creator = false;
	int ttl = 0;
	ChatState state = ChatState::Discarded;
	TimeId date = 0;
	QByteArray secret;
	QByteArray key;
	int64 fingerprint = 0;
	QByteArray keyHash;
	int dhG = 0;
	QByteArray dhP;
	int hisLayer = 0;
	int inRaw = 0;
	int outRaw = 0;
	int hisInRaw = 0;
	int64 exchangeId = 0;
	QByteArray pendingKey;
	QByteArray rekeySecret;
	QByteArray oldKey;
	int keyUses = 0;
	TimeId keyDate = 0;
	int unread = 0;
	TimeId readSent = 0;
	std::deque<Packet> outbox;
	std::vector<Message> messages;

	std::map<int, std::pair<Inbound, TimeId>> waiting;
	std::vector<Early> early;
	base::flat_set<int64> handledResends;
	int resendRequestedTill = -1;
	crl::time gapSince = 0;
	bool working = false;
	bool asked = false;
	mtpRequestId lastRequestId = 0;
	crl::time typingSent = 0;
	Binding binding;
};

struct DhConfig {
	int g = 0;
	QByteArray p;
	QByteArray random;
};

class Manager final : public base::has_weak_ptr {
public:
	explicit Manager(not_null<Main::Session*> session);
	~Manager();

	[[nodiscard]] Main::Session &session() const {
		return *_session;
	}

	[[nodiscard]] int handleUpdate(const MTPUpdate &update);
	void handleDifference(
		const QVector<MTPEncryptedMessage> &messages,
		int qts);
	[[nodiscard]] int missedQts(int serverQts);
	[[nodiscard]] int differenceEmpty();

	[[nodiscard]] bool empty() const {
		return _chats.empty();
	}
	[[nodiscard]] Chat *find(int chatId);
	[[nodiscard]] Chat *findByPeer(PeerId peerId);
	[[nodiscard]] Chat *findActiveWith(not_null<UserData*> user);

	void start(not_null<UserData*> user, Fn<void(int)> started);
	void accept(int chatId);
	void decline(int chatId);
	void remove(int chatId);
	void purge(bool discardOnServer);

	void sendText(int chatId, TextWithEntities text, int64 replyTo);
	void sendFile(int chatId, OutgoingFile file);
	void sendSticker(
		int chatId,
		not_null<DocumentData*> document,
		int64 replyTo);
	void deleteMessages(int chatId, const std::vector<int64> &randomIds);
	void markRead(int chatId);
	void setTyping(int chatId);
	void setTtl(int chatId, int ttl);
	void viewed(int chatId, MsgId msgId);
	void markViewed(int chatId, MsgId msgId);

	[[nodiscard]] int64 randomIdOf(int chatId, MsgId msgId) const;
	[[nodiscard]] const Message *messageOf(int chatId, MsgId msgId) const;
	[[nodiscard]] bool outgoingRead(int chatId, MsgId msgId) const;
	[[nodiscard]] QString timerText(int chatId, MsgId msgId) const;
	[[nodiscard]] UserData *realUser(PeerId fakePeerId) const;
	[[nodiscard]] rpl::producer<int> chatChanges() const;
	void refreshUsers();

	[[nodiscard]] bool ownsDocument(not_null<const DocumentData*> document) const;
	[[nodiscard]] bool ownsPhoto(not_null<const PhotoData*> photo) const;
	[[nodiscard]] bool loadDocument(
		not_null<DocumentData*> document,
		const Data::FileOrigin &origin,
		const QString &toFile,
		bool autoLoading);
	[[nodiscard]] bool loadPhoto(not_null<PhotoData*> photo);
	void loadMedia(int chatId, MsgId msgId, Fn<void()> done);

private:
	using Key = std::pair<int, int64>;
	struct Transfer {
		bool upload = false;
		QByteArray data;
		std::map<int64, QByteArray> received;
		int64 total = 0;
		int64 nextOffset = 0;
		int64 doneBytes = 0;
		int inFlight = 0;
		int dcId = 0;
		bool big = false;
		uint64 uploadId = 0;
		int parts = 0;
		int32 fingerprint = 0;
		QByteArray md5;
		base::flat_set<mtpRequestId> requests;
	};
	struct Held {
		Key key;
		std::shared_ptr<Data::DocumentMedia> document;
		std::shared_ptr<Data::PhotoMedia> photo;
		int64 size = 0;
	};
	struct Prepared {
		Media media;
		QByteArray bytes;
		QImage image;
		QString error;
	};

	[[nodiscard]] static Prepared PrepareFile(OutgoingFile &&file);
	void sendPrepared(
		int chatId,
		Prepared &&prepared,
		TextWithEntities caption,
		int64 replyTo);
	void filePrepared(
		Key key,
		bool stored,
		QByteArray encrypted,
		QByteArray md5);
	void uploadNext(Key key);
	void uploadPartDone(Key key, int64 size);
	void finishUpload(Key key);
	void transferFailed(Key key, const QString &type);
	void cancelTransfer(Key key);
	void startDownload(int chatId, int64 randomId);
	void downloadNext(Key key);
	void downloadPartDone(Key key, int64 offset, QByteArray bytes);
	void finishDownload(Key key);
	void materialize(Key key, Fn<void()> done);
	void present(Key key, const QByteArray &bytes, const QImage &image);
	void runWaiters(Key key);
	void hold(Held held);
	void dropMedia(Chat &chat, const Message &message);
	void setUploadProgress(Key key, int64 offset, int64 size);
	void requestStickerSet(const QString &shortName);
	[[nodiscard]] not_null<DocumentData*> mediaDocument(
		Chat &chat,
		const Message &message);
	[[nodiscard]] not_null<PhotoData*> mediaPhoto(
		Chat &chat,
		const Message &message);
	[[nodiscard]] not_null<DocumentData*> externalDocument(
		const Media &media);
	void itemRemoved(PeerId peerId, MsgId msgId);

	void load();
	void save();
	void saveNow();
	[[nodiscard]] QByteArray serialize() const;
	void deserialize(const QByteArray &data);

	void requestDh(Fn<void(const DhConfig&)> done, Fn<void()> fail);

	void applyChat(const MTPEncryptedChat &chat);
	void onRequested(const MTPDencryptedChatRequested &data);
	void onAccepted(const MTPDencryptedChat &data);
	void onDiscarded(int chatId, bool historyDeleted);
	void becomeReady(Chat &chat, QByteArray key);
	void abort(Chat &chat);

	void handleEncrypted(const MTPEncryptedMessage &message);
	void onEncrypted(
		int chatId,
		TimeId date,
		const QByteArray &bytes,
		const MTPEncryptedFile *file);
	void receive(Chat &chat, Inbound &&inbound, TimeId date);
	void process(Chat &chat, const Inbound &inbound, TimeId date);
	void processService(Chat &chat, const Inbound &inbound, TimeId date);
	void drainWaiting(Chat &chat);
	void requestResend(Chat &chat, int fromRaw, int tillRaw);
	void answerResend(Chat &chat, int start, int end);
	void handleRequestKey(Chat &chat, const Inbound &inbound);
	void handleCommitKey(Chat &chat, const Inbound &inbound);
	void handleAcceptKey(Chat &chat, const Inbound &inbound);
	void maybeRekey(Chat &chat);
	void clearExchange(Chat &chat);
	void switchToPendingKey(Chat &chat);

	[[nodiscard]] int sendLayer(const Chat &chat) const;
	void dispatch(
		Chat &chat,
		const QByteArray &message,
		int64 randomId,
		bool service,
		const Packet *file = nullptr);
	void sendPacket(Chat &chat, const Packet &packet);
	void packetSent(
		int chatId,
		int64 randomId,
		const MTPmessages_SentEncryptedMessage *result);
	void packetFailed(int chatId, int64 randomId, const QString &type);
	void sendService(Chat &chat, const QByteArray &message, int64 randomId);
	void resendUnacked(Chat &chat);

	void addMessage(Chat &chat, Message message, bool fresh);
	void addNote(
		Chat &chat,
		const QString &text,
		TimeId date,
		bool unread = false);
	void setMessageState(Chat &chat, int64 randomId, MessageState state);
	void removeMessage(Chat &chat, int64 randomId);
	void clearMessages(Chat &chat);
	[[nodiscard]] Message *findMessage(Chat &chat, int64 randomId);
	void startCountdown(Chat &chat, Message &message);
	void startViewCountdown(Chat &chat, Message &message, bool force);
	void scheduleTtl();
	void checkTtls();
	void purgeExpired(Chat &chat);
	void refreshTimerText(const Chat &chat, const Message &message);
	[[nodiscard]] QString peerName(const Chat &chat) const;
	[[nodiscard]] MTPInputEncryptedChat input(const Chat &chat) const;
	void toast(const QString &text) const;
	void changed(Chat &chat);

	void ensureBinding(Chat &chat);
	void refreshBinding(Chat &chat);
	void bindReal(Chat &chat);
	void rememberPeer(Chat &chat);
	void requestUsers();
	void createItem(Chat &chat, const Message &message, bool unread);
	void destroyItem(Chat &chat, int64 randomId);
	void destroyBinding(Chat &chat);
	void showTyping(Chat &chat);

	const not_null<Main::Session*> _session;
	const Vault::Store _store;
	std::map<int, Chat> _chats;
	base::flat_set<int> _removed;
	std::optional<DhConfig> _dh;
	int _dhVersion = 0;
	int _qts = 0;
	int _serverQts = 0;
	bool _saveQueued = false;
	bool _loaded = false;
	bool _usersRequested = false;
	std::map<Key, Transfer> _transfers;
	base::flat_set<Key> _materializing;
	base::flat_set<Key> _broken;
	std::map<Key, std::vector<Fn<void()>>> _waiters;
	std::deque<Held> _held;
	int64 _heldBytes = 0;
	base::flat_map<not_null<const DocumentData*>, Key> _documentKeys;
	base::flat_map<not_null<const PhotoData*>, Key> _photoKeys;
	base::flat_set<QString> _stickerSetsRequested;
	base::Timer _ttlTimer;
	base::flat_map<Key, QString> _timerTexts;
	FullMsgId _playViewed;
	rpl::event_stream<int> _chatChanges;
	rpl::lifetime _lifetime;

};

[[nodiscard]] Manager *FindManager(not_null<Main::Session*> session);
[[nodiscard]] int ChatIdOf(PeerId peerId);

} // namespace Tele::Secret
