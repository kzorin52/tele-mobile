#include "tele/tele_demo_responder.h"

#include "api/api_text_entities.h"
#include "api/api_updates.h"
#include "base/call_delayed.h"
#include "base/unixtime.h"
#include "calls/calls_instance.h"
#include "core/application.h"
#include "data/data_channel.h"
#include "data/data_chat.h"
#include "data/data_session.h"
#include "data/data_user.h"
#include "main/main_session.h"
#include "media/clip/media_clip_reader.h"
#include "mtproto/mtp_instance.h"
#include "tele/scripting/tele_script_hooks.h"
#include "tele/tele_demo_call.h"
#include "tele/tele_demo_wallet.h"
#include "tele/tele_tl_runtime.h"
#include "ui/chat/attach/attach_prepare.h"
#include "ui/layers/show.h"
#ifdef DESKTOP_APP_MOBILE
#include "platform/platform_call_audio.h"
#endif // DESKTOP_APP_MOBILE
#include "window/window_controller.h"

#include <QtCore/QBuffer>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtGui/QImage>

namespace Tele::Demo {
namespace {

constexpr auto kAccessHash = uint64(0x7E1EDE30);
constexpr auto kSelfId = uint64(6000000001);
constexpr auto kUserIdBase = uint64(6000000100);
constexpr auto kChatIdBase = uint64(4000000100);
constexpr auto kChannelIdBase = uint64(1900000100);
constexpr auto kPhotoIdBase = uint64(7000000000000000100);
constexpr auto kMediaIdBase = uint64(7100000000000000100);
constexpr auto kFirstMessageId = 100;
constexpr auto kForever = 0x7FFFFFFF;
constexpr auto kTypingRepeat = crl::time(4000);
constexpr auto kInvokeWithoutUpdates = mtpTypeId(0xbf9459b7);

template <typename Boxed>
[[nodiscard]] mtpBuffer Serialize(const Boxed &value) {
	auto result = mtpBuffer();
	value.write(result);
	return result;
}

[[nodiscard]] mtpBuffer Error(const QString &type) {
	return Serialize(MTPRpcError(MTP_rpc_error(
		MTP_int(400),
		MTP_string(type))));
}

[[nodiscard]] QByteArray Jpeg(const QImage &image, int size) {
	const auto side = std::min(image.width(), image.height());
	const auto square = image.copy(
		(image.width() - side) / 2,
		(image.height() - side) / 2,
		side,
		side
	).scaled(
		size,
		size,
		Qt::IgnoreAspectRatio,
		Qt::SmoothTransformation
	).convertToFormat(QImage::Format_RGB32);
	auto result = QByteArray();
	auto buffer = QBuffer(&result);
	buffer.open(QIODevice::WriteOnly);
	square.save(&buffer, "JPG", 92);
	return result;
}

[[nodiscard]] QString MethodName(mtpTypeId type) {
	const auto method = TlRuntime::BundledSchema().method(uint32(type));
	return method
		? QString::fromStdString(method->name)
		: u"0x%1"_q.arg(uint32(type), 8, 16, QChar('0'));
}

[[nodiscard]] MTPReplyMarkup ButtonsMTP(
		const std::vector<ScenarioButton> &buttons) {
	auto rows = QVector<MTPKeyboardInlineButtonRow>();
	for (const auto &button : buttons) {
		rows.push_back(MTP_keyboardInlineButtonRow(
			MTP_vector<MTPKeyboardInlineButton>(1, MTP_keyboardInlineButton(
				MTP_flags(0),
				MTPKeyboardButtonStyle(),
				MTP_string(button.text),
				(!button.data.isEmpty()
					? MTP_inlineButtonTypeCallback(
						MTP_flags(0),
						MTP_bytes(button.data.toUtf8()))
					: button.webApp.isEmpty()
					? MTP_inlineButtonTypeUrl(MTP_string(button.url))
					: MTP_inlineButtonTypeWebView(
						MTP_string(button.webApp)))))));
	}
	return MTP_replyInlineMarkup(
		MTP_flags(0),
		MTP_vector<MTPKeyboardInlineButtonRow>(std::move(rows)));
}

[[nodiscard]] MTPBotInfo WebAppInfoMTP(PeerId id, const QString &url) {
	using Flag = MTPDbotInfo::Flag;
	return MTP_botInfo(
		MTP_flags(Flag::f_user_id | Flag::f_menu_button),
		MTP_long(peerToUser(id).bare),
		MTPstring(),
		MTPPhoto(),
		MTPDocument(),
		MTPVector<MTPBotCommand>(),
		MTP_botMenuButton(MTP_string(u"Open"_q), MTP_string(url)),
		MTPstring(),
		MTPBotAppSettings(),
		MTPBotVerifierSettings());
}

[[nodiscard]] MTPMessageMedia InvoiceMediaMTP() {
	return MTP_messageMediaInvoice(
		MTP_flags(MTPDmessageMediaInvoice::Flag::f_test),
		MTP_string(u"Test invoice"_q),
		MTP_string(u"A payment to a local page."_q),
		MTPWebDocument(),
		MTPint(),
		MTP_string(u"USD"_q),
		MTP_long(100),
		MTP_string(u"demo"_q),
		MTPMessageExtendedMedia());
}

[[nodiscard]] MTPBotInfo DescriptionInfoMTP(
		PeerId id,
		const QString &about,
		const MTPPhoto &photo) {
	using Flag = MTPDbotInfo::Flag;
	return MTP_botInfo(
		MTP_flags(Flag::f_user_id
			| Flag::f_description
			| Flag::f_description_photo),
		MTP_long(peerToUser(id).bare),
		MTP_string(about),
		photo,
		MTPDocument(),
		MTPVector<MTPBotCommand>(),
		MTPBotMenuButton(),
		MTPstring(),
		MTPBotAppSettings(),
		MTPBotVerifierSettings());
}

[[nodiscard]] MTPMessageMedia PollMediaMTP(
		MsgId id,
		const QString &poll,
		const QStringList &chosen) {
	const auto text = [](const QString &value) {
		return MTP_textWithEntities(
			MTP_string(value),
			MTP_vector<MTPMessageEntity>());
	};
	auto answers = QVector<MTPPollAnswer>();
	auto voters = QVector<MTPPollAnswerVoters>();
	auto total = 0;
	using VotersFlag = MTPDpollAnswerVoters::Flag;
	for (const auto option : { "One", "Two", "Three" }) {
		const auto mine = chosen.contains(QString::fromLatin1(option));
		const auto count = int(qstrlen(option)) + (mine ? 1 : 0);
		total += count;
		voters.push_back(MTP_pollAnswerVoters(
			MTP_flags(VotersFlag::f_voters
				| (mine ? VotersFlag::f_chosen : VotersFlag())),
			MTP_bytes(QByteArray(option)),
			MTP_int(count),
			MTP_vector<MTPPeer>()));
		answers.push_back(MTP_pollAnswer(
			MTP_flags(0),
			text(QString::fromLatin1(option)),
			MTP_bytes(QByteArray(option)),
			MTPMessageMedia(),
			MTPPeer(),
			MTPint()));
	}
	return MTP_messageMediaPoll(
		MTP_flags(0),
		MTP_poll(
			MTP_long(id.bare),
			MTP_flags(MTPDpoll::Flag::f_open_answers
				| MTPDpoll::Flag::f_public_voters),
			text(poll),
			MTP_vector<MTPPollAnswer>(std::move(answers)),
			MTPint(),
			MTPint(),
			MTPVector<MTPstring>(),
			MTP_long(0)),
		MTP_pollResults(
			MTP_flags(chosen.isEmpty()
				? MTPDpollResults::Flag()
				: (MTPDpollResults::Flag::f_results
					| MTPDpollResults::Flag::f_total_voters)),
			MTP_vector<MTPPollAnswerVoters>(std::move(voters)),
			MTP_int(total),
			MTPVector<MTPPeer>(),
			MTPstring(),
			MTPVector<MTPMessageEntity>(),
			MTPMessageMedia()),
		MTPMessageMedia());
}

[[nodiscard]] MTPMessageMedia EmbedMediaMTP(const QString &embed) {
	using Flag = MTPDwebPage::Flag;
	const auto text = [](const QString &value) {
		return MTP_textPlain(MTP_string(value));
	};
	const auto url = u"https://example.com/article"_q;
	auto blocks = QVector<MTPPageBlock>{
		MTP_pageBlockTitle(text(u"Test article"_q)),
		MTP_pageBlockParagraph(text(u"The page below is embedded."_q)),
		MTP_pageBlockEmbed(
			MTP_flags(MTPDpageBlockEmbed::Flag::f_url
				| MTPDpageBlockEmbed::Flag::f_w),
			MTP_string(embed),
			MTPstring(),
			MTPlong(),
			MTP_int(320),
			MTP_int(240),
			MTP_pageCaption(text(u"Embed"_q), MTP_textEmpty())),
	};
	return MTP_messageMediaWebPage(
		MTP_flags(0),
		MTP_webPage(
			MTP_flags(Flag::f_type
				| Flag::f_site_name
				| Flag::f_title
				| Flag::f_cached_page),
			MTP_long(77),
			MTP_string(url),
			MTP_string(url),
			MTP_int(1),
			MTP_string(u"article"_q),
			MTP_string(u"Telegram"_q),
			MTP_string(u"Test article"_q),
			MTPstring(),
			MTPPhoto(),
			MTPstring(),
			MTPstring(),
			MTPint(),
			MTPint(),
			MTPint(),
			MTPstring(),
			MTPDocument(),
			MTP_page(
				MTP_flags(MTPDpage::Flag::f_v2),
				MTP_string(url),
				MTP_vector<MTPPageBlock>(std::move(blocks)),
				MTPVector<MTPPhoto>(),
				MTPVector<MTPDocument>(),
				MTPint()),
			MTPVector<MTPWebPageAttribute>()));
}

[[nodiscard]] MTPEmojiStatus EmojiStatusMTP(int index) {
	return (index < 0)
		? MTPEmojiStatus()
		: MTP_emojiStatus(
			MTP_flags(0),
			MTP_long(kEmojiIdBase + index),
			MTPint());
}

[[nodiscard]] MTPReplyMarkup PayButtonMTP() {
	return MTP_replyInlineMarkup(
		MTP_flags(0),
		MTP_vector<MTPKeyboardInlineButtonRow>(1, MTP_keyboardInlineButtonRow(
			MTP_vector<MTPKeyboardInlineButton>(1, MTP_keyboardInlineButton(
				MTP_flags(0),
				MTPKeyboardButtonStyle(),
				MTP_string(u"Pay"_q),
				MTP_inlineButtonTypeBuy())))));
}

[[nodiscard]] MTPpayments_PaymentForm PaymentFormMTP(
		PeerId bot,
		const QString &url,
		const MTPVector<MTPUser> &users) {
	return MTP_payments_paymentForm(
		MTP_flags(0),
		MTP_long(1),
		MTP_long(peerToUser(bot).bare),
		MTP_string(u"Test invoice"_q),
		MTP_string(u"A payment to a local page."_q),
		MTPWebDocument(),
		MTP_invoice(
			MTP_flags(MTPDinvoice::Flag::f_test),
			MTP_string(u"USD"_q),
			MTP_vector<MTPLabeledPrice>(1, MTP_labeledPrice(
				MTP_string(u"Item"_q),
				MTP_long(100))),
			MTPlong(),
			MTPVector<MTPlong>(),
			MTPstring(),
			MTPint()),
		MTP_long(peerToUser(bot).bare),
		MTP_string(url),
		MTPstring(),
		MTPDataJSON(),
		MTPVector<MTPPaymentFormMethod>(),
		MTPPaymentRequestedInfo(),
		MTPVector<MTPPaymentSavedCredentials>(),
		users);
}

} // namespace

struct Responder::Peer {
	ScenarioPeer source;
	PeerId id = 0;
	uint64 photoId = 0;
	uint64 storyMediaId = 0;
	uint64 botPhotoId = 0;
	uint64 widgetMediaId = 0;
	QByteArray small;
	QByteArray big;
};

struct Responder::Message {
	MsgId id = 0;
	PeerId from = 0;
	QString text;
	MTPVector<MTPMessageEntity> entities;
	TimeId date = 0;
	TimeId editDate = 0;
	MsgId replyTo = 0;
	std::vector<ScenarioReaction> reactions;
	std::vector<ScenarioButton> buttons;
	QString invoice;
	QString embed;
	QString poll;
	QStringList chosen;
	PeerId replyStory = 0;
	QString label;
	QString topic;
	MsgId topicId = 0;
	PeerId comments = 0;
	uint64 mediaId = 0;
	int views = -1;
	bool out = false;
	bool mention = false;
};

struct Responder::Media {
	enum class Type : uchar {
		Photo,
		Sticker,
		Voice,
		Video,
		Widget,
		Markdown,
	};
	uint64 id = 0;
	Type type = Type::Photo;
	QByteArray bytes;
	QSize size;
	int duration = 0;
	bool gif = false;
	bool round = false;
	bool emoji = false;
};

struct Responder::Chat {
	PeerId peer = 0;
	TextWithEntities draft;
	std::vector<Message> messages;
	MsgId readInbox = 0;
	MsgId readOutbox = 0;
	MsgId lastId = 0;
	int unread = 0;
	int pts = 100;
	int order = 0;
	bool pinned = false;
	bool muted = false;
	bool archived = false;
};

class Responder::Reader final {
public:
	explicit Reader(const mtpBuffer &buffer)
	: _from(buffer.constData())
	, _end(buffer.constData() + buffer.size()) {
	}

	template <typename Type>
	[[nodiscard]] Type read() {
		auto result = Type();
		if (_ok && !result.read(_from, _end)) {
			_ok = false;
		}
		return result;
	}

	[[nodiscard]] mtpTypeId type() {
		if (!_ok || _from >= _end) {
			_ok = false;
			return 0;
		}
		return mtpTypeId(*_from++);
	}

	[[nodiscard]] int32 integer() {
		return read<MTPint>().v;
	}

	[[nodiscard]] bool ok() const {
		return _ok;
	}

	[[nodiscard]] const mtpPrime *from() const {
		return _from;
	}

	[[nodiscard]] const mtpPrime *end() const {
		return _end;
	}

private:
	const mtpPrime *_from = nullptr;
	const mtpPrime *_end = nullptr;
	bool _ok = true;

};

Responder::Responder(Scenario scenario)
: _scenario(std::move(scenario)) {
	buildPeers();
	_calls = std::make_unique<CallResponder>(
		peerToUser(_peers.front()->id).bare,
		[=](MTPUpdate update) { pushShort(update); });
	if (!_scenario.wallet.isEmpty()) {
		_wallet = std::make_unique<WalletResponder>(
			_scenario.wallet,
			[=](const QString &key) {
				const auto found = peer(key);
				return found ? peerToUser(found->id).bare : uint64();
			});
	}
}

Responder::~Responder() = default;

const Scenario &Responder::scenario() const {
	return _scenario;
}

void Responder::setMainDc(int dcId) {
	_mainDc = dcId;
}

void Responder::buildPeers() {
	auto users = uint64(kUserIdBase);
	auto chats = uint64(kChatIdBase);
	auto channels = uint64(kChannelIdBase);
	auto photo = uint64(kPhotoIdBase);
	const auto add = [&](const ScenarioPeer &source, PeerId id) {
		auto peer = std::make_unique<Peer>();
		peer->source = source;
		peer->id = id;
		if (!source.avatar.isEmpty()) {
			const auto image = QImage(source.avatar);
			if (image.isNull()) {
				LOG(("Tele Demo: can't read avatar %1").arg(source.avatar));
			} else {
				peer->photoId = photo++;
				peer->small = Jpeg(image, 160);
				peer->big = Jpeg(image, 640);
			}
		}
		_peers.push_back(std::move(peer));
	};
	add(_scenario.self, peerFromUser(UserId(kSelfId)));
	for (const auto &source : _scenario.peers) {
		switch (source.kind) {
		case PeerKind::User:
		case PeerKind::Bot:
			add(source, peerFromUser(UserId(users++)));
			break;
		case PeerKind::Group:
			add(source, peerFromChat(ChatId(chats++)));
			break;
		case PeerKind::Supergroup:
		case PeerKind::Channel:
			add(source, peerFromChannel(ChannelId(channels++)));
			break;
		}
	}
}

auto Responder::peer(PeerId id) -> Peer* {
	for (const auto &peer : _peers) {
		if (peer->id == id) {
			return peer.get();
		}
	}
	return nullptr;
}

auto Responder::peer(const QString &key) -> Peer* {
	for (const auto &peer : _peers) {
		if (peer->source.key == key) {
			return peer.get();
		}
	}
	return nullptr;
}

auto Responder::chat(PeerId id) -> Chat* {
	for (const auto &chat : _chats) {
		if (chat->peer == id) {
			return chat.get();
		}
	}
	return nullptr;
}

auto Responder::ensureChat(PeerId id) -> Chat& {
	if (const auto existing = chat(id)) {
		return *existing;
	}
	auto created = std::make_unique<Chat>();
	created->peer = id;
	created->order = int(_chats.size());
	_chats.push_back(std::move(created));
	return *_chats.back();
}

PeerId Responder::peerFromInput(const MTPInputPeer &input) const {
	return input.match([](const MTPDinputPeerSelf &) {
		return peerFromUser(UserId(kSelfId));
	}, [](const MTPDinputPeerUser &data) {
		return peerFromUser(UserId(data.vuser_id().v));
	}, [](const MTPDinputPeerChat &data) {
		return peerFromChat(ChatId(data.vchat_id().v));
	}, [](const MTPDinputPeerChannel &data) {
		return peerFromChannel(ChannelId(data.vchannel_id().v));
	}, [](const MTPDinputPeerUserFromMessage &data) {
		return peerFromUser(UserId(data.vuser_id().v));
	}, [](const MTPDinputPeerChannelFromMessage &data) {
		return peerFromChannel(ChannelId(data.vchannel_id().v));
	}, [](const MTPDinputPeerEmpty &) {
		return PeerId();
	});
}

PeerId Responder::peerFromInput(const MTPInputUser &input) const {
	return input.match([](const MTPDinputUserSelf &) {
		return peerFromUser(UserId(kSelfId));
	}, [](const MTPDinputUser &data) {
		return peerFromUser(UserId(data.vuser_id().v));
	}, [](const MTPDinputUserFromMessage &data) {
		return peerFromUser(UserId(data.vuser_id().v));
	}, [](const MTPDinputUserEmpty &) {
		return PeerId();
	});
}

PeerId Responder::peerFromInput(const MTPInputChannel &input) const {
	return input.match([](const MTPDinputChannel &data) {
		return peerFromChannel(ChannelId(data.vchannel_id().v));
	}, [](const MTPDinputChannelFromMessage &data) {
		return peerFromChannel(ChannelId(data.vchannel_id().v));
	}, [](const MTPDinputChannelEmpty &) {
		return PeerId();
	});
}

MTPUser Responder::selfUser() const {
	return userMTP(*_peers.front());
}

auto Responder::peers() const -> std::vector<PeerInfo> {
	auto result = std::vector<PeerInfo>();
	for (const auto &peer : _peers) {
		const auto &source = peer->source;
		result.push_back({
			.key = source.key,
			.id = peer->id,
			.name = source.lastName.isEmpty()
				? source.firstName
				: (source.firstName + ' ' + source.lastName),
		});
	}
	return result;
}

auto Responder::messages(PeerId peer) const -> std::vector<MessageInfo> {
	auto result = std::vector<MessageInfo>();
	if (const auto found = const_cast<Responder*>(this)->chat(peer)) {
		for (const auto &message : found->messages) {
			auto label = message.label;
			if (label.isEmpty()) {
				for (const auto &[key, value] : _labels) {
					if (value == std::make_pair(peer, message.id)) {
						label = key;
					}
				}
			}
			result.push_back({
				.id = message.id,
				.label = label,
				.text = message.text,
				.out = message.out,
			});
		}
	}
	return result;
}

MTPUser Responder::userMTP(const Peer &peer) const {
	using Flag = MTPDuser::Flag;
	const auto &source = peer.source;
	const auto self = (peer.id == _peers.front()->id);
	const auto bot = (source.kind == PeerKind::Bot);
	auto flags = Flag::f_access_hash | Flag::f_first_name;
	if (self) {
		flags |= Flag::f_self;
	} else if (!bot) {
		flags |= Flag::f_contact | Flag::f_mutual_contact;
	}
	if (!bot) {
		flags |= Flag::f_status;
	} else {
		flags |= Flag::f_bot | Flag::f_bot_info_version;
		if (!source.webApp.isEmpty()) {
			flags |= Flag::f_bot_has_main_app;
		}
	}
	if (!source.lastName.isEmpty()) {
		flags |= Flag::f_last_name;
	}
	if (!source.username.isEmpty()) {
		flags |= Flag::f_username;
	}
	if (!source.phone.isEmpty()) {
		flags |= Flag::f_phone;
	}
	if (peer.photoId) {
		flags |= Flag::f_photo;
	}
	if (source.verified) {
		flags |= Flag::f_verified;
	}
	if (source.premium) {
		flags |= Flag::f_premium;
	}
	if (source.color >= 0) {
		flags |= Flag::f_color;
	}
	if (source.emojiStatus >= 0) {
		flags |= Flag::f_emoji_status;
	}
	const auto now = base::unixtime::now();
	const auto status = [&]() -> MTPUserStatus {
		const auto &text = source.status;
		if (self || text == u"online"_q) {
			return MTP_userStatusOnline(MTP_int(now + 365 * 86400));
		} else if (text.startsWith(u"offline"_q)) {
			const auto when = ParseTime(text.mid(7).trimmed(), now);
			return MTP_userStatusOffline(MTP_int(when ? when : now - 3600));
		}
		return MTP_userStatusRecently(MTP_flags(0));
	}();
	return MTP_user(
		MTP_flags(flags),
		MTP_long(peerToUser(peer.id).bare),
		MTP_long(kAccessHash),
		MTP_string(source.firstName),
		MTP_string(source.lastName),
		MTP_string(source.username),
		MTP_string(source.phone),
		(peer.photoId
			? MTPUserProfilePhoto(MTP_userProfilePhoto(
				MTP_flags(0),
				MTP_long(peer.photoId),
				MTPbytes(),
				MTP_int(_mainDc)))
			: MTPUserProfilePhoto()),
		status,
		MTP_int(bot ? 1 : 0),
		MTPVector<MTPRestrictionReason>(),
		MTPstring(),
		MTPstring(),
		EmojiStatusMTP(source.emojiStatus),
		MTPVector<MTPUsername>(),
		MTPRecentStory(),
		MTP_peerColor(
			MTP_flags(MTPDpeerColor::Flag::f_color),
			MTP_int(std::max(source.color, 0)),
			MTPlong()),
		MTPPeerColor(),
		MTPint(),
		MTPlong(),
		MTPlong(),
		MTPlong());
}

MTPChat Responder::chatMTP(const Peer &peer) const {
	const auto &source = peer.source;
	const auto photo = peer.photoId
		? MTP_chatPhoto(
			MTP_flags(0),
			MTP_long(peer.photoId),
			MTPbytes(),
			MTP_int(_mainDc))
		: MTP_chatPhotoEmpty();
	const auto date = _started - 30 * 86400;
	if (source.kind == PeerKind::Group) {
		using Flag = MTPDchat::Flag;
		return MTP_chat(
			MTP_flags(source.admin ? Flag::f_creator : Flag()),
			MTP_long(peerToChat(peer.id).bare),
			MTP_string(source.firstName),
			photo,
			MTP_int(int(source.members.size()) + 1),
			MTP_int(date),
			MTP_int(1),
			MTPInputChannel(),
			MTPChatAdminRights(),
			MTPChatBannedRights());
	}
	using Flag = MTPDchannel::Flag;
	auto flags = Flag::f_access_hash
		| Flag::f_participants_count
		| ((source.kind == PeerKind::Channel)
			? Flag::f_broadcast
			: Flag::f_megagroup);
	if (!source.username.isEmpty()) {
		flags |= Flag::f_username;
	}
	if (source.verified) {
		flags |= Flag::f_verified;
	}
	if (source.forum) {
		flags |= Flag::f_forum;
	}
	if (source.admin) {
		flags |= Flag::f_creator;
	}
	if (source.color >= 0) {
		flags |= Flag::f_color;
	}
	if (source.emojiStatus >= 0) {
		flags |= Flag::f_emoji_status;
	}
	if (source.left) {
		flags |= Flag::f_left;
	}
	const auto count = source.subscribers
		? source.subscribers
		: int(source.members.size()) + 1;
	return MTP_channel(
		MTP_flags(flags),
		MTP_long(peerToChannel(peer.id).bare),
		MTP_long(kAccessHash),
		MTP_string(source.firstName),
		MTP_string(source.username),
		photo,
		MTP_int(date),
		MTPVector<MTPRestrictionReason>(),
		MTPChatAdminRights(),
		MTPChatBannedRights(),
		MTPChatBannedRights(),
		MTP_int(count),
		MTPVector<MTPUsername>(),
		MTPRecentStory(),
		MTP_peerColor(
			MTP_flags(MTPDpeerColor::Flag::f_color),
			MTP_int(std::max(source.color, 0)),
			MTPlong()),
		MTPPeerColor(),
		EmojiStatusMTP(source.emojiStatus),
		MTPint(),
		MTPint(),
		MTPlong(),
		MTPlong(),
		MTPlong(),
		MTPlong(),
		MTPint());
}

MTPVector<MTPUser> Responder::usersMTP() const {
	auto result = QVector<MTPUser>();
	for (const auto &peer : _peers) {
		if (peer->id.is<UserId>()) {
			result.push_back(userMTP(*peer));
		}
	}
	return MTP_vector<MTPUser>(std::move(result));
}

MTPVector<MTPChat> Responder::chatsMTP() const {
	auto result = QVector<MTPChat>();
	for (const auto &peer : _peers) {
		if (!peer->id.is<UserId>()) {
			result.push_back(chatMTP(*peer));
		}
	}
	return MTP_vector<MTPChat>(std::move(result));
}

MTPPeerNotifySettings Responder::notifyMTP(bool muted) const {
	using Flag = MTPDpeerNotifySettings::Flag;
	return MTP_peerNotifySettings(
		MTP_flags((muted || _scenario.notifications)
			? Flag::f_mute_until
			: Flag()),
		MTPBool(),
		MTPBool(),
		MTP_int(muted ? kForever : 0),
		MTPNotificationSound(),
		MTPNotificationSound(),
		MTPNotificationSound(),
		MTPBool(),
		MTPBool(),
		MTPNotificationSound(),
		MTPNotificationSound(),
		MTPNotificationSound());
}

MTPMessageReactions Responder::reactionsMTP(const Message &message) const {
	using Flag = MTPDmessageReactions::Flag;
	const auto self = _peers.front()->id;
	auto results = QVector<MTPReactionCount>();
	auto recent = QVector<MTPMessagePeerReaction>();
	auto order = 0;
	for (const auto &reaction : message.reactions) {
		const auto emoji = MTP_reactionEmoji(MTP_string(reaction.emoji));
		const auto mine = reaction.by.contains(u"me"_q);
		using CountFlag = MTPDreactionCount::Flag;
		results.push_back(MTP_reactionCount(
			MTP_flags(mine ? CountFlag::f_chosen_order : CountFlag()),
			MTP_int(mine ? ++order : 0),
			emoji,
			MTP_int(reaction.count)));
		for (const auto &key : reaction.by) {
			const auto by = (key == u"me"_q)
				? self
				: [&] {
					for (const auto &peer : _peers) {
						if (peer->source.key == key) {
							return peer->id;
						}
					}
					return PeerId();
				}();
			if (by) {
				recent.push_back(MTP_messagePeerReaction(
					MTP_flags(reaction.unread
						? MTPDmessagePeerReaction::Flag::f_unread
						: MTPDmessagePeerReaction::Flag()),
					peerToMTP(by),
					MTP_int(message.date),
					emoji));
			}
		}
	}
	return MTP_messageReactions(
		MTP_flags(Flag::f_can_see_list
			| (recent.isEmpty() ? Flag() : Flag::f_recent_reactions)),
		MTP_vector<MTPReactionCount>(std::move(results)),
		MTP_vector<MTPMessagePeerReaction>(std::move(recent)),
		MTPVector<MTPMessageReactor>());
}

MTPMessage Responder::messageMTP(
		const Chat &chat,
		const Message &message) const {
	using Flag = MTPDmessage::Flag;
	using Flags = MTPDmessage::Flags;
	const auto post = chat.peer.is<ChannelId>()
		&& [&] {
			const auto owner = const_cast<Responder*>(this)->peer(chat.peer);
			return owner && owner->source.kind == PeerKind::Channel;
		}();
	auto flags = Flags();
	if (message.out) {
		flags |= Flag::f_out;
	}
	if (message.mention) {
		flags |= Flag::f_mentioned | Flag::f_media_unread;
	}
	if (post) {
		flags |= Flag::f_post | Flag::f_views;
	} else {
		flags |= Flag::f_from_id;
	}
	const auto inTopic = message.topicId && (message.topicId != message.id);
	const auto replyTo = message.replyTo
		? message.replyTo
		: inTopic
		? message.topicId
		: MsgId();
	if (replyTo || message.replyStory) {
		flags |= Flag::f_reply_to;
	}
	if (message.comments) {
		flags |= Flag::f_replies;
	}
	if (!message.entities.v.isEmpty()) {
		flags |= Flag::f_entities;
	}
	if (!message.reactions.empty()) {
		flags |= Flag::f_reactions;
	}
	if (message.editDate) {
		flags |= Flag::f_edit_date;
	}
	if (message.mediaId) {
		flags |= Flag::f_media;
	}
	if (!message.embed.isEmpty() || !message.poll.isEmpty()) {
		flags |= Flag::f_media;
	}
	if (!message.invoice.isEmpty()) {
		flags |= Flag::f_media | Flag::f_reply_markup;
	}
	if (!message.buttons.empty()) {
		flags |= Flag::f_reply_markup;
	}
	using ReplyFlag = MTPDmessageReplyHeader::Flag;
	return MTP_message(
		MTP_flags(flags),
		MTP_int(int(message.id.bare)),
		peerToMTP(message.from),
		MTPint(),
		MTPstring(),
		peerToMTP(chat.peer),
		MTPPeer(),
		MTPMessageFwdHeader(),
		MTPlong(),
		MTPlong(),
		MTPPeer(),
		(message.replyStory ? MTP_messageReplyStoryHeader(
			peerToMTP(message.replyStory),
			MTP_int(1)) : MTP_messageReplyHeader(
			MTP_flags(ReplyFlag::f_reply_to_msg_id
				| (inTopic ? ReplyFlag::f_forum_topic : ReplyFlag())),
			MTP_int(int(replyTo.bare)),
			MTPPeer(),
			MTPMessageFwdHeader(),
			MTPMessageMedia(),
			MTPint(),
			MTPstring(),
			MTPVector<MTPMessageEntity>(),
			MTPint(),
			MTPint(),
			MTPbytes(),
			MTPVector<MTPRichText>())),
		MTP_int(message.date),
		MTP_string(message.text),
		(!message.invoice.isEmpty()
			? InvoiceMediaMTP()
			: !message.embed.isEmpty()
			? EmbedMediaMTP(message.embed)
			: !message.poll.isEmpty()
			? PollMediaMTP(message.id, message.poll, message.chosen)
			: mediaMTP(message.mediaId)),
		(!message.invoice.isEmpty()
			? PayButtonMTP()
			: message.buttons.empty()
			? MTPReplyMarkup()
			: ButtonsMTP(message.buttons)),
		message.entities,
		MTP_int(std::max(message.views, 1)),
		MTP_int(0),
		(message.comments
			? MTP_messageReplies(
				MTP_flags(MTPDmessageReplies::Flag::f_comments),
				MTP_int(2),
				MTP_int(1),
				MTPVector<MTPPeer>(),
				MTP_long(peerToChannel(message.comments).bare),
				MTPint(),
				MTPint())
			: MTPMessageReplies()),
		MTP_int(message.editDate),
		MTPstring(),
		MTPlong(),
		reactionsMTP(message),
		MTPVector<MTPRestrictionReason>(),
		MTPint(),
		MTPint(),
		MTPlong(),
		MTPFactCheck(),
		MTPint(),
		MTPlong(),
		MTPSuggestedPost(),
		MTPint(),
		MTPstring(),
		MTPRichMessage());
}

MTPDialog Responder::dialogMTP(const Chat &chat) const {
	using Flag = MTPDdialog::Flag;
	auto flags = MTPDdialog::Flags();
	if (chat.pinned) {
		flags |= Flag::f_pinned;
	}
	if (chat.peer.is<ChannelId>()) {
		flags |= Flag::f_pts;
	}
	if (chat.archived) {
		flags |= Flag::f_folder_id;
	}
	using DraftFlag = MTPDdraftMessage::Flag;
	const auto draft = !chat.draft.empty();
	if (draft) {
		flags |= Flag::f_draft;
	}
	const auto top = chat.messages.empty()
		? MsgId()
		: chat.messages.back().id;
	return MTP_dialog(
		MTP_flags(flags),
		peerToMTP(chat.peer),
		MTP_int(int(top.bare)),
		MTP_int(int(chat.readInbox.bare)),
		MTP_int(int(chat.readOutbox.bare)),
		MTP_int(chat.unread),
		MTP_int(0),
		MTP_int(0),
		MTP_int(0),
		notifyMTP(chat.muted),
		MTP_int(chat.pts),
		(draft
			? MTP_draftMessage(
				MTP_flags(DraftFlag::f_entities),
				MTPInputReplyTo(),
				MTP_string(chat.draft.text),
				Api::EntitiesToMTP(_session, chat.draft.entities),
				MTPInputMedia(),
				MTP_int(_started),
				MTPlong(),
				MTPSuggestedPost(),
				MTPRichMessage(),
				MTPInputAiComposeStyle())
			: MTPDraftMessage()),
		MTP_int(chat.archived ? 1 : 0),
		MTPint());
}

void Responder::start(not_null<Main::Session*> session) {
	_session = session;
	session->lifetime().add([=] {
		if (_session == session) {
			_session = nullptr;
		}
	});
	_started = base::unixtime::now();
	_startedAt = crl::now();
	buildMessages();
	runEvents();
	crl::on_main(session, [=] { startScripts(); });
}

void Responder::startScripts() {
	if (_scenario.scripts.isEmpty()) {
		return;
	}
	for (const auto &path : _scenario.scripts) {
		auto file = QFile(path);
		const auto error = file.open(QIODevice::ReadOnly)
			? Scripting::InstallScript(
				QFileInfo(path).fileName(),
				file.readAll())
			: file.errorString();
		if (!error.isEmpty()) {
			LOG(("Tele Demo: script %1: %2").arg(path, error));
		}
	}
	const auto session = not_null(_session);
	Scripting::RescanScripts(session);
	for (const auto &id : _scenario.scriptsOn) {
		Scripting::SetScriptEnabled(session, id, true);
		Scripting::WhenScriptStarted(session, id, crl::guard(session, [=] {
			Scripting::ApproveScript(session, id);
		}));
	}
}

uint64 Responder::addMedia(const ScenarioMessage &message) {
	if (message.media.isEmpty()) {
		return 0;
	}
	auto file = QFile(message.media);
	if (!file.open(QIODevice::ReadOnly)) {
		LOG(("Tele Demo: can't read media %1").arg(message.media));
		return 0;
	}
	using Type = Media::Type;
	auto media = std::make_unique<Media>();
	media->id = kMediaIdBase + _media.size();
	media->type = message.media.endsWith(u".ogg"_q)
		? Type::Voice
		: (message.media.endsWith(u".webp"_q)
			|| message.media.endsWith(u".tgs"_q))
		? Type::Sticker
		: message.media.endsWith(u".mp4"_q)
		? Type::Video
		: message.media.endsWith(u".html"_q)
		? Type::Widget
		: message.media.endsWith(u".md"_q)
		? Type::Markdown
		: Type::Photo;
	media->bytes = file.readAll();
	media->duration = std::max(message.duration, 1);
	media->gif = message.gif;
	media->round = message.round;
	if (media->type == Type::Widget) {
		media->bytes = qCompress(media->bytes).mid(sizeof(quint32));
	} else if (media->type == Type::Video) {
		using Info = Ui::PreparedFileInformation::Video;
		const auto read = ::Media::Clip::PrepareForSending(
			message.media,
			media->bytes);
		if (const auto video = std::get_if<Info>(&read.media)) {
			media->size = video->thumbnail.size();
			media->duration = std::max(int(video->duration / 1000), 1);
		}
	} else if (message.media.endsWith(u".tgs"_q)) {
		media->size = QSize(512, 512);
	} else if (media->type != Type::Voice
		&& media->type != Type::Markdown) {
		media->size = QImage::fromData(media->bytes).size();
	}
	_media.push_back(std::move(media));
	return _media.back()->id;
}

MTPStoryItem Responder::storyMTP(uint64 mediaId) const {
	return MTP_storyItem(
		MTP_flags(MTPDstoryItem::Flag::f_public),
		MTP_int(1),
		MTP_int(_started - 3600),
		MTPPeer(),
		MTPStoryFwdHeader(),
		MTP_int(_started + 82800),
		MTPstring(),
		MTPVector<MTPMessageEntity>(),
		mediaMTP(mediaId),
		MTPVector<MTPMediaArea>(),
		MTPVector<MTPPrivacyRule>(),
		MTPStoryViews(),
		MTPReaction(),
		MTPVector<MTPint>(),
		MTPDocument());
}

MTPMessageMedia Responder::mediaMTP(uint64 id) const {
	using Type = Media::Type;
	const auto i = ranges::find(_media, id, [](const auto &media) {
		return media->id;
	});
	if (i == end(_media)) {
		return MTPMessageMedia();
	}
	const auto &media = **i;
	if (media.type == Type::Widget) {
		return MTP_messageMediaWidget(
			MTP_flags(0),
			MTP_int(0),
			MTP_int(0),
			MTP_bytes(media.bytes),
			MTPstring(),
			MTPlong(),
			MTPstring(),
			MTPlong());
	} else if (media.type == Type::Photo) {
		return MTP_messageMediaPhoto(
			MTP_flags(MTPDmessageMediaPhoto::Flag::f_photo),
			MTP_photo(
				MTP_flags(0),
				MTP_long(id),
				MTP_long(kAccessHash),
				MTP_bytes(),
				MTP_int(_started),
				MTP_vector<MTPPhotoSize>(1, MTP_photoSize(
					MTP_string("x"),
					MTP_int(media.size.width()),
					MTP_int(media.size.height()),
					MTP_int(int(media.bytes.size())))),
				MTPVector<MTPVideoSize>(),
				MTP_int(_mainDc)),
			MTPint(),
			MTPDocument());
	}
	const auto voice = (media.type == Type::Voice);
	const auto video = (media.type == Type::Video);
	const auto markdown = (media.type == Type::Markdown);
	auto attributes = QVector<MTPDocumentAttribute>();
	if (voice) {
		using Flag = MTPDdocumentAttributeAudio::Flag;
		auto waveform = QByteArray(63, char(0));
		for (auto i = 0; i != 63; ++i) {
			waveform[i] = char((i * 73 + i * i * 11) & 0xFF);
		}
		attributes.push_back(MTP_documentAttributeAudio(
			MTP_flags(Flag::f_voice | Flag::f_waveform),
			MTP_int(media.duration),
			MTPstring(),
			MTPstring(),
			MTP_bytes(waveform)));
	} else if (video) {
		using Flag = MTPDdocumentAttributeVideo::Flag;
		attributes.push_back(MTP_documentAttributeVideo(
			MTP_flags(Flag::f_supports_streaming
				| (media.round ? Flag::f_round_message : Flag())),
			MTP_double(media.duration),
			MTP_int(media.size.width()),
			MTP_int(media.size.height()),
			MTPint(),
			MTPdouble(),
			MTPstring()));
		if (media.gif) {
			attributes.push_back(MTP_documentAttributeAnimated());
		}
	} else if (media.emoji) {
		attributes.push_back(MTP_documentAttributeImageSize(
			MTP_int(media.size.width()),
			MTP_int(media.size.height())));
		attributes.push_back(MTP_documentAttributeCustomEmoji(
			MTP_flags(MTPDdocumentAttributeCustomEmoji::Flag::f_free),
			MTP_string(QString::fromUtf8("\xF0\x9F\x99\x82")),
			MTP_inputStickerSetEmpty()));
	} else if (markdown) {
		attributes.push_back(MTP_documentAttributeFilename(
			MTP_string("notes.md")));
	} else {
		attributes.push_back(MTP_documentAttributeImageSize(
			MTP_int(media.size.width()),
			MTP_int(media.size.height())));
		attributes.push_back(MTP_documentAttributeSticker(
			MTP_flags(0),
			MTP_string(QString::fromUtf8("\xF0\x9F\x99\x82")),
			MTP_inputStickerSetEmpty(),
			MTPMaskCoords()));
	}
	using Flag = MTPDmessageMediaDocument::Flag;
	return MTP_messageMediaDocument(
		MTP_flags(Flag::f_document | (voice ? Flag::f_voice : Flag())),
		MTP_document(
			MTP_flags(0),
			MTP_long(id),
			MTP_long(kAccessHash),
			MTP_bytes(),
			MTP_int(_started),
			MTP_string(voice
				? "audio/ogg"
				: video
				? "video/mp4"
				: markdown
				? "text/markdown"
				: media.bytes.startsWith("\x1f\x8b")
				? "application/x-tgsticker"
				: "image/webp"),
			MTP_long(media.bytes.size()),
			MTPVector<MTPPhotoSize>(),
			MTPVector<MTPVideoSize>(),
			MTP_int(_mainDc),
			MTP_vector<MTPDocumentAttribute>(std::move(attributes))),
		MTPVector<MTPDocument>(),
		MTPPhoto(),
		MTPint(),
		MTPint());
}

MTPmessages_AvailableReactions Responder::availableReactionsMTP() const {
	using Flag = MTPDavailableReaction::Flag;
	const auto document = [&](uint64 id) {
		const auto media = mediaMTP(id);
		const auto value = (media.type() == mtpc_messageMediaDocument)
			? media.c_messageMediaDocument().vdocument()
			: nullptr;
		return value
			? MTPDocument(*value)
			: MTPDocument(MTP_documentEmpty(MTP_long(id)));
	};
	const auto appear = document(_reactionMedia[0]);
	const auto select = document(_reactionMedia[1]);
	const auto center = document(_reactionMedia[2]);
	const auto around = document(_reactionMedia[3]);
	auto list = QVector<MTPAvailableReaction>();
	for (const auto emoji : {
		"\xf0\x9f\x91\x8d",
		"\xe2\x9d\xa4",
		"\xf0\x9f\x94\xa5",
		"\xf0\x9f\x8e\x89",
		"\xf0\x9f\x98\x81",
		"\xf0\x9f\x98\xa2",
	}) {
		const auto text = MTP_string(QString::fromUtf8(emoji));
		list.push_back(MTP_availableReaction(
			MTP_flags(Flag::f_around_animation | Flag::f_center_icon),
			text,
			text,
			center,
			appear,
			select,
			select,
			around,
			around,
			center));
	}
	return MTP_messages_availableReactions(
		MTP_int(1),
		MTP_vector<MTPAvailableReaction>(std::move(list)));
}

void Responder::buildMessages() {
	_media.clear();
	for (const auto name : { "appear", "select", "center", "effect1" }) {
		const auto index = int(_media.size());
		_reactionMedia[index] = addMedia({
			.media = u":/animations/star_reaction_%1.tgs"_q.arg(
				QString::fromLatin1(name)),
		});
	}
	for (auto i = 0; i != _scenario.emoji.size(); ++i) {
		if (addMedia({ .media = _scenario.emoji[i] })) {
			_media.back()->id = kEmojiIdBase + i;
			_media.back()->emoji = true;
		}
	}
	_chats.clear();
	_labels.clear();
	const auto now = _started;
	const auto self = _peers.front()->id;
	for (const auto &peer : _peers) {
		peer->storyMediaId = addMedia({ .media = peer->source.story });
		peer->widgetMediaId = addMedia({ .media = peer->source.widget });
		peer->botPhotoId = addMedia({ .media = peer->source.botPhoto });
	}
	struct Pending {
		Chat *chat = nullptr;
		Message *message = nullptr;
		QString reply;
		int chatIndex = 0;
		int index = 0;
	};
	auto pending = std::vector<Pending>();
	auto chatIndex = 0;
	for (const auto &source : _scenario.chats) {
		const auto owner = peer(source.peer);
		if (!owner) {
			continue;
		}
		auto &chat = ensureChat(owner->id);
		chat.draft = ParseText(source.draft);
		chat.pinned = source.pinned;
		chat.archived = source.archived;
		chat.muted = source.muted;
		const auto count = int(source.messages.size());
		const auto last = now - 60 * (2 + 11 * chatIndex);
		auto previous = TimeId(0);
		for (auto i = 0; i != count; ++i) {
			const auto &item = source.messages[i];
			auto message = Message();
			message.out = item.out;
			message.from = item.out
				? self
				: !item.from.isEmpty()
				? [&] {
					const auto from = peer(item.from);
					return from ? from->id : owner->id;
				}()
				: owner->id;
			const auto text = ParseText(item.text);
			message.text = text.text;
			message.entities = Api::EntitiesToMTP(_session, text.entities);
			const auto explicitDate = ParseTime(item.time, now);
			message.date = std::max(
				explicitDate ? explicitDate : (last - 90 * (count - 1 - i)),
				previous);
			previous = message.date;
			message.editDate = item.edited ? message.date + 60 : 0;
			message.reactions = item.reactions;
			message.buttons = item.buttons;
			message.invoice = item.invoice;
			message.embed = item.embed;
			message.poll = item.poll;
			if (const auto author = peer(item.replyStory)) {
				message.replyStory = author->id;
			}
			message.mediaId = addMedia(item);
			message.label = item.label;
			message.topic = item.topic;
			if (const auto group = peer(item.comments)) {
				message.comments = group->id;
			}
			message.views = (item.views >= 0)
				? item.views
				: std::max(owner->source.subscribers / 3, 1);
			chat.messages.push_back(std::move(message));
		}
		++chatIndex;
	}
	for (const auto &chat : _chats) {
		auto index = 0;
		for (auto &message : chat->messages) {
			const auto &source = _scenario.chats[chat->order].messages[index];
			pending.push_back({
				.chat = chat.get(),
				.message = &message,
				.reply = source.reply,
				.chatIndex = chat->order,
				.index = index,
			});
			++index;
		}
	}
	ranges::sort(pending, [](const Pending &a, const Pending &b) {
		return std::tie(a.message->date, a.chatIndex, a.index)
			< std::tie(b.message->date, b.chatIndex, b.index);
	});
	_lastId = kFirstMessageId;
	for (const auto &entry : pending) {
		if (entry.chat->peer.is<ChannelId>()) {
			entry.message->id = ++entry.chat->lastId;
		} else {
			entry.message->id = ++_lastId;
		}
		if (!entry.message->label.isEmpty()) {
			_labels[entry.message->label] = {
				entry.chat->peer,
				entry.message->id,
			};
		}
	}
	for (const auto &entry : pending) {
		if (!entry.reply.isEmpty()) {
			entry.message->replyTo = findLabel(entry.chat->peer, entry.reply);
		}
	}
	for (const auto &chat : _chats) {
		for (auto &message : chat->messages) {
			if (!message.topic.isEmpty()) {
				message.topicId = ranges::find(
					chat->messages,
					message.topic,
					&Message::topic)->id;
			}
		}
	}
	for (const auto &chat : _chats) {
		const auto &source = _scenario.chats[chat->order];
		auto incoming = std::vector<MsgId>();
		for (const auto &message : chat->messages) {
			if (!message.out) {
				incoming.push_back(message.id);
			}
		}
		const auto top = chat->messages.empty()
			? MsgId()
			: chat->messages.back().id;
		const auto unread = std::min(source.unread, int(incoming.size()));
		chat->unread = unread;
		chat->readInbox = unread
			? MsgId(incoming[incoming.size() - unread].bare - 1)
			: top;
		chat->readOutbox = source.outboxRead ? top : MsgId();
	}
}

MsgId Responder::findLabel(PeerId chat, const QString &label) const {
	if (label == u"last"_q || label == u"lastOut"_q) {
		return lastOutgoing(chat);
	}
	const auto i = _labels.find(label);
	return (i != end(_labels) && i->second.first == chat)
		? i->second.second
		: MsgId();
}

MsgId Responder::lastOutgoing(PeerId peer) const {
	const auto owner = const_cast<Responder*>(this)->chat(peer);
	if (!owner) {
		return MsgId();
	}
	for (const auto &message : ranges::views::reverse(owner->messages)) {
		if (message.out) {
			return message.id;
		}
	}
	return MsgId();
}

MsgId Responder::nextId(PeerId peer) {
	if (peer.is<ChannelId>()) {
		return ++ensureChat(peer).lastId;
	}
	return ++_lastId;
}

int Responder::nextPts(PeerId peer, int count) {
	if (peer.is<ChannelId>()) {
		auto &chat = ensureChat(peer);
		chat.pts += count;
		return chat.pts;
	}
	_pts += count;
	return _pts;
}

void Responder::handle(
		not_null<MTP::Instance*> instance,
		mtpRequestId requestId,
		mtpBuffer request) {
	auto reader = Reader(request);
	auto type = reader.type();
	if (type == kInvokeWithoutUpdates) {
		type = reader.type();
	}
	auto delay = crl::time(15);
	auto reply = answer(type, reader, delay);
	if (!reply) {
		const auto name = MethodName(type);
		const auto count = ++_unhandledCounts[name];
		if (count <= 3 || !(count % 50)) {
			LOG(("Tele Demo: unhandled %1 (%2)").arg(name).arg(count));
		}
		reply = Error(u"DEMO_UNSUPPORTED"_q);
	} else if (!reader.ok()) {
		LOG(("Tele Demo: can't read %1").arg(MethodName(type)));
		reply = Error(u"DEMO_BAD_REQUEST"_q);
	}
	if (reply->isEmpty()) {
		return;
	}
	base::call_delayed(delay, instance.get(), [=, buffer = *reply] {
		instance->processCallback(MTP::Response{
			.reply = buffer,
			.requestId = requestId,
		});
	});
}

std::optional<mtpBuffer> Responder::answer(
		mtpTypeId type,
		Reader &reader,
		crl::time &delay) {
	const auto now = base::unixtime::now();
	const auto boolTrue = [] {
		return Serialize(MTPBool(MTP_boolTrue()));
	};
	switch (type) {
	case mtpc_help_getConfig: return config();
	case mtpc_help_getAppConfig: {
		auto values = QVector<MTPJSONObjectValue>();
		if (_wallet) {
			values.push_back(MTP_jsonObjectValue(
				MTP_string("wallet_staking"),
				MTP_jsonBool(MTP_boolTrue())));
		}
		if (!_scenario.mapsToken.isEmpty()) {
			values.push_back(MTP_jsonObjectValue(
				MTP_string("tdesktop_config_map"),
				MTP_jsonObject(MTP_vector<MTPJSONObjectValue>(
					1,
					MTP_jsonObjectValue(
						MTP_string("maps"),
						MTP_jsonString(
							MTP_string(_scenario.mapsToken)))))));
		}
		return Serialize(MTPhelp_AppConfig(MTP_help_appConfig(
			MTP_int(1),
			MTP_jsonObject(
				MTP_vector<MTPJSONObjectValue>(std::move(values))))));
	}
	case mtpc_updates_getState:
		return Serialize(MTPupdates_State(MTP_updates_state(
			MTP_int(_pts),
			MTP_int(0),
			MTP_int(now),
			MTP_int(0),
			MTP_int(0))));
	case mtpc_updates_getDifference:
		return Serialize(MTPupdates_Difference(
			MTP_updates_differenceEmpty(MTP_int(now), MTP_int(0))));
	case mtpc_updates_getChannelDifference: {
		const auto flags = reader.integer();
		Q_UNUSED(flags);
		const auto channel = peerFromInput(reader.read<MTPInputChannel>());
		const auto pts = chat(channel) ? chat(channel)->pts : 100;
		return Serialize(MTPupdates_ChannelDifference(
			MTP_updates_channelDifferenceEmpty(
				MTP_flags(MTPDupdates_channelDifferenceEmpty::Flag::f_final),
				MTP_int(pts),
				MTP_int(30))));
	}
	case mtpc_account_updateStatus:
	case mtpc_messages_setTyping:
	case mtpc_channels_readHistory:
		return boolTrue();
	case mtpc_account_getNotifySettings: return Serialize(notifyMTP(false));
	case mtpc_messages_getAvailableReactions:
		return Serialize(availableReactionsMTP());
	case mtpc_account_getPassword:
		return Serialize(MTPaccount_Password(MTP_account_password(
			MTP_flags(0),
			MTPPasswordKdfAlgo(),
			MTPbytes(),
			MTPlong(),
			MTPstring(),
			MTPstring(),
			MTP_passwordKdfAlgoModPow(
				MTP_bytes(QByteArray(8, 's')),
				MTP_bytes(QByteArray(16, 's')),
				MTP_int(3),
				MTP_bytes(QByteArray(256, 'p'))),
			MTP_securePasswordKdfAlgoPBKDF2HMACSHA512iter100000(
				MTP_bytes(QByteArray(8, 's'))),
			MTP_bytes(QByteArray(256, 'r')),
			MTPint(),
			MTPstring())));
	case mtpc_langpack_getLanguages: {
		auto languages = QVector<MTPLangPackLanguage>();
		for (const auto &[code, name, native] : {
			std::tuple{ "en", "English", "English" },
			std::tuple{ "ru", "Russian", "Русский" },
			std::tuple{ "uk", "Ukrainian", "Українська" },
		}) {
			languages.push_back(MTP_langPackLanguage(
				MTP_flags(MTPDlangPackLanguage::Flag::f_official),
				MTP_string(name),
				MTP_string(native),
				MTP_string(code),
				MTPstring(),
				MTP_string(code),
				MTP_int(1),
				MTP_int(1),
				MTP_string()));
		}
		return Serialize(MTPVector<MTPLangPackLanguage>(
			MTP_vector<MTPLangPackLanguage>(std::move(languages))));
	}
	case mtpc_help_getPromoData:
		return Serialize(MTPhelp_PromoData(
			MTP_help_promoDataEmpty(MTP_int(now + 3600))));
	case mtpc_help_getTermsOfServiceUpdate:
		return Serialize(MTPhelp_TermsOfServiceUpdate(
			MTP_help_termsOfServiceUpdateEmpty(MTP_int(now + 3600))));
	case mtpc_messages_search: {
		const auto flags = reader.integer();
		const auto peer = peerFromInput(reader.read<MTPInputPeer>());
		reader.read<MTPstring>();
		if (flags & (1 << 0)) {
			reader.read<MTPInputPeer>();
		}
		if (flags & (1 << 2)) {
			reader.read<MTPInputPeer>();
		}
		if (flags & (1 << 3)) {
			reader.read<MTPVector<MTPReaction>>();
		}
		if (flags & (1 << 1)) {
			reader.integer();
		}
		return mediaSearch(peer, reader.read<MTPMessagesFilter>().type());
	}
	case mtpc_messages_searchGlobal: {
		const auto flags = reader.integer();
		if (flags & (1 << 0)) {
			reader.integer();
		}
		if (flags & (1 << 4)) {
			reader.read<MTPInputChannel>();
		}
		const auto query = qs(reader.read<MTPstring>());
		return globalSearch(query);
	}
	case mtpc_messages_getScheduledHistory:
	case mtpc_messages_getSavedHistory:
		return Serialize(MTPmessages_Messages(MTP_messages_messages(
			MTP_vector<MTPMessage>(),
			MTPVector<MTPForumTopic>(),
			MTP_vector<MTPChat>(),
			MTP_vector<MTPUser>())));
	case mtpc_contacts_getContacts: {
		auto contacts = QVector<MTPContact>();
		for (const auto &peer : _peers) {
			if (peer->id != _peers.front()->id
				&& peer->source.kind == PeerKind::User) {
				contacts.push_back(MTP_contact(
					MTP_long(peerToUser(peer->id).bare),
					MTP_bool(true)));
			}
		}
		return Serialize(MTPcontacts_Contacts(MTP_contacts_contacts(
			MTP_vector<MTPContact>(std::move(contacts)),
			MTP_int(0),
			usersMTP())));
	}
	case mtpc_messages_getDialogFilters: {
		auto filters = QVector<MTPDialogFilter>(1, MTP_dialogFilterDefault());
		auto id = 2;
		for (const auto &folder : _scenario.folders) {
			auto include = QVector<MTPInputPeer>();
			for (const auto &key : folder.chats) {
				const auto found = peer(key);
				if (!found) {
					continue;
				}
				if (found->id.is<UserId>()) {
					include.push_back(MTP_inputPeerUser(
						MTP_long(peerToUser(found->id).bare),
						MTP_long(kAccessHash)));
				} else if (found->id.is<ChatId>()) {
					include.push_back(MTP_inputPeerChat(
						MTP_long(peerToChat(found->id).bare)));
				} else {
					include.push_back(MTP_inputPeerChannel(
						MTP_long(peerToChannel(found->id).bare),
						MTP_long(kAccessHash)));
				}
			}
			using Flag = MTPDdialogFilter::Flag;
			filters.push_back(MTP_dialogFilter(
				MTP_flags(folder.emoji.isEmpty()
					? Flag()
					: Flag::f_emoticon),
				MTP_int(id++),
				MTP_textWithEntities(
					MTP_string(folder.title),
					MTP_vector<MTPMessageEntity>()),
				MTP_string(folder.emoji),
				MTPint(),
				MTP_vector<MTPInputPeer>(),
				MTP_vector<MTPInputPeer>(std::move(include)),
				MTP_vector<MTPInputPeer>()));
		}
		return Serialize(MTPmessages_DialogFilters(
			MTP_messages_dialogFilters(
				MTP_flags(0),
				MTP_vector<MTPDialogFilter>(std::move(filters)))));
	}
	case mtpc_messages_getDialogs: {
		const auto flags = reader.integer();
		const auto folder = (flags & (1 << 1)) ? reader.integer() : 0;
		const auto offsetDate = reader.integer();
		const auto offsetId = reader.integer();
		[[maybe_unused]] const auto offsetPeer = reader.read<MTPInputPeer>();
		return dialogs(
			!offsetDate && !offsetId,
			(flags & (1 << 0)) != 0,
			(folder != 0));
	}
	case mtpc_messages_getPinnedDialogs: {
		const auto folder = reader.integer();
		auto pinned = std::vector<PeerId>();
		if (!folder) {
			for (const auto &chat : _chats) {
				if (chat->pinned) {
					pinned.push_back(chat->peer);
				}
			}
		}
		return peerDialogs(pinned);
	}
	case mtpc_messages_getPeerDialogs: {
		const auto list = reader.read<MTPVector<MTPInputDialogPeer>>();
		auto peers = std::vector<PeerId>();
		for (const auto &item : list.v) {
			item.match([&](const MTPDinputDialogPeer &data) {
				peers.push_back(peerFromInput(data.vpeer()));
			}, [](const auto &) {});
		}
		return peerDialogs(peers);
	}
	case mtpc_messages_getHistory: {
		const auto peer = peerFromInput(reader.read<MTPInputPeer>());
		delay = _scenario.loadDelay;
		const auto offsetId = reader.integer();
		const auto offsetDate = reader.integer();
		const auto addOffset = reader.integer();
		const auto limit = reader.integer();
		const auto maxId = reader.integer();
		const auto minId = reader.integer();
		return history(
			peer,
			offsetId,
			offsetDate,
			addOffset,
			limit,
			maxId,
			minId);
	}
	case mtpc_messages_getForumTopics: {
		const auto flags = reader.integer();
		Q_UNUSED(flags);
		return forumTopics(peerFromInput(reader.read<MTPInputPeer>()));
	}
	case mtpc_messages_getForumTopicsByID:
		return forumTopics(peerFromInput(reader.read<MTPInputPeer>()));
	case mtpc_messages_getDiscussionMessage: {
		const auto peer = peerFromInput(reader.read<MTPInputPeer>());
		return discussion(peer, reader.integer());
	}
	case mtpc_messages_getReplies: {
		const auto peer = peerFromInput(reader.read<MTPInputPeer>());
		delay = _scenario.loadDelay;
		const auto rootId = MsgId(reader.integer());
		const auto offsetId = reader.integer();
		const auto offsetDate = reader.integer();
		const auto addOffset = reader.integer();
		const auto limit = reader.integer();
		const auto maxId = reader.integer();
		const auto minId = reader.integer();
		return history(
			peer,
			offsetId,
			offsetDate,
			addOffset,
			limit,
			maxId,
			minId,
			rootId);
	}
	case mtpc_messages_getMessages: {
		const auto ids = reader.read<MTPVector<MTPInputMessage>>();
		return messagesById(PeerId(), ids.v);
	}
	case mtpc_channels_getMessages: {
		const auto channel = peerFromInput(reader.read<MTPInputChannel>());
		const auto ids = reader.read<MTPVector<MTPInputMessage>>();
		return messagesById(channel, ids.v);
	}
	case mtpc_messages_getCustomEmojiDocuments: {
		const auto ids = reader.read<MTPVector<MTPlong>>();
		auto result = QVector<MTPDocument>();
		for (const auto &id : ids.v) {
			const auto media = mediaMTP(id.v);
			if (media.type() == mtpc_messageMediaDocument) {
				result.push_back(
					*media.c_messageMediaDocument().vdocument());
			}
		}
		return Serialize(MTPVector<MTPDocument>(
			MTP_vector<MTPDocument>(std::move(result))));
	}
	case mtpc_users_getUsers: {
		const auto ids = reader.read<MTPVector<MTPInputUser>>();
		auto result = QVector<MTPUser>();
		for (const auto &id : ids.v) {
			if (const auto found = peer(peerFromInput(id))) {
				result.push_back(userMTP(*found));
			}
		}
		return Serialize(MTPVector<MTPUser>(
			MTP_vector<MTPUser>(std::move(result))));
	}
	case mtpc_users_getFullUser:
		return fullUser(peerFromInput(reader.read<MTPInputUser>()));
	case mtpc_messages_getFullChat:
		return fullChat(peerFromChat(ChatId(reader.read<MTPlong>().v)));
	case mtpc_channels_getFullChannel:
		return fullChat(peerFromInput(reader.read<MTPInputChannel>()));
	case mtpc_messages_getChats:
	case mtpc_channels_getChannels:
		return Serialize(MTPmessages_Chats(MTP_messages_chats(chatsMTP())));
	case mtpc_channels_getParticipant:
		return Serialize(MTPchannels_ChannelParticipant(
			MTP_channels_channelParticipant(
				MTP_channelParticipantSelf(
					MTP_flags(0),
					MTP_long(peerToUser(_peers.front()->id).bare),
					MTP_long(peerToUser(_peers.front()->id).bare),
					MTP_int(now - 60),
					MTPint(),
					MTPstring()),
				chatsMTP(),
				usersMTP())));
	case mtpc_channels_getChannelRecommendations: {
		auto channels = QVector<MTPChat>();
		for (const auto &entry : _peers) {
			if (entry->source.kind == PeerKind::Channel
				&& !chat(entry->id)) {
				channels.push_back(chatMTP(*entry));
			}
		}
		return Serialize(MTPmessages_Chats(MTP_messages_chats(
			MTP_vector<MTPChat>(std::move(channels)))));
	}
	case mtpc_messages_getPeerSettings:
		return Serialize(MTPmessages_PeerSettings(MTP_messages_peerSettings(
			MTP_peerSettings(
				MTP_flags(0),
				MTPint(),
				MTPstring(),
				MTPint(),
				MTPlong(),
				MTPstring(),
				MTPlong(),
				MTPstring(),
				MTPstring(),
				MTPint(),
				MTPint(),
				MTPlong(),
				MTPlong()),
			MTP_vector<MTPChat>(),
			MTP_vector<MTPUser>())));
	case mtpc_messages_requestWebView: {
		const auto flags = reader.integer();
		[[maybe_unused]] const auto peer = reader.read<MTPInputPeer>();
		const auto bot = peerFromInput(reader.read<MTPInputUser>());
		return webView(bot, (flags & (1 << 1))
			? qs(reader.read<MTPstring>())
			: QString());
	}
	case mtpc_messages_requestSimpleWebView: {
		const auto flags = reader.integer();
		const auto bot = peerFromInput(reader.read<MTPInputUser>());
		return webView(bot, (flags & (1 << 3))
			? qs(reader.read<MTPstring>())
			: QString());
	}
	case mtpc_messages_requestMainWebView: {
		[[maybe_unused]] const auto flags = reader.integer();
		[[maybe_unused]] const auto peer = reader.read<MTPInputPeer>();
		return webView(
			peerFromInput(reader.read<MTPInputUser>()),
			QString());
	}
	case mtpc_messages_prolongWebView: return boolTrue();
	case mtpc_bots_checkDownloadFileParams: return boolTrue();
	case mtpc_payments_getPaymentForm: {
		[[maybe_unused]] const auto flags = reader.integer();
		const auto invoice = reader.read<MTPInputInvoice>();
		if (invoice.type() != mtpc_inputInvoiceMessage) {
			return std::nullopt;
		}
		const auto &data = invoice.c_inputInvoiceMessage();
		const auto bot = peerFromInput(data.vpeer());
		const auto owner = chat(bot);
		if (!owner) {
			return std::nullopt;
		}
		const auto i = ranges::find(
			owner->messages,
			MsgId(data.vmsg_id().v),
			&Message::id);
		return (i == end(owner->messages) || i->invoice.isEmpty())
			? Error(u"MESSAGE_ID_INVALID"_q)
			: Serialize(PaymentFormMTP(bot, i->invoice, usersMTP()));
	}
	case mtpc_payments_sendPaymentForm: {
		[[maybe_unused]] const auto flags = reader.integer();
		[[maybe_unused]] const auto form = reader.read<MTPlong>();
		const auto invoice = reader.read<MTPInputInvoice>();
		if (invoice.type() != mtpc_inputInvoiceMessage) {
			return std::nullopt;
		}
		const auto &data = invoice.c_inputInvoiceMessage();
		const auto owner = chat(peerFromInput(data.vpeer()));
		if (!owner) {
			return std::nullopt;
		}
		const auto i = ranges::find(
			owner->messages,
			MsgId(data.vmsg_id().v),
			&Message::id);
		return (i == end(owner->messages))
			? Error(u"MESSAGE_ID_INVALID"_q)
			: Serialize(MTPpayments_PaymentResult(
				MTP_payments_paymentVerificationNeeded(
					MTP_string(i->invoice + u"?verify"_q))));
	}
	case mtpc_upload_getFile: {
		[[maybe_unused]] const auto flags = reader.integer();
		const auto location = reader.read<MTPInputFileLocation>();
		const auto offset = reader.read<MTPlong>().v;
		const auto limit = reader.integer();
		if (location.type() == mtpc_inputPhotoFileLocation) {
			const auto &data = location.c_inputPhotoFileLocation();
			return file(data.vid().v, true, offset, limit);
		} else if (location.type() == mtpc_inputDocumentFileLocation) {
			const auto &data = location.c_inputDocumentFileLocation();
			return file(data.vid().v, true, offset, limit);
		} else if (location.type() != mtpc_inputPeerPhotoFileLocation) {
			return Error(u"FILE_ID_INVALID"_q);
		}
		const auto &data = location.c_inputPeerPhotoFileLocation();
		return file(data.vphoto_id().v, data.is_big(), offset, limit);
	}
	case mtpc_messages_readHistory: {
		const auto peer = peerFromInput(reader.read<MTPInputPeer>());
		const auto maxId = reader.integer();
		if (const auto found = chat(peer)) {
			found->readInbox = std::max(found->readInbox, MsgId(maxId));
			found->unread = 0;
		}
		return Serialize(MTPmessages_AffectedMessages(
			MTP_messages_affectedMessages(
				MTP_int(nextPts(peer)),
				MTP_int(1))));
	}
	case mtpc_messages_deleteMessages:
	case mtpc_channels_deleteMessages: {
		auto channel = PeerId();
		if (type == mtpc_messages_deleteMessages) {
			[[maybe_unused]] const auto flags = reader.integer();
		} else {
			channel = peerFromInput(reader.read<MTPInputChannel>());
		}
		const auto ids = reader.read<MTPVector<MTPint>>();
		for (const auto &chat : _chats) {
			if (chat->peer.is<ChannelId>() != bool(channel)
				|| (channel && chat->peer != channel)) {
				continue;
			}
			for (const auto &id : ids.v) {
				chat->messages.erase(
					ranges::remove(chat->messages, MsgId(id.v), &Message::id),
					end(chat->messages));
			}
		}
		const auto count = int(ids.v.size());
		return Serialize(MTPmessages_AffectedMessages(
			MTP_messages_affectedMessages(
				MTP_int(nextPts(channel, count)),
				MTP_int(count))));
	}
	case mtpc_messages_sendMessage: {
		const auto flags = reader.integer();
		const auto peer = peerFromInput(reader.read<MTPInputPeer>());
		auto replyTo = MsgId();
		if (flags & (1 << 0)) {
			const auto reply = reader.read<MTPInputReplyTo>();
			if (reply.type() == mtpc_inputReplyToMessage) {
				replyTo = reply.c_inputReplyToMessage().vreply_to_msg_id().v;
			}
		}
		const auto text = qs(reader.read<MTPstring>());
		const auto randomId = reader.read<MTPlong>().v;
		if (text.startsWith(u"fail"_q)) {
			delay = std::max(_scenario.sendDelay, 0);
			return Error(u"CHAT_WRITE_FORBIDDEN"_q);
		}
		if (flags & (1 << 2)) {
			[[maybe_unused]] const auto markup = reader.read<MTPReplyMarkup>();
		}
		const auto entities = (flags & (1 << 3))
			? reader.read<MTPVector<MTPMessageEntity>>()
			: MTP_vector<MTPMessageEntity>();
		if (!reader.ok() || !this->peer(peer)) {
			return std::nullopt;
		}
		auto &chat = ensureChat(peer);
		auto message = Message{
			.id = nextId(peer),
			.from = _peers.front()->id,
			.text = text,
			.entities = entities,
			.date = now,
			.replyTo = replyTo,
			.out = true,
		};
		chat.messages.push_back(message);
		auto result = Serialize(newMessageUpdates(chat, message, randomId));
		delay = std::max(_scenario.sendDelay, 0);
		if (_scenario.readDelay >= 0) {
			base::call_delayed(delay + _scenario.readDelay, [=] {
				pushRead(peer);
			});
		}
		base::call_delayed(delay, [=] { noteSent(peer); });
		return result;
	}
	case mtpc_stories_getStoriesByID: {
		const auto found = peer(peerFromInput(reader.read<MTPInputPeer>()));
		if (!reader.ok() || !found || !found->storyMediaId) {
			return std::nullopt;
		}
		return Serialize(MTPstories_Stories(MTP_stories_stories(
			MTP_flags(0),
			MTP_int(1),
			MTP_vector<MTPStoryItem>(1, storyMTP(found->storyMediaId)),
			MTPVector<MTPint>(),
			MTP_vector<MTPChat>(),
			MTP_vector<MTPUser>())));
	} break;
	case mtpc_messages_getBotCallbackAnswer: {
		delay = 1500;
		return Serialize(MTPmessages_BotCallbackAnswer(
			MTP_messages_botCallbackAnswer(
				MTP_flags(0),
				MTPstring(),
				MTPstring(),
				MTP_int(0))));
	}
	case mtpc_messages_sendVote: {
		const auto id = peerFromInput(reader.read<MTPInputPeer>());
		const auto messageId = MsgId(reader.integer());
		const auto options = reader.read<MTPVector<MTPbytes>>();
		const auto found = chat(id);
		if (!reader.ok() || !found) {
			return std::nullopt;
		}
		const auto i = ranges::find(
			found->messages,
			messageId,
			&Message::id);
		if (i == end(found->messages)) {
			return Error(u"MESSAGE_ID_INVALID"_q);
		}
		i->chosen.clear();
		for (const auto &option : options.v) {
			i->chosen.push_back(QString::fromUtf8(option.v));
		}
		const auto media = PollMediaMTP(i->id, i->poll, i->chosen);
		const auto &data = media.c_messageMediaPoll();
		return Serialize(MTPUpdates(MTP_updates(
			MTP_vector<MTPUpdate>(1, MTP_updateMessagePoll(
				MTP_flags(MTPDupdateMessagePoll::Flag::f_poll),
				MTPPeer(),
				MTPint(),
				MTPint(),
				MTP_long(messageId.bare),
				data.vpoll(),
				data.vresults())),
			usersMTP(),
			chatsMTP(),
			MTP_int(now),
			MTP_int(0))));
	}
	case mtpc_messages_translateText: {
		const auto flags = reader.integer();
		auto result = QVector<MTPTextWithEntities>();
		const auto add = [&](const QString &text) {
			result.push_back(MTP_textWithEntities(
				MTP_string(text.toUpper()),
				MTP_vector<MTPMessageEntity>()));
		};
		if (flags & (1 << 0)) {
			const auto found = chat(
				peerFromInput(reader.read<MTPInputPeer>()));
			const auto ids = reader.read<MTPVector<MTPint>>();
			if (!reader.ok() || !found) {
				return std::nullopt;
			}
			for (const auto &id : ids.v) {
				const auto i = ranges::find(
					found->messages,
					MsgId(id.v),
					&Message::id);
				add((i != end(found->messages)) ? i->text : QString());
			}
		} else {
			const auto texts = reader.read<MTPVector<MTPTextWithEntities>>();
			for (const auto &text : texts.v) {
				add(qs(text.data().vtext()));
			}
		}
		delay = 500;
		return Serialize(MTPmessages_TranslatedText(
			MTP_messages_translateResult(
				MTP_vector<MTPTextWithEntities>(std::move(result)))));
	}
	case mtpc_messages_editMessage: {
		const auto flags = reader.integer();
		const auto peer = peerFromInput(reader.read<MTPInputPeer>());
		const auto id = reader.integer();
		const auto text = (flags & (1 << 11))
			? std::make_optional(qs(reader.read<MTPstring>()))
			: std::nullopt;
		if (flags & (1 << 14)) {
			return std::nullopt;
		}
		if (flags & (1 << 2)) {
			[[maybe_unused]] const auto markup = reader.read<MTPReplyMarkup>();
		}
		const auto entities = (flags & (1 << 3))
			? reader.read<MTPVector<MTPMessageEntity>>()
			: MTP_vector<MTPMessageEntity>();
		const auto found = chat(peer);
		if (!reader.ok() || !found) {
			return std::nullopt;
		}
		const auto i = ranges::find(found->messages, MsgId(id), &Message::id);
		if (i == end(found->messages)) {
			return Error(u"MESSAGE_ID_INVALID"_q);
		}
		if (text) {
			i->text = *text;
			i->entities = entities;
		}
		i->editDate = now;
		const auto pts = nextPts(peer);
		const auto message = messageMTP(*found, *i);
		const auto update = peer.is<ChannelId>()
			? MTP_updateEditChannelMessage(message, MTP_int(pts), MTP_int(1))
			: MTP_updateEditMessage(message, MTP_int(pts), MTP_int(1));
		delay = std::max(_scenario.sendDelay, 0);
		return Serialize(MTPUpdates(MTP_updates(
			MTP_vector<MTPUpdate>(1, update),
			usersMTP(),
			chatsMTP(),
			MTP_int(now),
			MTP_int(0))));
	}
	case mtpc_messages_sendReaction: {
		const auto flags = reader.integer();
		const auto peer = peerFromInput(reader.read<MTPInputPeer>());
		const auto id = MsgId(reader.integer());
		auto emoji = QString();
		if (flags & (1 << 0)) {
			const auto list = reader.read<MTPVector<MTPReaction>>();
			for (const auto &reaction : list.v) {
				if (reaction.type() == mtpc_reactionEmoji) {
					emoji = qs(reaction.c_reactionEmoji().vemoticon());
				}
			}
		}
		const auto found = chat(peer);
		if (!reader.ok() || !found) {
			return std::nullopt;
		}
		const auto i = ranges::find(found->messages, id, &Message::id);
		if (i == end(found->messages)) {
			return Error(u"MESSAGE_ID_INVALID"_q);
		}
		for (auto &reaction : i->reactions) {
			if (reaction.by.removeAll(u"me"_q)) {
				--reaction.count;
			}
		}
		i->reactions.erase(
			ranges::remove(i->reactions, 0, &ScenarioReaction::count),
			end(i->reactions));
		if (!emoji.isEmpty()) {
			const auto j = ranges::find(
				i->reactions,
				emoji,
				&ScenarioReaction::emoji);
			if (j != end(i->reactions)) {
				j->by.push_back(u"me"_q);
				++j->count;
			} else {
				i->reactions.push_back({
					.emoji = emoji,
					.by = { u"me"_q },
					.count = 1,
				});
			}
		}
		return Serialize(MTPUpdates(MTP_updates(
			MTP_vector<MTPUpdate>(1, MTP_updateMessageReactions(
				MTP_flags(0),
				peerToMTP(peer),
				MTP_int(int(id.bare)),
				MTPint(),
				MTPPeer(),
				reactionsMTP(*i))),
			usersMTP(),
			chatsMTP(),
			MTP_int(now),
			MTP_int(0))));
	}
	}
	if (_calls) {
		auto result = _calls->answer(type, reader.from(), reader.end(), delay);
		if (result) {
			return result;
		}
	}
	return _wallet
		? _wallet->answer(type, reader.from(), reader.end(), delay)
		: std::nullopt;
}

mtpBuffer Responder::config() const {
	const auto now = base::unixtime::now();
	auto options = QVector<MTPDcOption>();
	for (auto id = 1; id != 6; ++id) {
		options.push_back(MTP_dcOption(
			MTP_flags(0),
			MTP_int(id),
			MTP_string(u"127.0.0.1"_q),
			MTP_int(443),
			MTPbytes()));
	}
	using Flag = MTPDconfig::Flag;
	return Serialize(MTPConfig(MTP_config(
		MTP_flags(Flag::f_reactions_default),
		MTP_int(now),
		MTP_int(now + 86400),
		MTP_bool(false),
		MTP_int(_mainDc),
		MTP_vector<MTPDcOption>(std::move(options)),
		MTP_string(QString()),
		MTP_int(200),
		MTP_int(200000),
		MTP_int(100),
		MTP_int(210000),
		MTP_int(5000),
		MTP_int(30000),
		MTP_int(300000),
		MTP_int(30000),
		MTP_int(1500),
		MTP_int(60000),
		MTP_int(2),
		MTP_int(172800),
		MTP_int(kForever),
		MTP_int(kForever),
		MTP_int(2419200),
		MTP_int(200),
		MTP_int(604800),
		MTPint(),
		MTP_int(90000),
		MTP_int(90000),
		MTP_int(30000),
		MTP_int(10000),
		MTP_string(u"https://t.me/"_q),
		MTPstring(),
		MTPstring(),
		MTPstring(),
		MTPstring(),
		MTPstring(),
		MTP_int(1024),
		MTP_int(4096),
		MTP_int(4),
		MTPstring(),
		MTPint(),
		MTPint(),
		MTP_reactionEmoji(MTP_string(QString::fromUtf8("\xf0\x9f\x91\x8d"))),
		MTPstring())));
}

mtpBuffer Responder::forumTopics(PeerId peer) {
	const auto found = chat(peer);
	auto topics = QVector<MTPForumTopic>();
	auto messages = QVector<MTPMessage>();
	if (found) {
		for (const auto &root : found->messages) {
			if (root.topicId != root.id) {
				continue;
			}
			auto top = &root;
			for (const auto &message : found->messages) {
				if (message.topicId == root.id) {
					top = &message;
				}
			}
			topics.push_back(MTP_forumTopic(
				MTP_flags(0),
				MTP_int(int(root.id.bare)),
				MTP_int(root.date),
				peerToMTP(peer),
				MTP_string(root.topic),
				MTP_int(0x6FB9F0),
				MTPlong(),
				MTP_int(int(top->id.bare)),
				MTP_int(int(top->id.bare)),
				MTP_int(int(top->id.bare)),
				MTP_int(0),
				MTP_int(0),
				MTP_int(0),
				MTP_int(0),
				peerToMTP(root.from),
				notifyMTP(false),
				MTPDraftMessage()));
			messages.push_back(messageMTP(*found, *top));
		}
	}
	return Serialize(MTPmessages_ForumTopics(MTP_messages_forumTopics(
		MTP_flags(0),
		MTPVector<MTPlong>(),
		MTP_int(int(topics.size())),
		MTP_vector<MTPForumTopic>(std::move(topics)),
		MTP_vector<MTPMessage>(std::move(messages)),
		chatsMTP(),
		usersMTP(),
		MTP_int(found ? found->pts : 100))));
}

mtpBuffer Responder::discussion(PeerId peer, MsgId id) {
	const auto channel = chat(peer);
	const auto post = channel
		? ranges::find(channel->messages, id, &Message::id)
		: std::vector<Message>::iterator();
	const auto group = (channel && post != end(channel->messages))
		? chat(post->comments)
		: nullptr;
	if (!group || group->messages.empty()) {
		return Error(u"MSG_ID_INVALID"_q);
	}
	return Serialize(MTPmessages_DiscussionMessage(
		MTP_messages_discussionMessage(
			MTP_flags(MTPDmessages_discussionMessage::Flag::f_max_id),
			MTP_vector<MTPMessage>(
				1,
				messageMTP(*group, group->messages.front())),
			MTP_int(int(group->messages.back().id.bare)),
			MTPint(),
			MTPint(),
			MTP_int(0),
			chatsMTP(),
			usersMTP())));
}

mtpBuffer Responder::dialogs(bool all, bool excludePinned, bool archive) {
	auto list = std::vector<Chat*>();
	if (all) {
		for (const auto &chat : _chats) {
			if (!chat->messages.empty()
				&& (chat->archived == archive)
				&& !(excludePinned && chat->pinned)) {
				list.push_back(chat.get());
			}
		}
	}
	ranges::sort(list, std::greater<>(), [](Chat *chat) {
		return chat->messages.back().date;
	});
	auto dialogs = QVector<MTPDialog>();
	auto messages = QVector<MTPMessage>();
	for (const auto chat : list) {
		dialogs.push_back(dialogMTP(*chat));
		messages.push_back(messageMTP(*chat, chat->messages.back()));
	}
	const auto archived = ranges::find(
		_chats,
		true,
		[](const auto &chat) { return chat->archived; });
	if (all && !archive && archived != end(_chats)) {
		const auto &last = **archived;
		dialogs.push_back(MTP_dialogFolder(
			MTP_flags(0),
			MTP_folder(
				MTP_flags(0),
				MTP_int(1),
				MTP_string(u"Archived chats"_q),
				MTPChatPhoto()),
			peerToMTP(last.peer),
			MTP_int(int(last.messages.back().id.bare)),
			MTP_int(0),
			MTP_int(0),
			MTP_int(0),
			MTP_int(0)));
		messages.push_back(messageMTP(last, last.messages.back()));
	}
	return Serialize(MTPmessages_Dialogs(MTP_messages_dialogs(
		MTP_flags(0),
		MTPVector<MTPForumTopic>(),
		MTP_vector<MTPDialog>(std::move(dialogs)),
		MTP_vector<MTPMessage>(std::move(messages)),
		chatsMTP(),
		usersMTP())));
}

mtpBuffer Responder::peerDialogs(const std::vector<PeerId> &peers) {
	auto dialogs = QVector<MTPDialog>();
	auto messages = QVector<MTPMessage>();
	for (const auto id : peers) {
		const auto found = chat(id);
		if (!found || found->messages.empty()) {
			continue;
		}
		dialogs.push_back(dialogMTP(*found));
		messages.push_back(messageMTP(*found, found->messages.back()));
	}
	return Serialize(MTPmessages_PeerDialogs(MTP_messages_peerDialogs(
		MTP_flags(0),
		MTPVector<MTPForumTopic>(),
		MTP_vector<MTPDialog>(std::move(dialogs)),
		MTP_vector<MTPMessage>(std::move(messages)),
		chatsMTP(),
		usersMTP(),
		MTP_updates_state(
			MTP_int(_pts),
			MTP_int(0),
			MTP_int(base::unixtime::now()),
			MTP_int(0),
			MTP_int(0)))));
}

mtpBuffer Responder::history(
		PeerId peer,
		MsgId offsetId,
		TimeId offsetDate,
		int addOffset,
		int limit,
		MsgId maxId,
		MsgId minId,
		MsgId rootId) {
	auto list = std::vector<const Message*>();
	const auto found = chat(peer);
	if (found) {
		for (const auto &message : ranges::views::reverse(found->messages)) {
			if (rootId
				&& (message.id == rootId
					|| (message.topicId && message.topicId != rootId))) {
				continue;
			}
			list.push_back(&message);
		}
	}
	auto from = 0;
	if (offsetId) {
		while (from < int(list.size()) && list[from]->id >= offsetId) {
			++from;
		}
	} else if (offsetDate) {
		while (from < int(list.size()) && list[from]->date >= offsetDate) {
			++from;
		}
	}
	from = std::clamp(from + addOffset, 0, int(list.size()));
	const auto till = std::clamp(from + limit, from, int(list.size()));
	auto messages = QVector<MTPMessage>();
	for (auto i = from; i != till; ++i) {
		const auto message = list[i];
		if ((maxId && message->id >= maxId)
			|| (minId && message->id <= minId)) {
			continue;
		}
		messages.push_back(messageMTP(*found, *message));
	}
	if (peer.is<ChannelId>()) {
		return Serialize(MTPmessages_Messages(MTP_messages_channelMessages(
			MTP_flags(0),
			MTP_int(found ? found->pts : 100),
			MTP_int(int(list.size())),
			MTP_int(from),
			MTP_vector<MTPMessage>(std::move(messages)),
			MTPVector<MTPForumTopic>(),
			chatsMTP(),
			usersMTP())));
	}
	return Serialize(MTPmessages_Messages(MTP_messages_messages(
		MTP_vector<MTPMessage>(std::move(messages)),
		MTPVector<MTPForumTopic>(),
		chatsMTP(),
		usersMTP())));
}

mtpBuffer Responder::mediaSearch(PeerId peer, mtpTypeId filter) {
	auto messages = QVector<MTPMessage>();
	const auto found = chat(peer);
	if (found && filter == mtpc_inputMessagesFilterPhotoVideo) {
		for (const auto &message : ranges::views::reverse(found->messages)) {
			const auto i = ranges::find(_media, message.mediaId, &Media::id);
			if (message.mediaId
				&& i != end(_media)
				&& ((*i)->type == Media::Type::Photo
					|| (*i)->type == Media::Type::Video)) {
				messages.push_back(messageMTP(*found, message));
			}
		}
	}
	return Serialize(MTPmessages_Messages(MTP_messages_messages(
		MTP_vector<MTPMessage>(std::move(messages)),
		MTPVector<MTPForumTopic>(),
		chatsMTP(),
		usersMTP())));
}

mtpBuffer Responder::globalSearch(const QString &query) {
	constexpr auto kLimit = 30;
	auto messages = QVector<MTPMessage>();
	for (const auto &chat : _chats) {
		for (const auto &message : ranges::views::reverse(chat->messages)) {
			if (messages.size() < kLimit
				&& !query.isEmpty()
				&& message.text.contains(query, Qt::CaseInsensitive)) {
				messages.push_back(messageMTP(*chat, message));
			}
		}
	}
	return Serialize(MTPmessages_Messages(MTP_messages_messages(
		MTP_vector<MTPMessage>(std::move(messages)),
		MTPVector<MTPForumTopic>(),
		chatsMTP(),
		usersMTP())));
}

mtpBuffer Responder::messagesById(
		PeerId channel,
		const QVector<MTPInputMessage> &ids) {
	auto messages = QVector<MTPMessage>();
	for (const auto &input : ids) {
		if (input.type() != mtpc_inputMessageID) {
			continue;
		}
		const auto id = MsgId(input.c_inputMessageID().vid().v);
		for (const auto &chat : _chats) {
			if (chat->peer.is<ChannelId>() != bool(channel)
				|| (channel && chat->peer != channel)) {
				continue;
			}
			const auto i = ranges::find(chat->messages, id, &Message::id);
			if (i != end(chat->messages)) {
				messages.push_back(messageMTP(*chat, *i));
				break;
			}
		}
	}
	return Serialize(MTPmessages_Messages(MTP_messages_messages(
		MTP_vector<MTPMessage>(std::move(messages)),
		MTPVector<MTPForumTopic>(),
		chatsMTP(),
		usersMTP())));
}

mtpBuffer Responder::webView(PeerId bot, const QString &url) {
	const auto found = peer(bot);
	const auto &result = (url.isEmpty() && found)
		? found->source.webApp
		: url;
	return result.isEmpty()
		? Error(u"BOT_INVALID"_q)
		: Serialize(MTPWebViewResult(MTP_webViewResultUrl(
			MTP_flags(0),
			MTPlong(),
			MTP_string(result))));
}

mtpBuffer Responder::fullUser(PeerId id) {
	const auto found = peer(id);
	if (!found) {
		return Error(u"USER_ID_INVALID"_q);
	}
	using Flag = MTPDuserFull::Flag;
	const auto &about = found->source.about;
	const auto owner = chat(id);
	auto flags = about.isEmpty() ? MTPDuserFull::Flags() : Flag::f_about;
	const auto &webApp = found->source.webApp;
	if (!webApp.isEmpty() || found->botPhotoId) {
		flags |= Flag::f_bot_info;
	}
	auto stories = MTPPeerStories();
	if (found->storyMediaId) {
		flags |= Flag::f_stories;
		stories = MTP_peerStories(
			MTP_flags(0),
			peerToMTP(id),
			MTPint(),
			MTP_vector<MTPStoryItem>(1, storyMTP(found->storyMediaId)));
	}
	auto widget = MTPBotProfileWidget();
	if (found->widgetMediaId) {
		flags |= Flag::f_bot_profile_widget;
		const auto i = ranges::find(
			_media,
			found->widgetMediaId,
			[](const auto &media) { return media->id; });
		widget = MTP_botProfileWidget(
			MTP_flags(0),
			MTP_bytes((*i)->bytes),
			MTPstring(),
			MTPlong(),
			MTPstring());
	}
	auto botPhoto = MTPPhoto();
	if (found->botPhotoId) {
		mediaMTP(found->botPhotoId).match([&](
				const MTPDmessageMediaPhoto &data) {
			botPhoto = *data.vphoto();
		}, [](const auto &) {
		});
	}
	return Serialize(MTPusers_UserFull(MTP_users_userFull(
		MTP_userFull(
			MTP_flags(flags),
			MTP_long(peerToUser(id).bare),
			MTP_string(about),
			MTP_peerSettings(
				MTP_flags(0),
				MTPint(),
				MTPstring(),
				MTPint(),
				MTPlong(),
				MTPstring(),
				MTPlong(),
				MTPstring(),
				MTPstring(),
				MTPint(),
				MTPint(),
				MTPlong(),
				MTPlong()),
			MTPPhoto(),
			MTPPhoto(),
			MTPPhoto(),
			notifyMTP(owner && owner->muted),
			(found->botPhotoId
				? DescriptionInfoMTP(id, about, botPhoto)
				: webApp.isEmpty()
				? MTPBotInfo()
				: WebAppInfoMTP(id, webApp)),
			MTPint(),
			MTP_int(0),
			MTPint(),
			MTPint(),
			MTPChatTheme(),
			MTPstring(),
			MTPChatAdminRights(),
			MTPChatAdminRights(),
			MTPWallPaper(),
			stories,
			MTPBusinessWorkHours(),
			MTPBusinessLocation(),
			MTPBusinessGreetingMessage(),
			MTPBusinessAwayMessage(),
			MTPBusinessIntro(),
			MTPBirthday(),
			MTPlong(),
			MTPint(),
			MTPint(),
			MTPStarRefProgram(),
			MTPBotVerification(),
			MTPlong(),
			MTPDisallowedGiftsSettings(),
			MTPStarsRating(),
			MTPStarsRating(),
			MTPint(),
			MTPProfileTab(),
			MTPDocument(),
			MTPTextWithEntities(),
			MTPlong(),
			MTPwallet_Card(),
			MTPShareTheme(),
			widget),
		MTP_vector<MTPChat>(),
		MTP_vector<MTPUser>(1, userMTP(*found)))));
}

mtpBuffer Responder::fullChat(PeerId id) {
	const auto found = peer(id);
	if (!found) {
		return Error(u"CHAT_ID_INVALID"_q);
	}
	const auto owner = chat(id);
	const auto muted = owner && owner->muted;
	const auto &source = found->source;
	if (id.is<ChatId>()) {
		const auto self = _peers.front()->id;
		auto participants = QVector<MTPChatParticipant>();
		participants.push_back(source.admin
			? MTP_chatParticipantCreator(
				MTP_flags(0),
				MTP_long(peerToUser(self).bare),
				MTPstring())
			: MTP_chatParticipant(
				MTP_flags(0),
				MTP_long(peerToUser(self).bare),
				MTP_long(peerToUser(self).bare),
				MTP_int(_started - 86400),
				MTPstring()));
		for (const auto &key : source.members) {
			if (const auto member = peer(key); member
				&& member->id.is<UserId>()) {
				participants.push_back(MTP_chatParticipant(
					MTP_flags(0),
					MTP_long(peerToUser(member->id).bare),
					MTP_long(peerToUser(self).bare),
					MTP_int(_started - 86400),
					MTPstring()));
			}
		}
		return Serialize(MTPmessages_ChatFull(MTP_messages_chatFull(
			MTP_chatFull(
				MTP_flags(0),
				MTP_long(peerToChat(id).bare),
				MTP_string(source.about),
				MTP_chatParticipants(
					MTP_long(peerToChat(id).bare),
					MTP_vector<MTPChatParticipant>(std::move(participants)),
					MTP_int(1)),
				MTPPhoto(),
				notifyMTP(muted),
				MTPExportedChatInvite(),
				MTPVector<MTPBotInfo>(),
				MTPint(),
				MTPint(),
				MTPInputGroupCall(),
				MTPint(),
				MTPPeer(),
				MTPstring(),
				MTPint(),
				MTPVector<MTPlong>(),
				MTPChatReactions(),
				MTPint()),
			chatsMTP(),
			usersMTP())));
	}
	using Flag = MTPDchannelFull::Flag;
	auto linked = PeerId();
	if (owner) {
		for (const auto &message : owner->messages) {
			if (message.comments) {
				linked = message.comments;
			}
		}
	}
	const auto count = source.subscribers
		? source.subscribers
		: int(source.members.size()) + 1;
	return Serialize(MTPmessages_ChatFull(MTP_messages_chatFull(
		MTP_channelFull(
			MTP_flags(Flag::f_participants_count
				| (linked ? Flag::f_linked_chat_id : Flag())),
			MTP_long(peerToChannel(id).bare),
			MTP_string(source.about),
			MTP_int(count),
			MTPint(),
			MTPint(),
			MTPint(),
			MTPint(),
			MTP_int(owner ? int(owner->readInbox.bare) : 0),
			MTP_int(owner ? int(owner->readOutbox.bare) : 0),
			MTP_int(owner ? owner->unread : 0),
			MTP_photoEmpty(MTP_long(0)),
			notifyMTP(muted),
			MTPExportedChatInvite(),
			MTP_vector<MTPBotInfo>(),
			MTPlong(),
			MTPint(),
			MTPint(),
			MTPStickerSet(),
			MTPint(),
			MTPint(),
			MTP_long(linked ? peerToChannel(linked).bare : 0),
			MTPChannelLocation(),
			MTPint(),
			MTPint(),
			MTPint(),
			MTP_int(owner ? owner->pts : 100),
			MTPInputGroupCall(),
			MTPint(),
			MTPVector<MTPstring>(),
			MTPPeer(),
			MTPstring(),
			MTPint(),
			MTPVector<MTPlong>(),
			MTPPeer(),
			MTPChatReactions(),
			MTPint(),
			MTPPeerStories(),
			MTPWallPaper(),
			MTPint(),
			MTPint(),
			MTPStickerSet(),
			MTPBotVerification(),
			MTPint(),
			MTPlong(),
			MTPProfileTab(),
			MTPlong(),
			MTPShareTheme()),
		chatsMTP(),
		usersMTP())));
}

mtpBuffer Responder::file(
		uint64 photoId,
		bool big,
		int64 offset,
		int limit) {
	const auto part = [&](const QByteArray &bytes) {
		const auto from = std::clamp(offset, int64(0), int64(bytes.size()));
		const auto size = std::clamp(
			int64(limit),
			int64(0),
			int64(bytes.size()) - from);
		return Serialize(MTPupload_File(MTP_upload_file(
			MTP_storage_fileJpeg(),
			MTP_int(_started),
			MTP_bytes(bytes.mid(from, size)))));
	};
	for (const auto &peer : _peers) {
		if (peer->photoId == photoId) {
			return part(big ? peer->big : peer->small);
		}
	}
	for (const auto &media : _media) {
		if (media->id == photoId) {
			return part(media->bytes);
		}
	}
	return Error(u"FILE_ID_INVALID"_q);
}

MTPUpdates Responder::newMessageUpdates(
		const Chat &chat,
		const Message &message,
		std::optional<uint64> randomId) {
	auto updates = QVector<MTPUpdate>();
	if (randomId) {
		updates.push_back(MTP_updateMessageID(
			MTP_int(int(message.id.bare)),
			MTP_long(*randomId)));
	}
	const auto pts = nextPts(chat.peer);
	const auto data = messageMTP(chat, message);
	updates.push_back(chat.peer.is<ChannelId>()
		? MTP_updateNewChannelMessage(data, MTP_int(pts), MTP_int(1))
		: MTP_updateNewMessage(data, MTP_int(pts), MTP_int(1)));
	return MTP_updates(
		MTP_vector<MTPUpdate>(std::move(updates)),
		usersMTP(),
		chatsMTP(),
		MTP_int(base::unixtime::now()),
		MTP_int(0));
}

void Responder::push(const MTPUpdates &updates) {
	if (_session) {
		_session->updates().applyUpdates(updates);
	}
}

void Responder::pushShort(const MTPUpdate &update) {
	push(MTP_updateShort(update, MTP_int(base::unixtime::now())));
}

void Responder::pushRead(PeerId peer) {
	const auto found = chat(peer);
	if (!found || !_session) {
		return;
	}
	const auto top = lastOutgoing(peer);
	if (!top || found->readOutbox >= top) {
		return;
	}
	found->readOutbox = top;
	if (peer.is<ChannelId>()) {
		pushShort(MTP_updateReadChannelOutbox(
			MTP_long(peerToChannel(peer).bare),
			MTP_int(int(top.bare))));
	} else {
		pushShort(MTP_updateReadHistoryOutbox(
			peerToMTP(peer),
			MTP_int(int(top.bare)),
			MTP_int(nextPts(peer)),
			MTP_int(1)));
	}
}

void Responder::pushTyping(PeerId chat, PeerId from, bool typing) {
	const auto action = typing
		? MTP_sendMessageTypingAction()
		: MTP_sendMessageCancelAction();
	if (chat.is<UserId>()) {
		pushShort(MTP_updateUserTyping(
			MTP_flags(0),
			MTP_long(peerToUser(from).bare),
			MTPint(),
			action));
	} else if (chat.is<ChatId>()) {
		pushShort(MTP_updateChatUserTyping(
			MTP_long(peerToChat(chat).bare),
			peerToMTP(from),
			action));
	} else {
		pushShort(MTP_updateChannelUserTyping(
			MTP_flags(0),
			MTP_long(peerToChannel(chat).bare),
			MTPint(),
			peerToMTP(from),
			action));
	}
}

void Responder::pushReaction(
		PeerId peer,
		MsgId id,
		PeerId from,
		const QString &emoji,
		bool unread) {
	const auto found = chat(peer);
	const auto author = this->peer(from);
	if (!found || !author || emoji.isEmpty()) {
		return;
	}
	const auto i = ranges::find(found->messages, id, &Message::id);
	if (i == end(found->messages)) {
		return;
	}
	const auto key = (from == _peers.front()->id)
		? u"me"_q
		: author->source.key;
	const auto j = ranges::find(i->reactions, emoji, &ScenarioReaction::emoji);
	if (j != end(i->reactions)) {
		if (!j->by.contains(key)) {
			j->by.push_back(key);
			++j->count;
		}
		j->unread = unread;
	} else {
		i->reactions.push_back({
			.emoji = emoji,
			.by = { key },
			.count = 1,
			.unread = unread,
		});
	}
	pushShort(MTP_updateMessageReactions(
		MTP_flags(0),
		peerToMTP(peer),
		MTP_int(int(id.bare)),
		MTPint(),
		MTPPeer(),
		reactionsMTP(*i)));
}

void Responder::pushPeer(PeerId id, const ScenarioPeer &changed) {
	const auto found = peer(id);
	if (!found) {
		return;
	}
	auto &source = found->source;
	if (!changed.firstName.isEmpty()) {
		source.firstName = changed.firstName;
		source.lastName = changed.lastName;
	}
	if (!changed.status.isEmpty()) {
		source.status = changed.status;
	}
	if (!changed.avatar.isEmpty()) {
		const auto image = QImage(changed.avatar);
		if (!image.isNull()) {
			found->photoId = kPhotoIdBase + 1000000 + (_changedPhotos++);
			found->small = Jpeg(image, 160);
			found->big = Jpeg(image, 640);
		}
	}
	source.color = changed.color;
	source.emojiStatus = changed.emojiStatus;
	source.verified = changed.verified;
	source.premium = changed.premium;
	source.left = changed.left;
	push(MTP_updates(
		MTP_vector<MTPUpdate>(1, id.is<UserId>()
			? MTP_updateUser(MTP_long(peerToUser(id).bare))
			: MTP_updateChannel(MTP_long(peerToChannel(id).bare))),
		usersMTP(),
		chatsMTP(),
		MTP_int(base::unixtime::now()),
		MTP_int(0)));
}

void Responder::pushAction(int index) {
	const auto &event = _scenario.events[index];
	const auto &action = event.action;
	const auto owner = peer(event.chat);
	if (!owner) {
		return;
	}
	const auto id = owner->id;
	const auto channel = id.is<ChannelId>();
	auto &chat = ensureChat(id);
	const auto message = [&] {
		const auto wanted = event.to.isEmpty()
			? (chat.messages.empty() ? MsgId() : chat.messages.back().id)
			: findLabel(id, event.to);
		return ranges::find(chat.messages, wanted, &Message::id);
	};
	const auto dialog = MTP_dialogPeer(peerToMTP(id));
	if (action == u"edit"_q) {
		const auto i = message();
		if (i == end(chat.messages)) {
			return;
		}
		if (!event.text.isEmpty()) {
			const auto text = ParseText(event.text);
			i->text = text.text;
			i->entities = Api::EntitiesToMTP(_session, text.entities);
			i->editDate = base::unixtime::now();
		}
		if (!event.embed.isEmpty()) {
			i->embed = event.embed;
		}
		if (!event.content.media.isEmpty()) {
			i->mediaId = addMedia(event.content);
		}
		const auto pts = nextPts(id);
		const auto data = messageMTP(chat, *i);
		push(MTP_updates(
			MTP_vector<MTPUpdate>(1, channel
				? MTP_updateEditChannelMessage(data, MTP_int(pts), MTP_int(1))
				: MTP_updateEditMessage(data, MTP_int(pts), MTP_int(1))),
			usersMTP(),
			chatsMTP(),
			MTP_int(base::unixtime::now()),
			MTP_int(0)));
	} else if (action == u"views"_q && channel) {
		if (const auto i = message(); i != end(chat.messages)) {
			i->views = event.count;
			pushShort(MTP_updateChannelMessageViews(
				MTP_long(peerToChannel(id).bare),
				MTP_int(int(i->id.bare)),
				MTP_int(event.count)));
		}
	} else if (action == u"delete"_q || action == u"delete-all"_q) {
		auto ids = QVector<MTPint>();
		if (action == u"delete-all"_q) {
			for (const auto &message : base::take(chat.messages)) {
				ids.push_back(MTP_int(int(message.id.bare)));
			}
		} else if (const auto i = message(); i != end(chat.messages)) {
			ids.push_back(MTP_int(int(i->id.bare)));
			chat.messages.erase(i);
		}
		const auto count = int(ids.size());
		const auto pts = nextPts(id, count);
		pushShort(channel
			? MTP_updateDeleteChannelMessages(
				MTP_long(peerToChannel(id).bare),
				MTP_vector<MTPint>(std::move(ids)),
				MTP_int(pts),
				MTP_int(count))
			: MTP_updateDeleteMessages(
				MTP_vector<MTPint>(std::move(ids)),
				MTP_int(pts),
				MTP_int(count)));
	} else if (action == u"pin"_q || action == u"unpin"_q) {
		using Flag = MTPDupdateDialogPinned::Flag;
		chat.pinned = (action == u"pin"_q);
		pushShort(MTP_updateDialogPinned(
			MTP_flags(chat.pinned ? Flag::f_pinned : Flag()),
			MTPint(),
			dialog));
	} else if (action == u"mute"_q || action == u"unmute"_q) {
		chat.muted = (action == u"mute"_q);
		pushShort(MTP_updateNotifySettings(
			MTP_notifyPeer(peerToMTP(id)),
			notifyMTP(chat.muted)));
	} else if (action == u"unread"_q || action == u"unmark"_q) {
		using Flag = MTPDupdateDialogUnreadMark::Flag;
		pushShort(MTP_updateDialogUnreadMark(
			MTP_flags((action == u"unread"_q) ? Flag::f_unread : Flag()),
			dialog,
			MTPPeer()));
	} else if (action == u"archive"_q || action == u"unarchive"_q) {
		chat.archived = (action == u"archive"_q);
		pushShort(MTP_updateFolderPeers(
			MTP_vector<MTPFolderPeer>(1, MTP_folderPeer(
				peerToMTP(id),
				MTP_int(chat.archived ? 1 : 0))),
			MTP_int(nextPts(PeerId())),
			MTP_int(1)));
	} else if (action == u"read-inbox"_q) {
		if (chat.messages.empty()) {
			return;
		}
		chat.unread = 0;
		chat.readInbox = chat.messages.back().id;
		const auto till = MTP_int(int(chat.readInbox.bare));
		if (channel) {
			pushShort(MTP_updateReadChannelInbox(
				MTP_flags(0),
				MTPint(),
				MTP_long(peerToChannel(id).bare),
				till,
				MTP_int(0),
				MTP_int(chat.pts)));
		} else {
			pushShort(MTP_updateReadHistoryInbox(
				MTP_flags(0),
				MTPint(),
				peerToMTP(id),
				MTPint(),
				till,
				MTP_int(0),
				MTP_int(nextPts(id)),
				MTP_int(1)));
		}
	} else if (action == u"draft"_q) {
		using Flag = MTPDdraftMessage::Flag;
		chat.draft = ParseText(event.text);
		pushShort(MTP_updateDraftMessage(
			MTP_flags(0),
			peerToMTP(id),
			MTPint(),
			MTPPeer(),
			(chat.draft.empty()
				? MTP_draftMessageEmpty(
					MTP_flags(0),
					MTPint(),
					MTPInputAiComposeStyle())
				: MTP_draftMessage(
					MTP_flags(Flag::f_entities),
					MTPInputReplyTo(),
					MTP_string(chat.draft.text),
					Api::EntitiesToMTP(_session, chat.draft.entities),
					MTPInputMedia(),
					MTP_int(base::unixtime::now()),
					MTPlong(),
					MTPSuggestedPost(),
					MTPRichMessage(),
					MTPInputAiComposeStyle()))));
	} else if (action == u"story"_q && owner->storyMediaId) {
		pushShort(MTP_updateStory(
			peerToMTP(id),
			storyMTP(owner->storyMediaId)));
	} else if (action == u"story-read"_q) {
		pushShort(MTP_updateReadStories(peerToMTP(id), MTP_int(1)));
	} else {
		LOG(("Tele Demo: unknown event action %1").arg(action));
	}
}

void Responder::noteSent(PeerId peer) {
	_unconsumedSends.emplace_back(peer, crl::now());
	runEvents();
}

void Responder::runEvents() {
	using Timing = ScenarioEvent::Timing;
	if (_eventRunning || !_session) {
		return;
	}
	const auto &events = _scenario.events;
	if (_eventCursor >= int(events.size())) {
		return;
	}
	const auto index = _eventCursor;
	const auto &event = events[index];
	const auto target = peer(event.chat);
	if (!target) {
		++_eventCursor;
		runEvents();
		return;
	}
	auto wait = crl::time(event.delay);
	if (event.timing == Timing::Start) {
		wait = std::max(_startedAt + event.delay - crl::now(), crl::time(0));
	} else if (event.timing == Timing::Send) {
		const auto i = ranges::find(
			_unconsumedSends,
			target->id,
			&std::pair<PeerId, crl::time>::first);
		if (i == end(_unconsumedSends)) {
			return;
		}
		wait = std::max(i->second + event.delay - crl::now(), crl::time(0));
		_unconsumedSends.erase(_unconsumedSends.begin(), i + 1);
	}
	_eventRunning = true;
	base::call_delayed(wait, [=] { fireEvent(index); });
}

void Responder::fireCall(PeerId peer, const QString &kind) {
	if (kind.startsWith(u"ring"_q)) {
		_calls->ring(
			peerToUser(peer).bare,
			(kind == u"ring-video"_q),
			(kind == u"ring-pushed"_q));
	} else if (kind == u"end"_q || kind == u"end-rate"_q) {
		_calls->endCurrent(kind == u"end-rate"_q);
	} else if (kind == u"answer"_q || kind == u"system-answer"_q) {
		_calls->answer(kind == u"system-answer"_q);
	} else if (kind == u"stream"_q) {
		_calls->playStream();
#ifdef DESKTOP_APP_MOBILE
	} else if (kind == u"system-off"_q) {
		::Platform::CallAudio::CallActivatedExternally(true);
		::Platform::CallAudio::CallActivatedExternally(false);
#endif // DESKTOP_APP_MOBILE
	} else if (kind == u"room"_q) {
		auto room = CallResponder::Room{
			.peer = peer,
			.title = u"Demo room"_q,
		};
		for (const auto &info : peers()) {
			if (info.id.is<UserId>() && info.id != _peers.front()->id) {
				room.people.push_back({
					.id = peerToUser(info.id).bare,
					.name = info.name,
				});
			}
		}
		const auto call = _calls->openRoom(std::move(room));
		const auto data = _session->data().peer(peer);
		if (const auto channel = data->asChannel()) {
			channel->setGroupCall(call);
		} else if (const auto group = data->asChat()) {
			group->setGroupCall(call);
		}
	} else if (kind == u"join"_q) {
		const auto window = Core::App().activePrimaryWindow();
		if (window) {
			Core::App().calls().startOrJoinGroupCall(
				window->uiShow(),
				_session->data().peer(peer),
				{});
		}
	} else {
		if (kind == u"busy-video"_q) {
			_calls->playBusy();
		}
		Core::App().calls().startOutgoingCall(
			_session->data().user(peerToUser(peer)),
			{ .video = kind.endsWith(u"video"_q), .isConfirmed = true });
	}
}

void Responder::fireEvent(int index) {
	const auto &event = _scenario.events[index];
	const auto target = peer(event.chat);
	const auto from = !event.from.isEmpty()
		? peer(event.from)
		: target;
	if (!_session || !target || !from) {
		_eventRunning = false;
		++_eventCursor;
		runEvents();
		return;
	}

	if (event.read) {
		pushRead(target->id);
	}
	if (!event.call.isEmpty()) {
		fireCall(target->id, event.call);
	}
	if (!event.status.isEmpty()) {
		target->source.status = event.status;
		const auto user = userMTP(*target);
		if (const auto status = user.c_user().vstatus()) {
			pushShort(MTP_updateUserStatus(
				MTP_long(peerToUser(target->id).bare),
				*status));
		}
	}
	if (!event.react.emoji.isEmpty()) {
		const auto to = event.reactTo.isEmpty()
			? lastOutgoing(target->id)
			: findLabel(target->id, event.reactTo);
		pushReaction(
			target->id,
			to,
			from->id,
			event.react.emoji,
			event.react.unread);
	}
	if (event.set) {
		pushPeer(target->id, *event.set);
	}
	if (!event.action.isEmpty()) {
		pushAction(index);
	}
	if (!event.action.isEmpty()
		|| (event.text.isEmpty() && event.content.media.isEmpty())) {
		_eventRunning = false;
		++_eventCursor;
		runEvents();
		return;
	}
	if (event.typing > 0) {
		const auto chatId = target->id;
		const auto fromId = from->id;
		for (auto at = crl::time(0); at < event.typing; at += kTypingRepeat) {
			base::call_delayed(at, [=] {
				if (_session) {
					pushTyping(chatId, fromId, true);
				}
			});
		}
		base::call_delayed(event.typing, [=] { postEventMessage(index); });
	} else {
		postEventMessage(index);
	}
}

void Responder::postEventMessage(int index) {
	const auto &event = _scenario.events[index];
	const auto target = peer(event.chat);
	const auto from = !event.from.isEmpty() ? peer(event.from) : target;
	if (_session && target && from) {
		auto &chat = ensureChat(target->id);
		const auto text = ParseText(event.text);
		auto message = Message{
			.id = nextId(target->id),
			.from = from->id,
			.text = text.text,
			.entities = Api::EntitiesToMTP(_session, text.entities),
			.date = base::unixtime::now(),
			.replyTo = event.reply.isEmpty()
				? MsgId()
				: findLabel(target->id, event.reply),
			.label = event.label,
			.topicId = findLabel(target->id, event.topic),
			.mediaId = addMedia(event.content),
			.views = std::max(target->source.subscribers / 3, 1),
			.mention = event.mention,
		};
		if (!message.label.isEmpty()) {
			_labels[message.label] = { target->id, message.id };
		}
		chat.messages.push_back(message);
		if (chat.unread >= 0) {
			++chat.unread;
		}
		push(newMessageUpdates(chat, message, std::nullopt));
	}
	_eventRunning = false;
	++_eventCursor;
	runEvents();
}

} // namespace Tele::Demo
