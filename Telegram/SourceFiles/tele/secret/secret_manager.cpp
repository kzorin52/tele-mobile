#include "tele/secret/secret_manager.h"

#include "apiwrap.h"
#include "base/random.h"
#include "base/unixtime.h"
#include "core/application.h"
#include "data/data_changes.h"
#include "data/data_document.h"
#include "data/data_document_media.h"
#include "data/data_file_origin.h"
#include "data/data_histories.h"
#include "data/data_photo.h"
#include "data/data_photo_media.h"
#include "data/data_send_action.h"
#include "data/data_session.h"
#include "data/data_user.h"
#include "data/notify/data_peer_notify_settings.h"
#include "data/stickers/data_stickers.h"
#include "history/history.h"
#include "history/history_item.h"
#include "history/history_item_helpers.h"
#include "main/main_session.h"
#include "media/audio/media_audio.h"
#include "media/clip/media_clip_reader.h"
#include "media/player/media_player_instance.h"
#include "mtproto/facade.h"
#include "mtproto/mtproto_dh_utils.h"
#include "tele/secret/secret_chats.h"
#include "tele/secret/secret_crypto.h"
#include "tele/secret/secret_tl.h"
#include "tele/tele_ghost.h"
#include "tele/tele_lowercase.h"
#include "tele/tele_translations.h"
#include "tele/tele_options.h"
#include "ui/chat/attach/attach_prepare.h"
#include "ui/image/image_prepare.h"
#include "ui/toast/toast.h"
#include "window/notifications_manager.h"

#include <QtCore/QBuffer>
#include <QtCore/QDataStream>
#include <QtCore/QFile>
#include <QtGui/QPainter>

namespace Tele::Secret {
namespace {

constexpr auto kSerializeMagic = quint32(0x54534331);
constexpr auto kSerializeVersion = qint32(5);
constexpr auto kMaxMessages = 1000;
constexpr auto kShownMessages = 300;
constexpr auto kMaxOutbox = 300;
constexpr auto kMaxWaiting = 500;
constexpr auto kMaxEarly = 100;
constexpr auto kMaxResend = 300;
constexpr auto kTypingSendEvery = crl::time(5000);
constexpr auto kMessagePart = 4096;
constexpr auto kMediaLayer = 101;
constexpr auto kGapTimeout = crl::time(30000);
constexpr auto kRekeyUses = 100;
constexpr auto kRekeyPeriod = TimeId(7 * 86400);
constexpr auto kRekeyMinLayer = 20;
constexpr auto kMaxFileSize = int64(100 * 1024 * 1024);
constexpr auto kPartSize = 512 * 1024;
constexpr auto kBigFileSize = int64(10 * 1024 * 1024);
constexpr auto kTransferInFlight = 4;
constexpr auto kTransferSessions = 2;
constexpr auto kHeldLimit = int64(256 * 1024 * 1024);
constexpr auto kThumbSide = 90;
constexpr auto kPhotoSide = 2560;
constexpr auto kPhotoQuality = 87;
constexpr auto kThumbQuality = 80;
constexpr auto kHoldMediaTtl = 60;
constexpr auto kTtlCheckEvery = crl::time(1000);

[[nodiscard]] QByteArray ToArray(const bytes::vector &data) {
	return QByteArray(
		reinterpret_cast<const char*>(data.data()),
		int(data.size()));
}

[[nodiscard]] uint64 FakeBare(int chatId) {
	return kPeerBase + uint64(uint32(chatId)) * 2 + 1;
}

[[nodiscard]] ::EntityType ToTextType(EntityType type) {
	switch (type) {
	case EntityType::Mention: return ::EntityType::Mention;
	case EntityType::Hashtag: return ::EntityType::Hashtag;
	case EntityType::BotCommand: return ::EntityType::BotCommand;
	case EntityType::Url: return ::EntityType::Url;
	case EntityType::Email: return ::EntityType::Email;
	case EntityType::Bold: return ::EntityType::Bold;
	case EntityType::Italic: return ::EntityType::Italic;
	case EntityType::Code: return ::EntityType::Code;
	case EntityType::Pre: return ::EntityType::Pre;
	case EntityType::TextUrl: return ::EntityType::CustomUrl;
	case EntityType::Phone: return ::EntityType::Phone;
	case EntityType::Cashtag: return ::EntityType::Cashtag;
	case EntityType::BankCard: return ::EntityType::BankCard;
	case EntityType::Underline: return ::EntityType::Underline;
	case EntityType::Strike: return ::EntityType::StrikeOut;
	case EntityType::Blockquote: return ::EntityType::Blockquote;
	case EntityType::Spoiler: return ::EntityType::Spoiler;
	default: return ::EntityType::Invalid;
	}
}

[[nodiscard]] std::optional<EntityType> FromTextType(
		::EntityType type,
		int layer) {
	switch (type) {
	case ::EntityType::Bold:
	case ::EntityType::Semibold: return EntityType::Bold;
	case ::EntityType::Italic: return EntityType::Italic;
	case ::EntityType::Code: return EntityType::Code;
	case ::EntityType::Pre: return EntityType::Pre;
	case ::EntityType::CustomUrl: return EntityType::TextUrl;
	case ::EntityType::Underline:
		return (layer >= kMediaLayer)
			? std::make_optional(EntityType::Underline)
			: std::nullopt;
	case ::EntityType::StrikeOut:
		return (layer >= kMediaLayer)
			? std::make_optional(EntityType::Strike)
			: std::nullopt;
	case ::EntityType::Blockquote:
		return (layer >= kMediaLayer)
			? std::make_optional(EntityType::Blockquote)
			: std::nullopt;
	default: return std::nullopt;
	}
}

[[nodiscard]] TextWithEntities ToText(
		const QString &text,
		const std::vector<Entity> &entities) {
	auto result = TextWithEntities{ text };
	const auto size = int(text.size());
	for (const auto &entity : entities) {
		const auto type = ToTextType(entity.type);
		if (type == ::EntityType::Invalid
			|| entity.length <= 0
			|| entity.offset < 0
			|| entity.offset > size
			|| entity.length > size - entity.offset) {
			continue;
		}
		result.entities.push_back(EntityInText(
			type,
			entity.offset,
			entity.length,
			entity.extra));
	}
	return result;
}

[[nodiscard]] std::vector<Entity> FromText(
		const TextWithEntities &text,
		int layer) {
	auto result = std::vector<Entity>();
	for (const auto &entity : text.entities) {
		const auto type = FromTextType(entity.type(), layer);
		if (!type) {
			continue;
		}
		result.push_back({
			.type = *type,
			.offset = entity.offset(),
			.length = entity.length(),
			.extra = ((*type == EntityType::Pre
				|| *type == EntityType::TextUrl)
				? entity.data()
				: QString()),
		});
	}
	return result;
}

void WriteText(QDataStream &stream, const TextWithEntities &text) {
	stream << text.text << qint32(text.entities.size());
	for (const auto &entity : text.entities) {
		stream
			<< qint32(entity.type())
			<< qint32(entity.offset())
			<< qint32(entity.length())
			<< entity.data();
	}
}

[[nodiscard]] TextWithEntities ReadText(QDataStream &stream) {
	auto result = TextWithEntities();
	auto count = qint32();
	stream >> result.text >> count;
	for (auto i = 0; i < count && stream.status() == QDataStream::Ok; ++i) {
		auto type = qint32();
		auto offset = qint32();
		auto length = qint32();
		auto data = QString();
		stream >> type >> offset >> length >> data;
		if (type > 0 && type <= int(::EntityType::FormattedDate)) {
			result.entities.push_back(EntityInText(
				::EntityType(type),
				offset,
				length,
				data));
		}
	}
	return result;
}

void WriteMedia(QDataStream &stream, const Media &media) {
	stream
		<< qint32(media.type)
		<< qint32(media.external ? 1 : 0)
		<< media.thumb
		<< qint32(media.thumbWidth)
		<< qint32(media.thumbHeight)
		<< qint32(media.width)
		<< qint32(media.height)
		<< qint32(media.duration)
		<< qint64(media.size)
		<< media.mime
		<< media.fileName
		<< media.title
		<< media.performer
		<< media.waveform
		<< media.key
		<< media.iv
		<< media.emoji
		<< media.stickerSet
		<< quint64(media.documentId)
		<< quint64(media.documentAccessHash)
		<< qint32(media.documentDate)
		<< qint32(media.documentDc)
		<< double(media.latitude)
		<< double(media.longitude)
		<< media.venueTitle
		<< media.venueAddress
		<< media.venueProvider
		<< media.venueId
		<< media.phone
		<< media.firstName
		<< media.lastName
		<< qint64(media.userId)
		<< quint64(media.fileId)
		<< quint64(media.fileAccessHash)
		<< qint32(media.fileDc)
		<< qint64(media.fileSize)
		<< qint32(media.fileFingerprint)
		<< qint32(media.stored ? 1 : 0);
}

[[nodiscard]] Media ReadMedia(QDataStream &stream) {
	auto result = Media();
	auto type = qint32();
	auto external = qint32();
	auto thumbWidth = qint32();
	auto thumbHeight = qint32();
	auto width = qint32();
	auto height = qint32();
	auto duration = qint32();
	auto size = qint64();
	auto documentId = quint64();
	auto documentAccessHash = quint64();
	auto documentDate = qint32();
	auto documentDc = qint32();
	auto latitude = double();
	auto longitude = double();
	auto userId = qint64();
	auto fileId = quint64();
	auto fileAccessHash = quint64();
	auto fileDc = qint32();
	auto fileSize = qint64();
	auto fileFingerprint = qint32();
	auto stored = qint32();
	stream
		>> type
		>> external
		>> result.thumb
		>> thumbWidth
		>> thumbHeight
		>> width
		>> height
		>> duration
		>> size
		>> result.mime
		>> result.fileName
		>> result.title
		>> result.performer
		>> result.waveform
		>> result.key
		>> result.iv
		>> result.emoji
		>> result.stickerSet
		>> documentId
		>> documentAccessHash
		>> documentDate
		>> documentDc
		>> latitude
		>> longitude
		>> result.venueTitle
		>> result.venueAddress
		>> result.venueProvider
		>> result.venueId
		>> result.phone
		>> result.firstName
		>> result.lastName
		>> userId
		>> fileId
		>> fileAccessHash
		>> fileDc
		>> fileSize
		>> fileFingerprint
		>> stored;
	result.type = (type >= 0 && type <= int(MediaType::Unsupported))
		? MediaType(type)
		: MediaType::Unsupported;
	result.external = (external != 0);
	result.thumbWidth = thumbWidth;
	result.thumbHeight = thumbHeight;
	result.width = width;
	result.height = height;
	result.duration = duration;
	result.size = size;
	result.documentId = documentId;
	result.documentAccessHash = documentAccessHash;
	result.documentDate = documentDate;
	result.documentDc = documentDc;
	result.latitude = latitude;
	result.longitude = longitude;
	result.userId = userId;
	result.fileId = fileId;
	result.fileAccessHash = fileAccessHash;
	result.fileDc = fileDc;
	result.fileSize = fileSize;
	result.fileFingerprint = fileFingerprint;
	result.stored = (stored != 0);
	return result;
}

[[nodiscard]] uint64 FakeAccess(int64 randomId) {
	return uint64(randomId) | 1;
}

[[nodiscard]] QByteArray JpegBytes(const QImage &image, int quality) {
	auto result = QByteArray();
	auto buffer = QBuffer(&result);
	buffer.open(QIODevice::WriteOnly);
	image.save(&buffer, "JPEG", quality);
	return result;
}

[[nodiscard]] QImage Opaque(const QImage &image) {
	if (!image.hasAlphaChannel()) {
		return image;
	}
	auto result = QImage(image.size(), QImage::Format_RGB32);
	result.fill(Qt::white);
	{
		auto p = QPainter(&result);
		p.drawImage(0, 0, image);
	}
	return result;
}

void SetThumb(Media &media, const QImage &image) {
	if (image.isNull()) {
		return;
	}
	const auto thumb = Opaque(image).scaled(
		kThumbSide,
		kThumbSide,
		Qt::KeepAspectRatio,
		Qt::SmoothTransformation);
	media.thumb = JpegBytes(thumb, kThumbQuality);
	media.thumbWidth = thumb.width();
	media.thumbHeight = thumb.height();
}

[[nodiscard]] QString DefaultMime(MediaType type) {
	switch (type) {
	case MediaType::Photo: return u"image/jpeg"_q;
	case MediaType::Video:
	case MediaType::Round:
	case MediaType::Animation: return u"video/mp4"_q;
	case MediaType::Voice: return u"audio/ogg"_q;
	case MediaType::Audio: return u"audio/mpeg"_q;
	default: return u"application/octet-stream"_q;
	}
}

[[nodiscard]] QVector<MTPDocumentAttribute> DocumentAttributes(
		const Media &media) {
	auto result = QVector<MTPDocumentAttribute>();
	if (!media.fileName.isEmpty()) {
		result.push_back(MTP_documentAttributeFilename(
			MTP_string(media.fileName)));
	}
	const auto image = media.mime.startsWith(u"image/"_q);
	const auto imageSize = [&] {
		if (media.width > 0 && media.height > 0) {
			result.push_back(MTP_documentAttributeImageSize(
				MTP_int(media.width),
				MTP_int(media.height)));
		}
	};
	const auto video = [&](bool round) {
		using Flag = MTPDdocumentAttributeVideo::Flag;
		result.push_back(MTP_documentAttributeVideo(
			MTP_flags(round ? Flag::f_round_message : Flag()),
			MTP_double(media.duration),
			MTP_int(media.width),
			MTP_int(media.height),
			MTPint(),
			MTPdouble(),
			MTPstring()));
	};
	switch (media.type) {
	case MediaType::Sticker:
		imageSize();
		result.push_back(MTP_documentAttributeSticker(
			MTP_flags(0),
			MTP_string(media.emoji),
			(media.stickerSet.isEmpty()
				? MTP_inputStickerSetEmpty()
				: MTP_inputStickerSetShortName(
					MTP_string(media.stickerSet))),
			MTPMaskCoords()));
		if (media.mime == u"video/webm"_q) {
			video(false);
		}
		break;
	case MediaType::Animation:
		result.push_back(MTP_documentAttributeAnimated());
		if (image) {
			imageSize();
		} else {
			video(false);
		}
		break;
	case MediaType::Video:
	case MediaType::Round:
		video(media.type == MediaType::Round);
		break;
	case MediaType::Voice:
	case MediaType::Audio: {
		using Flag = MTPDdocumentAttributeAudio::Flag;
		const auto voice = (media.type == MediaType::Voice);
		auto flags = MTPDdocumentAttributeAudio::Flags(0);
		if (voice) {
			flags |= Flag::f_voice;
			if (!media.waveform.isEmpty()) {
				flags |= Flag::f_waveform;
			}
		} else {
			if (!media.title.isEmpty()) {
				flags |= Flag::f_title;
			}
			if (!media.performer.isEmpty()) {
				flags |= Flag::f_performer;
			}
		}
		result.push_back(MTP_documentAttributeAudio(
			MTP_flags(flags),
			MTP_int(media.duration),
			MTP_string(media.title),
			MTP_string(media.performer),
			MTP_bytes(media.waveform)));
	} break;
	default:
		if (image) {
			imageSize();
		}
		break;
	}
	return result;
}

[[nodiscard]] TextWithEntities LocationText(const Media &media) {
	const auto latitude = QString::number(media.latitude, 'f', 6);
	const auto longitude = QString::number(media.longitude, 'f', 6);
	const auto url = u"https://www.openstreetmap.org/?mlat=%1&mlon=%2"
		"#map=16/%1/%2"_q.arg(latitude, longitude);
	auto result = TextWithEntities();
	if (media.type == MediaType::Venue) {
		if (!media.venueTitle.isEmpty()) {
			result.text += media.venueTitle + '\n';
		}
		if (!media.venueAddress.isEmpty()) {
			result.text += media.venueAddress + '\n';
		}
	}
	const auto coordinates = latitude + u", "_q + longitude;
	const auto line = Lower(u"Location: %1"_q).arg(coordinates);
	result.entities.push_back(EntityInText(
		::EntityType::CustomUrl,
		int(result.text.size() + line.indexOf(coordinates)),
		int(coordinates.size()),
		url));
	result.text += line;
	return result;
}

[[nodiscard]] QString MessageTimerText(const Message &message) {
	if (message.note || message.ttl <= 0) {
		return QString();
	}
	const auto left = message.destroyAt
		? std::max(message.destroyAt - base::unixtime::now(), TimeId(1))
		: TimeId(message.ttl);
	return TimerTinyText(left);
}

[[nodiscard]] bool ShowsOnOpen(const Message &message) {
	return IsViewTriggered(message)
		&& !IsHoldMedia(message)
		&& (message.media.type == MediaType::Photo
			|| message.media.type == MediaType::Animation);
}

} // namespace

int ChatIdOf(PeerId peerId) {
	return IsSecretPeerId(peerId)
		? int(uint32((peerToUser(peerId).bare - kPeerBase) / 2))
		: 0;
}

bool IsHoldMedia(const Message &message) {
	if (message.note
		|| message.ttl <= 0
		|| message.ttl > kHoldMediaTtl
		|| !HasFile(message.media)) {
		return false;
	}
	switch (message.media.type) {
	case MediaType::Photo:
	case MediaType::Video:
	case MediaType::Round:
	case MediaType::Animation:
		return true;
	default:
		return false;
	}
}

bool IsViewTriggered(const Message &message) {
	if (message.note || message.ttl <= 0) {
		return false;
	}
	switch (message.media.type) {
	case MediaType::Photo:
	case MediaType::Animation:
		return (message.ttl <= kHoldMediaTtl);
	case MediaType::Video:
	case MediaType::Round:
	case MediaType::Voice:
		return true;
	default:
		return false;
	}
}

QString TimerTinyText(int seconds) {
	if (seconds <= 0) {
		return QString();
	}
	const auto up = [&](int unit) {
		return (seconds + unit - 1) / unit;
	};
	return (seconds < 60)
		? Lower(u"%1s"_q).arg(seconds)
		: (seconds < 3600)
		? Lower(u"%1m"_q).arg(up(60))
		: (seconds < 86400)
		? Lower(u"%1h"_q).arg(up(3600))
		: (seconds < 7 * 86400)
		? Lower(u"%1d"_q).arg(up(86400))
		: Lower(u"%1w"_q).arg(up(7 * 86400));
}

QString TimerFullText(int seconds) {
	const auto make = [](
			int count,
			const QString &one,
			const QString &other) -> QString {
		return Lower(Plural(one, other, count)).arg(count);
	};
	return (seconds <= 0)
		? QString()
		: !(seconds % (7 * 86400))
		? make(seconds / (7 * 86400), u"%1 week"_q, u"%1 weeks"_q)
		: !(seconds % 86400)
		? make(seconds / 86400, u"%1 day"_q, u"%1 days"_q)
		: !(seconds % 3600)
		? make(seconds / 3600, u"%1 hour"_q, u"%1 hours"_q)
		: !(seconds % 60)
		? make(seconds / 60, u"%1 minute"_q, u"%1 minutes"_q)
		: make(seconds, u"%1 second"_q, u"%1 seconds"_q);
}

Manager::Manager(not_null<Main::Session*> session)
: _session(session)
, _store(Vault::Prepare(session))
, _ttlTimer([=] { checkTtls(); }) {
	load();
	crl::on_main(this, [=] {
		for (auto &[id, chat] : _chats) {
			ensureBinding(chat);
			purgeExpired(chat);
			const auto from = std::max(
				int(chat.messages.size()) - kShownMessages,
				0);
			auto unreadLeft = chat.unread;
			auto unreadFrom = int(chat.messages.size());
			for (auto i = int(chat.messages.size()) - 1;
				i >= from && unreadLeft > 0;
				--i) {
				const auto &message = chat.messages[i];
				if (!message.out && !message.note) {
					unreadFrom = i;
					--unreadLeft;
				}
			}
			for (auto i = from; i != int(chat.messages.size()); ++i) {
				const auto &message = chat.messages[i];
				createItem(
					chat,
					message,
					!message.out && !message.note && (i >= unreadFrom));
			}
			if (const auto history = chat.binding.history) {
				Core::App().notifications().clearFromHistory(history);
			}
			if (chat.state == ChatState::Ready) {
				resendUnacked(chat);
			}
			auto downloads = std::vector<int64>();
			for (const auto &message : chat.messages) {
				if (!message.out
					&& HasFile(message.media)
					&& !message.media.stored) {
					downloads.push_back(message.randomId);
				}
			}
			for (const auto randomId : downloads) {
				startDownload(id, randomId);
			}
		}
		_session->data().sendHistoryChangeNotifications();
		requestUsers();
		scheduleTtl();
	});
	_session->changes().peerUpdates(
		Data::PeerUpdate::Flag::Name
	) | rpl::filter([](const Data::PeerUpdate &update) {
		return update.peer->isUser() && !IsSecretPeerId(update.peer->id);
	}) | rpl::on_next([=](const Data::PeerUpdate &update) {
		const auto bare = peerToUser(update.peer->id).bare;
		for (auto &[id, chat] : _chats) {
			if (!chat.binding.real && chat.peerUserId == bare) {
				bindReal(chat);
			}
		}
	}, _lifetime);
	_session->data().itemRemoved(
	) | rpl::filter([](not_null<const HistoryItem*> item) {
		return item->isSending()
			&& IsSecretPeerId(item->history()->peer->id);
	}) | rpl::on_next([=](not_null<const HistoryItem*> item) {
		itemRemoved(item->history()->peer->id, item->id);
	}, _lifetime);
	::Media::Player::instance()->updatedNotifier(
	) | rpl::on_next([=](const ::Media::Player::TrackState &state) {
		const auto context = state.id.contextId();
		const auto document = state.id.audio();
		if (!IsSecretPeerId(context.peer)
			|| !document
			|| &document->session() != _session.get()) {
			return;
		} else if (state.state != ::Media::Player::State::Playing) {
			if (::Media::Player::IsStopped(state.state)
				&& _playViewed == context) {
				_playViewed = FullMsgId();
			}
			return;
		} else if (_playViewed == context) {
			return;
		}
		_playViewed = context;
		viewed(ChatIdOf(context.peer), context.msg);
	}, _lifetime);
}

Manager::~Manager() {
	if (_saveQueued) {
		saveNow();
	}
}

void Manager::load() {
	auto data = QByteArray();
	if (Vault::Read(_store, data)) {
		deserialize(data);
	}
	_loaded = true;
}

void Manager::save() {
	if (_saveQueued) {
		return;
	}
	_saveQueued = true;
	crl::on_main(this, [=] {
		if (_saveQueued) {
			saveNow();
		}
	});
}

void Manager::saveNow() {
	_saveQueued = false;
	if (!Vault::Write(_store, serialize())) {
		LOG(("Tele Secret Error: could not write the secret chats file."));
	}
}

QByteArray Manager::serialize() const {
	auto result = QByteArray();
	{
		auto buffer = QBuffer(&result);
		buffer.open(QIODevice::WriteOnly);
		auto stream = QDataStream(&buffer);
		stream.setVersion(QDataStream::Qt_5_1);
		stream
			<< kSerializeMagic
			<< kSerializeVersion
			<< qint32(_qts)
			<< qint32(_chats.size());
		for (const auto &[id, chat] : _chats) {
			stream
				<< qint32(chat.id)
				<< quint64(chat.accessHash)
				<< quint64(chat.peerUserId)
				<< qint32(chat.creator ? 1 : 0)
				<< qint32(chat.state)
				<< qint32(chat.date)
				<< chat.secret
				<< chat.key
				<< qint64(chat.fingerprint)
				<< chat.keyHash
				<< qint32(chat.dhG)
				<< chat.dhP
				<< qint32(chat.hisLayer)
				<< qint32(chat.inRaw)
				<< qint32(chat.outRaw)
				<< qint32(chat.hisInRaw)
				<< qint64(chat.exchangeId)
				<< chat.pendingKey
				<< chat.oldKey
				<< qint32(chat.unread)
				<< qint32(chat.readSent)
				<< chat.rekeySecret
				<< qint32(chat.keyUses)
				<< qint32(chat.keyDate)
				<< quint64(chat.peerAccessHash)
				<< chat.peerName
				<< qint32(chat.ttl)
				<< qint32(chat.outbox.size());
			for (const auto &packet : chat.outbox) {
				stream
					<< qint32(packet.seqOut)
					<< qint64(packet.randomId)
					<< qint32(packet.service ? 1 : 0)
					<< qint32(packet.acked ? 1 : 0)
					<< packet.object
					<< qint32(packet.file ? 1 : 0)
					<< qint32(packet.big ? 1 : 0)
					<< quint64(packet.uploadId)
					<< qint32(packet.parts)
					<< qint32(packet.fingerprint)
					<< packet.md5
					<< quint64(packet.fileId)
					<< quint64(packet.fileAccessHash);
			}
			stream << qint32(chat.messages.size());
			for (const auto &message : chat.messages) {
				stream
					<< qint64(message.randomId)
					<< qint32(message.out ? 1 : 0)
					<< qint32(message.note ? 1 : 0)
					<< qint32(message.date)
					<< qint32(message.state)
					<< qint64(message.replyTo);
				WriteText(stream, message.text);
				WriteMedia(stream, message.media);
				stream
					<< qint32(message.ttl)
					<< qint32(message.destroyAt);
			}
		}
	}
	return result;
}

void Manager::deserialize(const QByteArray &data) {
	auto stream = QDataStream(data);
	stream.setVersion(QDataStream::Qt_5_1);
	auto magic = quint32();
	auto version = qint32();
	auto qts = qint32();
	auto count = qint32();
	stream >> magic >> version >> qts >> count;
	if (stream.status() != QDataStream::Ok
		|| magic != kSerializeMagic
		|| version < 1
		|| version > kSerializeVersion) {
		LOG(("Tele Secret Error: bad secret chats file."));
		return;
	}
	_qts = qts;
	for (auto i = 0; i < count && stream.status() == QDataStream::Ok; ++i) {
		auto chat = Chat();
		auto id = qint32();
		auto accessHash = quint64();
		auto peerUserId = quint64();
		auto creator = qint32();
		auto state = qint32();
		auto date = qint32();
		auto fingerprint = qint64();
		auto dhG = qint32();
		auto hisLayer = qint32();
		auto inRaw = qint32();
		auto outRaw = qint32();
		auto hisInRaw = qint32();
		auto exchangeId = qint64();
		auto unread = qint32();
		auto readSent = qint32();
		auto outboxCount = qint32();
		stream
			>> id
			>> accessHash
			>> peerUserId
			>> creator
			>> state
			>> date
			>> chat.secret
			>> chat.key
			>> fingerprint
			>> chat.keyHash
			>> dhG
			>> chat.dhP
			>> hisLayer
			>> inRaw
			>> outRaw
			>> hisInRaw
			>> exchangeId
			>> chat.pendingKey
			>> chat.oldKey
			>> unread
			>> readSent;
		auto keyUses = qint32();
		auto keyDate = qint32();
		if (version >= 2) {
			stream >> chat.rekeySecret >> keyUses >> keyDate;
		}
		auto peerAccessHash = quint64();
		if (version >= 3) {
			stream >> peerAccessHash >> chat.peerName;
		}
		auto ttl = qint32();
		if (version >= 5) {
			stream >> ttl;
		}
		stream >> outboxCount;
		chat.peerAccessHash = peerAccessHash;
		chat.ttl = std::max(int(ttl), 0);
		chat.id = id;
		chat.accessHash = accessHash;
		chat.peerUserId = peerUserId;
		chat.creator = (creator != 0);
		chat.state = (state >= 0 && state <= int(ChatState::Discarded))
			? ChatState(state)
			: ChatState::Discarded;
		chat.date = date;
		chat.fingerprint = fingerprint;
		chat.dhG = dhG;
		chat.hisLayer = hisLayer;
		chat.inRaw = inRaw;
		chat.outRaw = outRaw;
		chat.hisInRaw = hisInRaw;
		chat.exchangeId = exchangeId;
		chat.unread = unread;
		chat.readSent = readSent;
		chat.keyUses = keyUses;
		chat.keyDate = keyDate ? TimeId(keyDate) : base::unixtime::now();
		for (auto j = 0;
			j < outboxCount && stream.status() == QDataStream::Ok;
			++j) {
			auto packet = Packet();
			auto seqOut = qint32();
			auto randomId = qint64();
			auto service = qint32();
			auto acked = qint32();
			stream >> seqOut >> randomId >> service >> acked >> packet.object;
			if (version >= 4) {
				auto file = qint32();
				auto big = qint32();
				auto uploadId = quint64();
				auto parts = qint32();
				auto fingerprint = qint32();
				auto fileId = quint64();
				auto fileAccessHash = quint64();
				stream
					>> file
					>> big
					>> uploadId
					>> parts
					>> fingerprint
					>> packet.md5
					>> fileId
					>> fileAccessHash;
				packet.file = (file != 0);
				packet.big = (big != 0);
				packet.uploadId = uploadId;
				packet.parts = parts;
				packet.fingerprint = fingerprint;
				packet.fileId = fileId;
				packet.fileAccessHash = fileAccessHash;
			}
			packet.seqOut = seqOut;
			packet.randomId = randomId;
			packet.service = (service != 0);
			packet.acked = (acked != 0);
			chat.outbox.push_back(std::move(packet));
		}
		auto messages = qint32();
		stream >> messages;
		for (auto j = 0;
			j < messages && stream.status() == QDataStream::Ok;
			++j) {
			auto message = Message();
			auto randomId = qint64();
			auto out = qint32();
			auto note = qint32();
			auto date = qint32();
			auto state = qint32();
			auto replyTo = qint64();
			stream >> randomId >> out >> note >> date >> state >> replyTo;
			message.randomId = randomId;
			message.out = (out != 0);
			message.note = (note != 0);
			message.date = date;
			message.state = (state >= 0 && state <= int(MessageState::Failed))
				? MessageState(state)
				: MessageState::Failed;
			if (message.state == MessageState::Sending) {
				message.state = MessageState::Failed;
			}
			message.replyTo = replyTo;
			message.text = ReadText(stream);
			if (version >= 4) {
				message.media = ReadMedia(stream);
			}
			if (version >= 5) {
				auto messageTtl = qint32();
				auto destroyAt = qint32();
				stream >> messageTtl >> destroyAt;
				message.ttl = std::max(int(messageTtl), 0);
				message.destroyAt = message.ttl ? TimeId(destroyAt) : 0;
			}
			chat.messages.push_back(std::move(message));
		}
		for (const auto &packet : chat.outbox) {
			if (packet.acked || packet.service) {
				continue;
			}
			for (auto &message : chat.messages) {
				if (message.randomId == packet.randomId) {
					message.state = MessageState::Sending;
				}
			}
		}
		if (stream.status() == QDataStream::Ok) {
			const auto chatId = chat.id;
			_chats.emplace(chatId, std::move(chat));
		}
	}
	if (stream.status() != QDataStream::Ok) {
		LOG(("Tele Secret Error: secret chats file is truncated."));
	}
}

int Manager::handleUpdate(const MTPUpdate &update) {
	switch (update.type()) {
	case mtpc_updateNewEncryptedMessage: {
		const auto &data = update.c_updateNewEncryptedMessage();
		handleEncrypted(data.vmessage());
		const auto qts = data.vqts().v;
		if (qts > _qts) {
			_qts = qts;
			_session->api().request(MTPmessages_ReceivedQueue(
				MTP_int(qts)
			)).send();
			save();
		}
		return qts;
	}
	case mtpc_updateEncryption: {
		applyChat(update.c_updateEncryption().vchat());
	} break;
	case mtpc_updateEncryptedChatTyping: {
		const auto &data = update.c_updateEncryptedChatTyping();
		if (const auto chat = find(data.vchat_id().v)) {
			showTyping(*chat);
		}
	} break;
	case mtpc_updateEncryptedMessagesRead: {
		const auto &data = update.c_updateEncryptedMessagesRead();
		if (const auto chat = find(data.vchat_id().v)) {
			const auto maxDate = data.vmax_date().v;
			auto ids = std::vector<int64>();
			for (const auto &message : chat->messages) {
				if (message.out
					&& !message.note
					&& message.date <= maxDate
					&& (message.state == MessageState::Sent
						|| message.state == MessageState::Sending)) {
					ids.push_back(message.randomId);
				}
			}
			for (const auto id : ids) {
				setMessageState(*chat, id, MessageState::Read);
			}
			auto started = false;
			for (auto &message : chat->messages) {
				if (message.out
					&& message.ttl > 0
					&& !message.destroyAt
					&& message.date <= maxDate
					&& message.state == MessageState::Read
					&& !IsViewTriggered(message)) {
					startCountdown(*chat, message);
					started = true;
				}
			}
			if (started) {
				save();
			}
		}
	} break;
	}
	return 0;
}

void Manager::handleDifference(
		const QVector<MTPEncryptedMessage> &messages,
		int qts) {
	for (const auto &message : messages) {
		handleEncrypted(message);
	}
	if (qts > _qts) {
		_qts = qts;
		if (!messages.isEmpty()) {
			_session->api().request(MTPmessages_ReceivedQueue(
				MTP_int(qts)
			)).send();
		}
		save();
	}
}

int Manager::missedQts(int serverQts) {
	if (!_qts) {
		_qts = serverQts;
		save();
		return 0;
	} else if (_qts < serverQts) {
		_serverQts = serverQts;
		return _qts;
	}
	return 0;
}

int Manager::differenceEmpty() {
	const auto qts = std::exchange(_serverQts, 0);
	if (qts > _qts) {
		_qts = qts;
		save();
		return qts;
	}
	return 0;
}

Chat *Manager::find(int chatId) {
	const auto i = _chats.find(chatId);
	return (i != end(_chats)) ? &i->second : nullptr;
}

Chat *Manager::findByPeer(PeerId peerId) {
	return IsSecretPeerId(peerId) ? find(ChatIdOf(peerId)) : nullptr;
}

Chat *Manager::findActiveWith(not_null<UserData*> user) {
	for (auto &[id, chat] : _chats) {
		if (chat.peerUserId == peerToUser(user->id).bare
			&& (chat.state == ChatState::Waiting
				|| chat.state == ChatState::Ready)) {
			return &chat;
		}
	}
	return nullptr;
}

QString Manager::peerName(const Chat &chat) const {
	if (const auto user = _session->data().userLoaded(
			UserId(chat.peerUserId))) {
		return user->name();
	} else if (!chat.peerName.isEmpty()) {
		return chat.peerName;
	}
	return Lower(u"Deleted account"_q);
}

MTPInputEncryptedChat Manager::input(const Chat &chat) const {
	return MTP_inputEncryptedChat(
		MTP_int(chat.id),
		MTP_long(chat.accessHash));
}

void Manager::toast(const QString &text) const {
	Ui::Toast::Show(text);
}

void Manager::changed(Chat &chat) {
	refreshBinding(chat);
	_chatChanges.fire_copy(chat.id);
}

rpl::producer<int> Manager::chatChanges() const {
	return _chatChanges.events();
}

void Manager::requestDh(
		Fn<void(const DhConfig&)> done,
		Fn<void()> fail) {
	_session->api().request(MTPmessages_GetDhConfig(
		MTP_int(_dhVersion),
		MTP_int(256)
	)).done(crl::guard(this, [=](const MTPmessages_DhConfig &result) {
		result.match([&](const MTPDmessages_dhConfig &data) {
			auto config = DhConfig{
				.g = data.vg().v,
				.p = data.vp().v,
				.random = data.vrandom().v,
			};
			if (config.random.size() != 256
				|| !MTP::IsPrimeAndGood(
					bytes::make_span(config.p),
					config.g)) {
				LOG(("Tele Secret Error: bad DH config."));
				fail();
				return;
			}
			_dhVersion = data.vversion().v;
			_dh = DhConfig{ .g = config.g, .p = config.p };
			done(config);
		}, [&](const MTPDmessages_dhConfigNotModified &data) {
			if (!_dh) {
				fail();
				return;
			}
			auto config = *_dh;
			config.random = data.vrandom().v;
			if (config.random.size() != 256) {
				fail();
				return;
			}
			done(config);
		});
	})).fail(crl::guard(this, [=](const MTP::Error &) {
		fail();
	})).send();
}

void Manager::start(not_null<UserData*> user, Fn<void(int)> started) {
	if (const auto existing = findActiveWith(user)) {
		if (started) {
			started(existing->id);
		}
		return;
	}
	const auto userId = peerToUser(user->id).bare;
	requestDh([=](const DhConfig &config) {
		const auto first = MTP::CreateModExp(
			config.g,
			bytes::make_span(config.p),
			bytes::make_span(config.random));
		const auto secret = ToArray(first.randomPower);
		auto randomId = int32();
		while (!randomId) {
			randomId = base::RandomValue<int32>() & 0x7FFFFFFF;
		}
		_session->api().request(MTPmessages_RequestEncryption(
			user->inputUser(),
			MTP_int(randomId),
			MTP_bytes(ToArray(first.modexp))
		)).done(crl::guard(this, [=](const MTPEncryptedChat &result) {
			result.match([&](const MTPDencryptedChatWaiting &data) {
				auto chat = Chat();
				chat.id = data.vid().v;
				chat.accessHash = data.vaccess_hash().v;
				chat.peerUserId = userId;
				chat.creator = true;
				chat.state = ChatState::Waiting;
				chat.date = data.vdate().v;
				chat.secret = secret;
				chat.dhG = config.g;
				chat.dhP = config.p;
				const auto id = chat.id;
				_removed.remove(id);
				auto &added = _chats.emplace(
					id,
					std::move(chat)).first->second;
				ensureBinding(added);
				addNote(
					added,
					Lower(u"You invited %1 to a secret chat."_q).arg(
						peerName(added)),
					added.date);
				saveNow();
				changed(added);
				if (started) {
					started(id);
				}
			}, [&](const MTPDencryptedChatDiscarded &) {
				toast(Lower(u"Couldn't start the secret chat."_q));
			}, [&](const auto &) {
				applyChat(result);
			});
		})).fail(crl::guard(this, [=](const MTP::Error &error) {
			toast(Lower(u"Couldn't start the secret chat: %1"_q).arg(
				error.type()));
		})).send();
	}, [=] {
		toast(Lower(u"Couldn't get the encryption parameters."_q));
	});
}

void Manager::accept(int chatId) {
	const auto chat = find(chatId);
	if (!chat || chat->state != ChatState::Requested || chat->working) {
		return;
	}
	chat->working = true;
	const auto gA = chat->secret;
	requestDh([=](const DhConfig &config) {
		const auto chat = find(chatId);
		if (!chat || chat->state != ChatState::Requested) {
			return;
		}
		const auto second = MTP::CreateModExp(
			config.g,
			bytes::make_span(config.p),
			bytes::make_span(config.random));
		const auto raw = MTP::CreateAuthKey(
			bytes::make_span(gA),
			second.randomPower,
			bytes::make_span(config.p));
		if (raw.empty()) {
			chat->working = false;
			toast(Lower(u"The secret chat request is invalid."_q));
			abort(*chat);
			return;
		}
		const auto key = PadKey(ToArray(raw));
		const auto fingerprint = KeyFingerprint(key);
		chat->dhG = config.g;
		chat->dhP = config.p;
		_session->api().request(MTPmessages_AcceptEncryption(
			input(*chat),
			MTP_bytes(ToArray(second.modexp)),
			MTP_long(fingerprint)
		)).done(crl::guard(this, [=](const MTPEncryptedChat &result) {
			const auto chat = find(chatId);
			if (!chat) {
				return;
			}
			chat->working = false;
			result.match([&](const MTPDencryptedChat &data) {
				if (int64(data.vkey_fingerprint().v) != fingerprint) {
					toast(Lower(u"The encryption keys don't match."_q));
					abort(*chat);
					return;
				}
				chat->accessHash = data.vaccess_hash().v;
				becomeReady(*chat, key);
			}, [&](const auto &) {
				applyChat(result);
			});
		})).fail(crl::guard(this, [=](const MTP::Error &error) {
			const auto chat = find(chatId);
			if (!chat) {
				return;
			}
			chat->working = false;
			const auto type = error.type();
			if (type.startsWith(u"ENCRYPTION_"_q)
				|| type == u"CHAT_ID_INVALID"_q) {
				onDiscarded(chatId, false);
			}
			toast(Lower(u"Couldn't accept the secret chat: %1"_q).arg(type));
		})).send();
	}, [=] {
		if (const auto chat = find(chatId)) {
			chat->working = false;
		}
		toast(Lower(u"Couldn't get the encryption parameters."_q));
	});
}

void Manager::decline(int chatId) {
	remove(chatId);
}

void Manager::remove(int chatId) {
	const auto chat = find(chatId);
	if (!chat) {
		return;
	}
	if (chat->state != ChatState::Discarded) {
		_session->api().request(MTPmessages_DiscardEncryption(
			MTP_flags(0),
			MTP_int(chatId)
		)).send();
	}
	for (const auto &message : chat->messages) {
		dropMedia(*chat, message);
	}
	destroyBinding(*chat);
	_chats.erase(chatId);
	_removed.emplace(chatId);
	saveNow();
	_chatChanges.fire_copy(chatId);
}

void Manager::purge(bool discardOnServer) {
	auto ids = std::vector<int>();
	for (auto &[id, chat] : _chats) {
		if (discardOnServer && chat.state != ChatState::Discarded) {
			_session->api().request(MTPmessages_DiscardEncryption(
				MTP_flags(0),
				MTP_int(id)
			)).send();
		}
		for (const auto &message : chat.messages) {
			dropMedia(chat, message);
		}
		destroyBinding(chat);
		ids.push_back(id);
	}
	_chats.clear();
	_saveQueued = false;
	Vault::Remove(_store);
	for (const auto id : ids) {
		_chatChanges.fire_copy(int(id));
	}
}

void Manager::applyChat(const MTPEncryptedChat &chat) {
	chat.match([&](const MTPDencryptedChatEmpty &) {
	}, [&](const MTPDencryptedChatWaiting &data) {
		if (const auto existing = find(data.vid().v)) {
			existing->accessHash = data.vaccess_hash().v;
			save();
		}
	}, [&](const MTPDencryptedChatRequested &data) {
		onRequested(data);
	}, [&](const MTPDencryptedChat &data) {
		onAccepted(data);
	}, [&](const MTPDencryptedChatDiscarded &data) {
		onDiscarded(data.vid().v, data.is_history_deleted());
	});
}

void Manager::onRequested(const MTPDencryptedChatRequested &data) {
	const auto id = data.vid().v;
	if (find(id)
		|| _removed.contains(id)
		|| data.vadmin_id().v == peerToUser(_session->userPeerId()).bare) {
		return;
	}
	auto chat = Chat();
	chat.id = id;
	chat.accessHash = data.vaccess_hash().v;
	chat.peerUserId = data.vadmin_id().v;
	chat.creator = false;
	chat.state = ChatState::Requested;
	chat.date = data.vdate().v;
	chat.secret = data.vg_a().v;
	auto &added = _chats.emplace(id, std::move(chat)).first->second;
	ensureBinding(added);
	addNote(
		added,
		Lower(u"%1 invited you to a secret chat."_q).arg(peerName(added)),
		added.date,
		true);
	saveNow();
	changed(added);
}

void Manager::onAccepted(const MTPDencryptedChat &data) {
	const auto chat = find(data.vid().v);
	if (!chat) {
		return;
	}
	if (chat->state == ChatState::Waiting && chat->creator) {
		chat->accessHash = data.vaccess_hash().v;
		const auto raw = MTP::CreateAuthKey(
			bytes::make_span(data.vg_a_or_b().v),
			bytes::make_span(chat->secret),
			bytes::make_span(chat->dhP));
		if (raw.empty()) {
			toast(Lower(u"The secret chat answer is invalid."_q));
			abort(*chat);
			return;
		}
		const auto key = PadKey(ToArray(raw));
		if (KeyFingerprint(key) != int64(data.vkey_fingerprint().v)) {
			toast(Lower(u"The encryption keys don't match."_q));
			abort(*chat);
			return;
		}
		becomeReady(*chat, key);
	} else if (chat->state == ChatState::Requested && !chat->working) {
		chat->state = ChatState::Discarded;
		chat->secret = QByteArray();
		addNote(
			*chat,
			Lower(u"The secret chat was accepted on another device."_q),
			base::unixtime::now());
		saveNow();
		changed(*chat);
	}
}

void Manager::onDiscarded(int chatId, bool historyDeleted) {
	const auto chat = find(chatId);
	if (!chat || chat->state == ChatState::Discarded) {
		return;
	}
	chat->state = ChatState::Discarded;
	chat->secret = QByteArray();
	chat->key = QByteArray();
	chat->pendingKey = QByteArray();
	chat->oldKey = QByteArray();
	chat->waiting.clear();
	chat->early.clear();
	if (historyDeleted) {
		clearMessages(*chat);
	}
	addNote(
		*chat,
		Lower(u"The secret chat ended."_q),
		base::unixtime::now());
	saveNow();
	changed(*chat);
}

void Manager::abort(Chat &chat) {
	if (chat.state != ChatState::Discarded) {
		_session->api().request(MTPmessages_DiscardEncryption(
			MTP_flags(0),
			MTP_int(chat.id)
		)).send();
	}
	onDiscarded(chat.id, false);
}

void Manager::becomeReady(Chat &chat, QByteArray key) {
	chat.key = std::move(key);
	chat.fingerprint = KeyFingerprint(chat.key);
	chat.keyHash = KeyVisualHash(chat.key);
	chat.state = ChatState::Ready;
	chat.secret = QByteArray();
	chat.inRaw = chat.outRaw = chat.hisInRaw = 0;
	chat.keyUses = 0;
	chat.keyDate = base::unixtime::now();
	chat.working = false;
	addNote(
		chat,
		(chat.creator
			? Lower(u"%1 joined your secret chat."_q).arg(peerName(chat))
			: Lower(u"You joined the secret chat."_q)),
		base::unixtime::now());
	const auto randomId = RandomId();
	sendService(chat, BuildNotifyLayer(randomId, kLayer), randomId);
	saveNow();
	changed(chat);
	const auto chatId = chat.id;
	auto early = base::take(chat.early);
	for (const auto &entry : early) {
		onEncrypted(
			chatId,
			entry.date,
			entry.bytes,
			entry.file ? &*entry.file : nullptr);
	}
}

void Manager::handleEncrypted(const MTPEncryptedMessage &message) {
	message.match([&](const MTPDencryptedMessage &data) {
		onEncrypted(
			data.vchat_id().v,
			data.vdate().v,
			data.vbytes().v,
			&data.vfile());
	}, [&](const MTPDencryptedMessageService &data) {
		onEncrypted(
			data.vchat_id().v,
			data.vdate().v,
			data.vbytes().v,
			nullptr);
	});
}

void Manager::onEncrypted(
		int chatId,
		TimeId date,
		const QByteArray &bytes,
		const MTPEncryptedFile *file) {
	const auto chat = find(chatId);
	if (!chat) {
		return;
	} else if (chat->state == ChatState::Waiting) {
		if (int(chat->early.size()) < kMaxEarly) {
			chat->early.push_back({
				.date = date,
				.bytes = bytes,
				.file = (file
					? std::make_optional(*file)
					: std::optional<MTPEncryptedFile>()),
			});
		}
		return;
	} else if (chat->state != ChatState::Ready) {
		return;
	}
	const auto fingerprint = PacketFingerprint(bytes);
	auto object = QByteArray();
	auto decrypted = false;
	auto withPending = false;
	auto withCurrent = false;
	if (fingerprint == chat->fingerprint) {
		decrypted = DecryptPacket(chat->key, chat->creator, bytes, object);
		withCurrent = decrypted;
	} else if (!chat->pendingKey.isEmpty()
		&& fingerprint == KeyFingerprint(chat->pendingKey)) {
		decrypted = DecryptPacket(
			chat->pendingKey,
			chat->creator,
			bytes,
			object);
		withPending = decrypted;
	} else if (!chat->oldKey.isEmpty()
		&& fingerprint == KeyFingerprint(chat->oldKey)) {
		decrypted = DecryptPacket(chat->oldKey, chat->creator, bytes, object);
	}
	if (!decrypted) {
		LOG(("Tele Secret Error: could not decrypt a message in %1."
			).arg(chatId));
		return;
	}
	if (withPending) {
		switchToPendingKey(*chat);
	}
	auto inbound = Inbound();
	if (!ParseLayerObject(object, inbound)) {
		LOG(("Tele Secret Error: could not parse a message in %1."
			).arg(chatId));
		return;
	}
	if (file) {
		file->match([&](const MTPDencryptedFile &data) {
			auto &media = inbound.media;
			media.fileId = data.vid().v;
			media.fileAccessHash = data.vaccess_hash().v;
			media.fileSize = data.vsize().v;
			media.fileDc = data.vdc_id().v;
			media.fileFingerprint = data.vkey_fingerprint().v;
		}, [](const MTPDencryptedFileEmpty &) {
		});
	}
	receive(*chat, std::move(inbound), date);
	if (withCurrent && chat->waiting.empty() && !chat->oldKey.isEmpty()) {
		chat->oldKey = QByteArray();
		save();
	}
}

void Manager::receive(Chat &chat, Inbound &&inbound, TimeId date) {
	const auto remoteOut = chat.creator ? 0 : 1;
	if (inbound.outSeqNo < 0
		|| inbound.inSeqNo < 0
		|| (inbound.outSeqNo % 2) != remoteOut
		|| (inbound.inSeqNo % 2) != (1 - remoteOut)) {
		LOG(("Tele Secret Error: bad seq_no parity in %1, aborting."
			).arg(chat.id));
		abort(chat);
		return;
	}
	const auto raw = inbound.outSeqNo / 2;
	if (inbound.service
		&& !inbound.unsupported
		&& inbound.action == ActionKind::Resend
		&& raw >= chat.inRaw
		&& !chat.handledResends.contains(inbound.randomId)) {
		chat.handledResends.emplace(inbound.randomId);
		answerResend(chat, inbound.resendStart, inbound.resendEnd);
	}
	if (raw < chat.inRaw) {
		return;
	} else if (raw > chat.inRaw) {
		if (int(chat.waiting.size()) >= kMaxWaiting) {
			return;
		}
		chat.waiting.emplace(raw, std::make_pair(std::move(inbound), date));
		const auto now = crl::now();
		if (!chat.gapSince) {
			chat.gapSince = now;
		} else if (now - chat.gapSince > kGapTimeout) {
			LOG(("Tele Secret Error: skipping a seq_no gap %1..%2 in %3."
				).arg(chat.inRaw
				).arg(chat.waiting.begin()->first - 1
				).arg(chat.id));
			chat.inRaw = chat.waiting.begin()->first;
			chat.gapSince = 0;
			addNote(
				chat,
				Lower(u"Some messages could not be received."_q),
				date);
			drainWaiting(chat);
			return;
		}
		requestResend(chat, chat.inRaw, chat.waiting.begin()->first - 1);
		return;
	}
	process(chat, inbound, date);
	drainWaiting(chat);
	if (const auto current = find(chat.id); current && current->waiting.empty()) {
		current->gapSince = 0;
	}
}

void Manager::drainWaiting(Chat &chat) {
	const auto chatId = chat.id;
	while (true) {
		const auto current = find(chatId);
		if (!current || current->state != ChatState::Ready) {
			return;
		}
		auto &waiting = current->waiting;
		while (!waiting.empty() && waiting.begin()->first < current->inRaw) {
			waiting.erase(waiting.begin());
		}
		if (waiting.empty() || waiting.begin()->first != current->inRaw) {
			return;
		}
		auto entry = std::move(waiting.begin()->second);
		waiting.erase(waiting.begin());
		process(*current, entry.first, entry.second);
	}
}

void Manager::requestResend(Chat &chat, int fromRaw, int tillRaw) {
	if (tillRaw < fromRaw || tillRaw <= chat.resendRequestedTill) {
		return;
	}
	chat.resendRequestedTill = tillRaw;
	const auto remoteOut = chat.creator ? 0 : 1;
	const auto randomId = RandomId();
	sendService(
		chat,
		BuildResend(
			randomId,
			fromRaw * 2 + remoteOut,
			tillRaw * 2 + remoteOut),
		randomId);
}

void Manager::answerResend(Chat &chat, int start, int end) {
	const auto from = start / 2;
	const auto till = std::min(end / 2, from + kMaxResend);
	auto packets = std::vector<Packet>();
	for (const auto &packet : chat.outbox) {
		if (packet.seqOut >= from && packet.seqOut <= till) {
			packets.push_back(packet);
		}
	}
	if (int(packets.size()) != (till - from + 1)) {
		LOG(("Tele Secret Error: can't resend %1..%2 in %3, have %4."
			).arg(from
			).arg(till
			).arg(chat.id
			).arg(packets.size()));
	}
	for (const auto &packet : packets) {
		sendPacket(chat, packet);
	}
}

void Manager::process(Chat &chat, const Inbound &inbound, TimeId date) {
	const auto hisIn = inbound.inSeqNo / 2;
	if (hisIn > chat.outRaw || hisIn < chat.hisInRaw) {
		LOG(("Tele Secret Error: bad in_seq_no %1 (sent %2, had %3) in %4."
			).arg(inbound.inSeqNo
			).arg(chat.outRaw
			).arg(chat.hisInRaw
			).arg(chat.id));
		abort(chat);
		return;
	}
	chat.inRaw = inbound.outSeqNo / 2 + 1;
	chat.hisInRaw = hisIn;
	++chat.keyUses;
	chat.hisLayer = std::max(chat.hisLayer, inbound.layer);
	if (inbound.unsupported) {
		addNote(
			chat,
			Lower(u"This message isn't supported in tele yet."_q),
			date);
	} else if (inbound.service) {
		processService(chat, inbound, date);
	} else {
		auto message = Message();
		message.randomId = inbound.randomId;
		message.date = date;
		message.text = inbound.text.isEmpty()
			? ToText(inbound.media.caption, {})
			: ToText(inbound.text, inbound.entities);
		message.replyTo = inbound.replyTo;
		message.ttl = std::max(inbound.ttl, 0);
		message.media = inbound.media;
		message.media.caption = QString();
		auto &media = message.media;
		auto notice = QString();
		if (media.type == MediaType::Unsupported) {
			notice = Lower(u"[This media isn't supported in tele yet]"_q);
		} else if (HasFile(media)
			&& (!media.fileId
				|| media.key.size() != kFileKeySize
				|| media.iv.size() != kFileKeySize
				|| (FileFingerprint(media.key, media.iv)
					!= media.fileFingerprint))) {
			LOG(("Tele Secret Error: bad file in %1.").arg(chat.id));
			notice = Lower(u"[This file couldn't be verified]"_q);
		}
		if (!notice.isEmpty()) {
			media = Media();
			message.text = message.text.text.isEmpty()
				? TextWithEntities{ notice }
				: TextWithEntities{ notice + '\n' }.append(
					std::move(message.text));
		}
		if (message.text.text.isEmpty() && media.type == MediaType::None) {
			message.text = TextWithEntities{
				Lower(u"This message isn't supported in tele yet."_q),
			};
		}
		const auto randomId = message.randomId;
		const auto download = HasFile(media);
		addMessage(chat, std::move(message), true);
		if (download) {
			startDownload(chat.id, randomId);
		}
	}
	save();
	if (const auto current = find(chat.id)) {
		maybeRekey(*current);
	}
}

void Manager::processService(
		Chat &chat,
		const Inbound &inbound,
		TimeId date) {
	switch (inbound.action) {
	case ActionKind::NotifyLayer:
		chat.hisLayer = std::max(chat.hisLayer, inbound.actionValue);
		break;
	case ActionKind::Resend:
		if (!chat.handledResends.contains(inbound.randomId)) {
			chat.handledResends.emplace(inbound.randomId);
			answerResend(chat, inbound.resendStart, inbound.resendEnd);
		}
		break;
	case ActionKind::DeleteMessages:
		for (const auto id : inbound.ids) {
			removeMessage(chat, id);
		}
		changed(chat);
		break;
	case ActionKind::ReadMessages: {
		auto started = false;
		for (const auto id : inbound.ids) {
			const auto message = findMessage(chat, id);
			if (message
				&& message->out
				&& message->ttl > 0
				&& !message->destroyAt) {
				startCountdown(chat, *message);
				started = true;
			}
		}
		if (started) {
			save();
		}
	} break;
	case ActionKind::FlushHistory:
		clearMessages(chat);
		changed(chat);
		break;
	case ActionKind::SetTtl: {
		const auto ttl = std::max(inbound.actionValue, 0);
		chat.ttl = ttl;
		addNote(
			chat,
			(ttl
				? Lower(u"%1 set the self-destruct timer to %2"_q).arg(
					peerName(chat),
					TimerFullText(ttl))
				: Lower(u"%1 turned off the self-destruct timer"_q).arg(
					peerName(chat))),
			date);
		changed(chat);
	} break;
	case ActionKind::ScreenshotMessages:
		addNote(
			chat,
			Lower(u"%1 took a screenshot"_q).arg(peerName(chat)),
			date);
		break;
	case ActionKind::Typing:
		showTyping(chat);
		break;
	case ActionKind::RequestKey:
		handleRequestKey(chat, inbound);
		break;
	case ActionKind::CommitKey:
		handleCommitKey(chat, inbound);
		break;
	case ActionKind::AbortKey:
		if (chat.exchangeId && chat.exchangeId == inbound.exchangeId) {
			clearExchange(chat);
			chat.keyUses = 0;
			chat.keyDate = base::unixtime::now();
			save();
		}
		break;
	case ActionKind::AcceptKey:
		handleAcceptKey(chat, inbound);
		break;
	default:
		break;
	}
}

void Manager::handleRequestKey(Chat &chat, const Inbound &inbound) {
	if (chat.exchangeId == inbound.exchangeId && chat.exchangeId) {
		return;
	} else if (chat.exchangeId && !chat.rekeySecret.isEmpty()) {
		if (chat.exchangeId > inbound.exchangeId) {
			return;
		}
		clearExchange(chat);
	} else if (chat.exchangeId) {
		const auto randomId = RandomId();
		sendService(chat, BuildAbortKey(randomId, inbound.exchangeId), randomId);
		return;
	}
	if (chat.dhP.isEmpty() || !chat.dhG) {
		const auto randomId = RandomId();
		sendService(chat, BuildAbortKey(randomId, inbound.exchangeId), randomId);
		return;
	}
	const auto second = MTP::CreateModExp(
		chat.dhG,
		bytes::make_span(chat.dhP),
		bytes::make_span(RandomBytes(MTP::ModExpFirst::kRandomPowerSize)));
	const auto raw = MTP::CreateAuthKey(
		bytes::make_span(inbound.value),
		second.randomPower,
		bytes::make_span(chat.dhP));
	if (raw.empty()) {
		const auto randomId = RandomId();
		sendService(chat, BuildAbortKey(randomId, inbound.exchangeId), randomId);
		return;
	}
	const auto key = PadKey(ToArray(raw));
	chat.exchangeId = inbound.exchangeId;
	chat.pendingKey = key;
	const auto randomId = RandomId();
	sendService(
		chat,
		BuildAcceptKey(
			randomId,
			inbound.exchangeId,
			ToArray(second.modexp),
			KeyFingerprint(key)),
		randomId);
}

void Manager::handleCommitKey(Chat &chat, const Inbound &inbound) {
	if (chat.pendingKey.isEmpty()
		|| !chat.rekeySecret.isEmpty()
		|| chat.exchangeId != inbound.exchangeId) {
		return;
	} else if (KeyFingerprint(chat.pendingKey) != inbound.fingerprint) {
		LOG(("Tele Secret Error: re-key fingerprint mismatch in %1."
			).arg(chat.id));
		abort(chat);
		return;
	}
	switchToPendingKey(chat);
}

void Manager::switchToPendingKey(Chat &chat) {
	if (chat.pendingKey.isEmpty()) {
		return;
	}
	chat.oldKey = chat.key;
	chat.key = base::take(chat.pendingKey);
	chat.fingerprint = KeyFingerprint(chat.key);
	clearExchange(chat);
	chat.keyUses = 0;
	chat.keyDate = base::unixtime::now();
	const auto randomId = RandomId();
	sendService(chat, BuildNoop(randomId), randomId);
	saveNow();
}

void Manager::clearExchange(Chat &chat) {
	chat.exchangeId = 0;
	chat.pendingKey = QByteArray();
	chat.rekeySecret = QByteArray();
}

void Manager::handleAcceptKey(Chat &chat, const Inbound &inbound) {
	const auto abortWith = [&](int64 exchangeId) {
		const auto randomId = RandomId();
		sendService(chat, BuildAbortKey(randomId, exchangeId), randomId);
	};
	if (!chat.exchangeId
		|| chat.exchangeId != inbound.exchangeId
		|| chat.rekeySecret.isEmpty()) {
		abortWith(inbound.exchangeId);
		return;
	}
	const auto raw = MTP::CreateAuthKey(
		bytes::make_span(inbound.value),
		bytes::make_span(chat.rekeySecret),
		bytes::make_span(chat.dhP));
	const auto key = raw.empty() ? QByteArray() : PadKey(ToArray(raw));
	if (key.isEmpty() || KeyFingerprint(key) != inbound.fingerprint) {
		LOG(("Tele Secret Error: bad re-key answer in %1.").arg(chat.id));
		const auto exchangeId = chat.exchangeId;
		clearExchange(chat);
		chat.keyUses = 0;
		chat.keyDate = base::unixtime::now();
		abortWith(exchangeId);
		return;
	}
	const auto exchangeId = chat.exchangeId;
	const auto fingerprint = KeyFingerprint(key);
	auto action = Writer();
	action.writeUInt(kActionCommitKey);
	action.writeLong(exchangeId);
	action.writeLong(fingerprint);
	auto commit = Writer();
	const auto randomId = RandomId();
	commit.writeUInt(kDecryptedMessageService);
	commit.writeLong(randomId);
	commit.writeRaw(action.data());
	sendService(chat, commit.data(), randomId);
	chat.oldKey = chat.key;
	chat.key = key;
	chat.fingerprint = fingerprint;
	clearExchange(chat);
	chat.keyUses = 0;
	chat.keyDate = base::unixtime::now();
	saveNow();
}

void Manager::maybeRekey(Chat &chat) {
	if (chat.state != ChatState::Ready
		|| chat.exchangeId
		|| chat.dhP.isEmpty()
		|| !chat.dhG
		|| chat.hisLayer < kRekeyMinLayer
		|| chat.keyUses <= 0) {
		return;
	} else if (chat.keyUses < kRekeyUses
		&& base::unixtime::now() - chat.keyDate < kRekeyPeriod) {
		return;
	}
	const auto first = MTP::CreateModExp(
		chat.dhG,
		bytes::make_span(chat.dhP),
		bytes::make_span(RandomBytes(MTP::ModExpFirst::kRandomPowerSize)));
	auto exchangeId = int64();
	while (!exchangeId) {
		exchangeId = base::RandomValue<int64>();
	}
	chat.exchangeId = exchangeId;
	chat.rekeySecret = ToArray(first.randomPower);
	auto action = Writer();
	action.writeUInt(kActionRequestKey);
	action.writeLong(exchangeId);
	action.writeBytes(ToArray(first.modexp));
	auto request = Writer();
	const auto randomId = RandomId();
	request.writeUInt(kDecryptedMessageService);
	request.writeLong(randomId);
	request.writeRaw(action.data());
	sendService(chat, request.data(), randomId);
	saveNow();
}

int Manager::sendLayer(const Chat &chat) const {
	return std::min(kLayer, std::max(kMinLayer, chat.hisLayer));
}

void Manager::dispatch(
		Chat &chat,
		const QByteArray &message,
		int64 randomId,
		bool service,
		const Packet *file) {
	if (chat.state != ChatState::Ready || chat.key.isEmpty()) {
		return;
	}
	const auto outParity = chat.creator ? 1 : 0;
	const auto inParity = chat.creator ? 0 : 1;
	auto packet = file ? *file : Packet();
	packet.seqOut = chat.outRaw;
	packet.randomId = randomId;
	packet.service = service;
	packet.acked = false;
	packet.object = BuildLayerObject(
		message,
		sendLayer(chat),
		chat.inRaw * 2 + inParity,
		chat.outRaw * 2 + outParity);
	++chat.outRaw;
	++chat.keyUses;
	chat.outbox.push_back(packet);
	while (int(chat.outbox.size()) > kMaxOutbox) {
		chat.outbox.pop_front();
	}
	saveNow();
	sendPacket(chat, packet);
	if (!service) {
		maybeRekey(chat);
	}
}

void Manager::sendPacket(Chat &chat, const Packet &packet) {
	const auto data = EncryptPacket(chat.key, chat.creator, packet.object);
	if (data.isEmpty()) {
		return;
	}
	const auto chatId = chat.id;
	const auto randomId = packet.randomId;
	const auto done = crl::guard(this, [=](
			const MTPmessages_SentEncryptedMessage &result) {
		packetSent(chatId, randomId, &result);
	});
	const auto fail = crl::guard(this, [=](const MTP::Error &error) {
		packetFailed(chatId, randomId, error.type());
	});
	if (packet.service) {
		chat.lastRequestId = _session->api().request(
			MTPmessages_SendEncryptedService(
				input(chat),
				MTP_long(randomId),
				MTP_bytes(data))
		).done(done).fail(fail).afterRequest(chat.lastRequestId).send();
	} else if (packet.file) {
		const auto file = packet.fileAccessHash
			? MTP_inputEncryptedFile(
				MTP_long(packet.fileId),
				MTP_long(packet.fileAccessHash))
			: packet.big
			? MTP_inputEncryptedFileBigUploaded(
				MTP_long(packet.uploadId),
				MTP_int(packet.parts),
				MTP_int(packet.fingerprint))
			: MTP_inputEncryptedFileUploaded(
				MTP_long(packet.uploadId),
				MTP_int(packet.parts),
				MTP_string(QString::fromLatin1(packet.md5)),
				MTP_int(packet.fingerprint));
		chat.lastRequestId = _session->api().request(
			MTPmessages_SendEncryptedFile(
				MTP_flags(0),
				input(chat),
				MTP_long(randomId),
				MTP_bytes(data),
				file)
		).done(done).fail(fail).afterRequest(chat.lastRequestId).send();
	} else {
		chat.lastRequestId = _session->api().request(
			MTPmessages_SendEncrypted(
				MTP_flags(0),
				input(chat),
				MTP_long(randomId),
				MTP_bytes(data))
		).done(done).fail(fail).afterRequest(chat.lastRequestId).send();
	}
}

void Manager::packetSent(
		int chatId,
		int64 randomId,
		const MTPmessages_SentEncryptedMessage *result) {
	const auto chat = find(chatId);
	if (!chat) {
		return;
	}
	auto file = (const MTPEncryptedFile*)nullptr;
	if (result) {
		result->match([&](const MTPDmessages_sentEncryptedFile &data) {
			file = &data.vfile();
		}, [](const MTPDmessages_sentEncryptedMessage &) {
		});
	}
	const auto message = findMessage(*chat, randomId);
	if (file) {
		file->match([&](const MTPDencryptedFile &data) {
			for (auto &packet : chat->outbox) {
				if (packet.randomId == randomId && packet.file) {
					packet.fileId = data.vid().v;
					packet.fileAccessHash = data.vaccess_hash().v;
				}
			}
			if (message) {
				message->media.fileId = data.vid().v;
				message->media.fileAccessHash = data.vaccess_hash().v;
				message->media.fileDc = data.vdc_id().v;
				message->media.fileSize = data.vsize().v;
			}
		}, [](const MTPDencryptedFileEmpty &) {
		});
	}
	for (auto &packet : chat->outbox) {
		if (packet.randomId == randomId) {
			packet.acked = true;
		}
	}
	if (const auto message = findMessage(*chat, randomId)) {
		if (message->state == MessageState::Sending
			|| message->state == MessageState::Failed) {
			setMessageState(*chat, randomId, MessageState::Sent);
		}
	}
	save();
}

void Manager::packetFailed(int chatId, int64 randomId, const QString &type) {
	const auto chat = find(chatId);
	if (!chat) {
		return;
	}
	LOG(("Tele Secret Error: send failed in %1: %2").arg(chatId).arg(type));
	if (type == u"RANDOM_ID_DUPLICATE"_q) {
		packetSent(chatId, randomId, nullptr);
		return;
	}
	if (const auto message = findMessage(*chat, randomId)) {
		if (message->state == MessageState::Sending) {
			setMessageState(*chat, randomId, MessageState::Failed);
		}
	}
	if (type.startsWith(u"ENCRYPTION_"_q) || type == u"CHAT_ID_INVALID"_q) {
		onDiscarded(chatId, false);
	}
}

void Manager::sendService(
		Chat &chat,
		const QByteArray &message,
		int64 randomId) {
	dispatch(chat, message, randomId, true);
}

void Manager::resendUnacked(Chat &chat) {
	auto packets = std::vector<Packet>();
	for (const auto &packet : chat.outbox) {
		if (!packet.acked) {
			packets.push_back(packet);
		}
	}
	for (const auto &packet : packets) {
		sendPacket(chat, packet);
	}
}

void Manager::sendText(int chatId, TextWithEntities text, int64 replyTo) {
	const auto chat = find(chatId);
	if (!chat || chat->state != ChatState::Ready) {
		return;
	}
	TextUtilities::PrepareForSending(text, 0);
	TextUtilities::Trim(text);
	auto left = std::move(text);
	auto sending = TextWithEntities();
	auto first = true;
	while (TextUtilities::CutPart(sending, left, kMessagePart)) {
		const auto current = find(chatId);
		if (!current || current->state != ChatState::Ready) {
			return;
		}
		auto data = OutboundText();
		data.randomId = RandomId();
		data.text = sending.text;
		data.entities = FromText(sending, sendLayer(*current));
		data.replyTo = first ? replyTo : 0;
		data.ttl = current->ttl;
		first = false;

		auto message = Message();
		message.randomId = data.randomId;
		message.out = true;
		message.date = base::unixtime::now();
		message.state = MessageState::Sending;
		message.text = ToText(data.text, data.entities);
		message.replyTo = data.replyTo;
		message.ttl = data.ttl;
		addMessage(*current, std::move(message), true);
		dispatch(*current, BuildMessage(data), data.randomId, false);
	}
}

void Manager::deleteMessages(
		int chatId,
		const std::vector<int64> &randomIds) {
	const auto chat = find(chatId);
	if (!chat || randomIds.empty()) {
		return;
	}
	auto announce = std::vector<int64>();
	for (const auto id : randomIds) {
		if (const auto message = findMessage(*chat, id)) {
			if (!message->note) {
				announce.push_back(id);
			}
			removeMessage(*chat, id);
		}
		for (auto &packet : chat->outbox) {
			if (packet.randomId != id || packet.acked || packet.service) {
				continue;
			}
			auto parsed = Inbound();
			if (ParseLayerObject(packet.object, parsed)) {
				packet.object = BuildLayerObject(
					BuildDeleteMessages(id, { id }),
					parsed.layer,
					parsed.inSeqNo,
					parsed.outSeqNo);
				packet.service = true;
				packet.file = false;
			}
		}
	}
	if (chat->state == ChatState::Ready && !announce.empty()) {
		const auto randomId = RandomId();
		sendService(*chat, BuildDeleteMessages(randomId, announce), randomId);
	}
	save();
	changed(*chat);
}

void Manager::markRead(int chatId) {
	const auto chat = find(chatId);
	if (!chat) {
		return;
	}
	auto &owner = _session->data();
	const auto &binding = chat->binding;
	if (binding.history) {
		for (const auto &[randomId, msgId] : binding.items) {
			if (const auto item = owner.message(binding.user->id, msgId)) {
				owner.histories().readClientSideMessage(item);
			}
		}
		if (binding.history->unreadCount()) {
			binding.history->setUnreadCount(0);
		}
		Core::App().notifications().clearIncomingFromHistory(
			binding.history);
	}
	auto maxDate = TimeId();
	for (const auto &message : chat->messages) {
		if (!message.out && !message.note) {
			maxDate = std::max(maxDate, message.date);
		}
	}
	auto dirty = (chat->unread != 0);
	chat->unread = 0;
	const auto real = chat->binding.real;
	const auto ghost = real && HideRead(real);
	const auto ready = (chat->state == ChatState::Ready);
	if (ready && maxDate > chat->readSent && !ghost) {
		chat->readSent = maxDate;
		dirty = true;
		_session->api().request(MTPmessages_ReadEncryptedHistory(
			input(*chat),
			MTP_int(maxDate)
		)).send();
	}
	if (!KeepSecretMedia()) {
		const auto till = (ready || ghost) ? chat->readSent : maxDate;
		auto shown = std::vector<int64>();
		for (auto &message : chat->messages) {
			if (message.out
				|| message.note
				|| message.ttl <= 0
				|| message.destroyAt
				|| message.date > till) {
				continue;
			} else if (ShowsOnOpen(message)) {
				if (ghost) {
					continue;
				}
				shown.push_back(message.randomId);
			} else if (IsViewTriggered(message)) {
				continue;
			}
			startCountdown(*chat, message);
			dirty = true;
		}
		if (ready && !shown.empty()) {
			const auto serviceId = RandomId();
			sendService(
				*chat,
				BuildReadMessages(serviceId, shown),
				serviceId);
		}
	}
	if (dirty) {
		save();
	}
}

void Manager::setTyping(int chatId) {
	const auto chat = find(chatId);
	if (!chat || chat->state != ChatState::Ready) {
		return;
	} else if (const auto real = chat->binding.real; real && HideTyping(real)) {
		return;
	}
	const auto now = crl::now();
	if (chat->typingSent && now - chat->typingSent < kTypingSendEvery) {
		return;
	}
	chat->typingSent = now;
	_session->api().request(MTPmessages_SetEncryptedTyping(
		input(*chat),
		MTP_bool(true)
	)).send();
}

void Manager::setTtl(int chatId, int ttl) {
	const auto chat = find(chatId);
	ttl = std::max(ttl, 0);
	if (!chat || chat->state != ChatState::Ready || chat->ttl == ttl) {
		return;
	}
	chat->ttl = ttl;
	const auto randomId = RandomId();
	sendService(*chat, BuildSetTtl(randomId, ttl), randomId);
	addNote(
		*chat,
		(ttl
			? Lower(u"You set the self-destruct timer to %1"_q).arg(
				TimerFullText(ttl))
			: Lower(u"You turned off the self-destruct timer"_q)),
		base::unixtime::now());
	changed(*chat);
}

void Manager::viewed(int chatId, MsgId msgId) {
	if (KeepSecretMedia()) {
		return;
	}
	const auto chat = find(chatId);
	const auto randomId = randomIdOf(chatId, msgId);
	const auto message = (chat && randomId)
		? findMessage(*chat, randomId)
		: nullptr;
	if (!message
		|| message->out
		|| message->destroyAt
		|| !IsViewTriggered(*message)) {
		return;
	}
	startViewCountdown(*chat, *message, false);
}

void Manager::markViewed(int chatId, MsgId msgId) {
	const auto chat = find(chatId);
	const auto randomId = randomIdOf(chatId, msgId);
	const auto message = (chat && randomId)
		? findMessage(*chat, randomId)
		: nullptr;
	if (!message
		|| message->out
		|| message->note
		|| message->ttl <= 0
		|| message->destroyAt) {
		return;
	} else if (IsViewTriggered(*message)) {
		startViewCountdown(*chat, *message, true);
		return;
	}
	const auto date = message->date;
	startCountdown(*chat, *message);
	if (chat->state == ChatState::Ready && date > chat->readSent) {
		chat->readSent = date;
		_session->api().request(MTPmessages_ReadEncryptedHistory(
			input(*chat),
			MTP_int(date)
		)).send();
	}
	save();
}

void Manager::startCountdown(Chat &chat, Message &message) {
	if (message.ttl <= 0 || message.destroyAt) {
		return;
	}
	message.destroyAt = base::unixtime::now() + message.ttl;
	refreshTimerText(chat, message);
	scheduleTtl();
}

void Manager::startViewCountdown(Chat &chat, Message &message, bool force) {
	const auto real = chat.binding.real;
	if (!force && real && HideRead(real)) {
		return;
	}
	const auto randomId = message.randomId;
	startCountdown(chat, message);
	save();
	if (chat.state == ChatState::Ready) {
		const auto serviceId = RandomId();
		sendService(
			chat,
			BuildReadMessages(serviceId, { randomId }),
			serviceId);
	}
}

void Manager::scheduleTtl() {
	if (!_ttlTimer.isActive()) {
		_ttlTimer.callEach(kTtlCheckEvery);
	}
}

void Manager::checkTtls() {
	const auto now = base::unixtime::now();
	auto running = false;
	for (auto &[id, chat] : _chats) {
		auto expired = std::vector<int64>();
		for (const auto &message : chat.messages) {
			if (!message.destroyAt) {
				continue;
			} else if (message.destroyAt <= now) {
				expired.push_back(message.randomId);
			} else {
				running = true;
				refreshTimerText(chat, message);
			}
		}
		if (!expired.empty()) {
			for (const auto randomId : expired) {
				removeMessage(chat, randomId);
			}
			save();
			changed(chat);
		}
	}
	if (!running) {
		_ttlTimer.cancel();
	}
}

void Manager::purgeExpired(Chat &chat) {
	const auto now = base::unixtime::now();
	auto expired = std::vector<int64>();
	for (const auto &message : chat.messages) {
		if (message.destroyAt && message.destroyAt <= now) {
			expired.push_back(message.randomId);
		}
	}
	if (expired.empty()) {
		return;
	}
	for (const auto randomId : expired) {
		removeMessage(chat, randomId);
	}
	save();
}

void Manager::refreshTimerText(const Chat &chat, const Message &message) {
	const auto key = Key(chat.id, message.randomId);
	const auto text = MessageTimerText(message);
	auto &cached = _timerTexts[key];
	if (cached == text) {
		return;
	}
	cached = text;
	const auto &binding = chat.binding;
	const auto i = binding.items.find(message.randomId);
	if (!binding.user || i == end(binding.items)) {
		return;
	}
	auto &owner = _session->data();
	if (const auto item = owner.message(binding.user->id, i->second)) {
		owner.notifyItemDataChange(item);
	}
}

int64 Manager::randomIdOf(int chatId, MsgId msgId) const {
	const auto i = _chats.find(chatId);
	if (i == end(_chats)) {
		return 0;
	}
	const auto &ids = i->second.binding.randomIds;
	const auto j = ids.find(msgId);
	return (j != end(ids)) ? j->second : 0;
}

bool Manager::outgoingRead(int chatId, MsgId msgId) const {
	const auto randomId = randomIdOf(chatId, msgId);
	if (!randomId) {
		return false;
	}
	const auto &chat = _chats.find(chatId)->second;
	for (const auto &message : chat.messages) {
		if (message.randomId == randomId) {
			return (message.state == MessageState::Read);
		}
	}
	return false;
}

QString Manager::timerText(int chatId, MsgId msgId) const {
	const auto message = messageOf(chatId, msgId);
	return message ? MessageTimerText(*message) : QString();
}

UserData *Manager::realUser(PeerId fakePeerId) const {
	if (!IsSecretPeerId(fakePeerId)) {
		return nullptr;
	}
	const auto i = _chats.find(ChatIdOf(fakePeerId));
	return (i != end(_chats)) ? i->second.binding.real : nullptr;
}

Message *Manager::findMessage(Chat &chat, int64 randomId) {
	for (auto &message : chat.messages) {
		if (message.randomId == randomId) {
			return &message;
		}
	}
	return nullptr;
}

void Manager::addMessage(Chat &chat, Message message, bool fresh) {
	if (findMessage(chat, message.randomId)) {
		return;
	}
	const auto unread = fresh && !message.out && !message.note;
	if (unread) {
		++chat.unread;
	}
	chat.messages.push_back(std::move(message));
	createItem(chat, chat.messages.back(), unread);
	while (int(chat.messages.size()) > kMaxMessages) {
		dropMedia(chat, chat.messages.front());
		destroyItem(chat, chat.messages.front().randomId);
		chat.messages.erase(begin(chat.messages));
	}
	save();
}

void Manager::addNote(
		Chat &chat,
		const QString &text,
		TimeId date,
		bool unread) {
	auto message = Message();
	message.randomId = RandomId();
	message.note = true;
	message.date = date;
	message.text = TextWithEntities{ text };
	chat.messages.push_back(message);
	createItem(chat, chat.messages.back(), unread);
	save();
}

void Manager::setMessageState(
		Chat &chat,
		int64 randomId,
		MessageState state) {
	const auto message = findMessage(chat, randomId);
	if (!message || message->state == state) {
		return;
	}
	message->state = state;
	save();
	const auto &binding = chat.binding;
	const auto i = binding.items.find(randomId);
	if (!binding.user || i == end(binding.items)) {
		return;
	}
	auto &owner = _session->data();
	const auto item = owner.message(binding.user->id, i->second);
	if (!item) {
		return;
	}
	if (state == MessageState::Failed) {
		if (item->isSending()) {
			item->sendFailed();
		}
	} else if (item->isSending()) {
		item->markEphemeralSent();
	} else if (item->hasFailed()) {
		destroyItem(chat, randomId);
		createItem(chat, *message, false);
		return;
	}
	owner.requestItemRepaint(item);
}

void Manager::removeMessage(Chat &chat, int64 randomId) {
	if (const auto message = findMessage(chat, randomId)) {
		dropMedia(chat, *message);
	}
	destroyItem(chat, randomId);
	chat.messages.erase(
		ranges::remove(chat.messages, randomId, &Message::randomId),
		end(chat.messages));
}

void Manager::clearMessages(Chat &chat) {
	auto ids = std::vector<int64>();
	for (const auto &message : chat.messages) {
		ids.push_back(message.randomId);
		dropMedia(chat, message);
	}
	for (const auto id : ids) {
		destroyItem(chat, id);
	}
	chat.messages.clear();
	chat.unread = 0;
	if (const auto history = chat.binding.history) {
		history->setUnreadCount(0);
	}
}

void Manager::ensureBinding(Chat &chat) {
	auto &binding = chat.binding;
	auto &owner = _session->data();
	if (!binding.real) {
		binding.real = owner.userLoaded(UserId(chat.peerUserId));
		if (binding.real) {
			const auto chatId = chat.id;
			_session->changes().peerUpdates(
				binding.real,
				(Data::PeerUpdate::Flag::Name
					| Data::PeerUpdate::Flag::Photo)
			) | rpl::on_next([=](const Data::PeerUpdate &update) {
				const auto chat = find(chatId);
				if (!chat) {
					return;
				}
				refreshBinding(*chat);
				if ((update.flags & Data::PeerUpdate::Flag::Photo)
					&& chat->binding.user) {
					_session->changes().peerUpdated(
						chat->binding.user,
						Data::PeerUpdate::Flag::Photo);
				}
			}, binding.lifetime);
		}
	}
	rememberPeer(chat);
	const auto name = peerName(chat);
	if (!binding.user) {
		using Flag = MTPDuser::Flag;
		binding.user = owner.processUser(MTP_user(
			MTP_flags(Flag::f_first_name | Flag::f_photo),
			MTP_long(FakeBare(chat.id)),
			MTPlong(),
			MTP_string(name),
			MTPstring(),
			MTPstring(),
			MTPstring(),
			MTP_userProfilePhotoEmpty(),
			MTPUserStatus(),
			MTPint(),
			MTPVector<MTPRestrictionReason>(),
			MTPstring(),
			MTPstring(),
			MTPEmojiStatus(),
			MTPVector<MTPUsername>(),
			MTPRecentStory(),
			MTPPeerColor(),
			MTPPeerColor(),
			MTPint(),
			MTPlong(),
			MTPlong(),
			MTPlong()));
		binding.user->setCallsStatus(UserData::CallsStatus::Disabled);
		if (binding.user->notify().settingsUnknown()) {
			binding.user->notify().resetToDefault();
		}
	} else if (binding.user->name() != name) {
		binding.user->setName(name, QString(), QString(), QString());
	}
	if (!binding.history) {
		binding.history = owner.history(binding.user);
		if (!binding.history->folderKnown()) {
			binding.history->applyDialogFields(nullptr, 0, 0, 0);
			binding.history->dialogEntryApplied();
		}
	}
}

void Manager::rememberPeer(Chat &chat) {
	const auto real = chat.binding.real;
	if (!real) {
		return;
	}
	auto dirty = false;
	if (const auto hash = real->accessHash()
		; hash && hash != chat.peerAccessHash) {
		chat.peerAccessHash = hash;
		dirty = true;
	}
	if (const auto name = real->name()
		; !name.isEmpty() && name != chat.peerName) {
		chat.peerName = name;
		dirty = true;
	}
	if (dirty) {
		save();
	}
}

void Manager::bindReal(Chat &chat) {
	if (chat.binding.real || !chat.binding.user) {
		return;
	}
	ensureBinding(chat);
	if (!chat.binding.real) {
		return;
	}
	_session->changes().peerUpdated(
		chat.binding.user,
		(Data::PeerUpdate::Flag::Photo
			| Data::PeerUpdate::Flag::OnlineStatus));
	_chatChanges.fire_copy(chat.id);
}

void Manager::refreshUsers() {
	for (auto &[id, chat] : _chats) {
		bindReal(chat);
	}
	requestUsers();
}

void Manager::requestUsers() {
	if (_usersRequested) {
		return;
	}
	auto users = QVector<MTPInputUser>();
	for (const auto &[id, chat] : _chats) {
		if (!chat.binding.real && chat.peerUserId && chat.peerAccessHash) {
			users.push_back(MTP_inputUser(
				MTP_long(chat.peerUserId),
				MTP_long(chat.peerAccessHash)));
		}
	}
	if (users.isEmpty()) {
		return;
	}
	_usersRequested = true;
	_session->api().request(MTPusers_GetUsers(
		MTP_vector<MTPInputUser>(std::move(users))
	)).done(crl::guard(this, [=](const MTPVector<MTPUser> &result) {
		_session->data().processUsers(result);
		for (auto &[id, chat] : _chats) {
			bindReal(chat);
		}
	})).fail(crl::guard(this, [=](const MTP::Error &) {
		_usersRequested = false;
	})).send();
}

void Manager::refreshBinding(Chat &chat) {
	ensureBinding(chat);
	_session->changes().peerUpdated(
		chat.binding.user,
		Data::PeerUpdate::Flag::OnlineStatus);
}

void Manager::createItem(Chat &chat, const Message &message, bool unread) {
	auto &binding = chat.binding;
	if (!binding.history || binding.items.contains(message.randomId)) {
		return;
	}
	const auto history = binding.history;
	auto &owner = _session->data();
	const auto id = owner.nextLocalMessageId();
	binding.items[message.randomId] = id;
	binding.randomIds[id] = message.randomId;
	auto flags = MessageFlags(MessageFlag::Local);
	auto item = (HistoryItem*)nullptr;
	if (message.note) {
		if (unread) {
			flags |= MessageFlag::ClientSideUnread;
		}
		item = history->makeMessage(
			HistoryItemCommonFields{
				.id = id,
				.flags = flags,
				.date = message.date,
			},
			PreparedServiceText{ .text = message.text });
		history->addNewLocalMessage(item);
	} else {
		flags |= MessageFlag::HasFromId;
		if (message.out) {
			flags |= MessageFlag::Outgoing;
			if (message.state == MessageState::Sending
				|| message.state == MessageState::Failed) {
				flags |= MessageFlag::BeingSent;
			}
		} else if (unread) {
			flags |= MessageFlag::ClientSideUnread;
		}
		auto replyTo = FullReplyTo();
		if (message.replyTo) {
			const auto i = binding.items.find(message.replyTo);
			if (i != end(binding.items)) {
				replyTo.messageId = FullMsgId(binding.user->id, i->second);
				flags |= MessageFlag::HasReplyInfo;
			}
		}
		auto fields = HistoryItemCommonFields{
			.id = id,
			.flags = flags,
			.from = (message.out
				? _session->userPeerId()
				: binding.user->id),
			.replyTo = replyTo,
			.date = message.date,
			.mediaSpoiler = (!message.out && IsHoldMedia(message)),
		};
		const auto &media = message.media;
		if (media.external) {
			item = history->addNewLocalMessage(
				std::move(fields),
				externalDocument(media),
				message.text);
		} else if (HasFile(media) && media.type == MediaType::Photo) {
			item = history->addNewLocalMessage(
				std::move(fields),
				mediaPhoto(chat, message),
				message.text);
		} else if (HasFile(media)) {
			item = history->addNewLocalMessage(
				std::move(fields),
				mediaDocument(chat, message),
				message.text);
		} else if (media.type == MediaType::Contact) {
			item = history->addNewLocalMessage(
				std::move(fields),
				message.text,
				MTP_messageMediaContact(
					MTP_string(media.phone),
					MTP_string(media.firstName),
					MTP_string(media.lastName),
					MTP_string(QString()),
					MTP_long(media.userId)));
		} else if (media.type == MediaType::Geo
			|| media.type == MediaType::Venue) {
			auto text = LocationText(media);
			if (!message.text.empty()) {
				text.append(u"\n\n"_q).append(message.text);
			}
			item = history->addNewLocalMessage(
				std::move(fields),
				text,
				MTP_messageMediaEmpty());
		} else {
			item = history->addNewLocalMessage(
				std::move(fields),
				message.text,
				MTP_messageMediaEmpty());
		}
		if (message.state == MessageState::Failed) {
			item->sendFailed();
		}
	}
	owner.sendHistoryChangeNotifications();
}

void Manager::destroyItem(Chat &chat, int64 randomId) {
	auto &binding = chat.binding;
	_timerTexts.remove(Key(chat.id, randomId));
	const auto i = binding.items.find(randomId);
	if (i == end(binding.items)) {
		return;
	}
	const auto msgId = i->second;
	binding.items.erase(i);
	binding.randomIds.remove(msgId);
	if (binding.user) {
		if (const auto item = _session->data().message(
				binding.user->id,
				msgId)) {
			item->destroy();
		}
	}
}

void Manager::destroyBinding(Chat &chat) {
	auto &binding = chat.binding;
	auto ids = std::vector<int64>();
	for (const auto &[randomId, msgId] : binding.items) {
		ids.push_back(randomId);
	}
	for (const auto id : ids) {
		destroyItem(chat, id);
	}
	if (binding.user && binding.history) {
		_session->data().deleteConversationLocally(binding.user);
	}
	binding.history = nullptr;
	binding.real = nullptr;
	binding.lifetime.destroy();
}

void Manager::showTyping(Chat &chat) {
	const auto &binding = chat.binding;
	if (!binding.history || !binding.user) {
		return;
	}
	_session->data().sendActionManager().registerFor(
		binding.history,
		MsgId(0),
		binding.user,
		MTP_sendMessageTypingAction(),
		base::unixtime::now());
}

not_null<DocumentData*> Manager::mediaDocument(
		Chat &chat,
		const Message &message) {
	auto &binding = chat.binding;
	if (const auto i = binding.documents.find(message.randomId)
		; i != end(binding.documents)) {
		return i->second;
	}
	const auto &media = message.media;
	const auto document = _session->data().document(
		DocumentId(uint64(message.randomId)),
		FakeAccess(message.randomId),
		QByteArray(),
		message.date,
		DocumentAttributes(media),
		(media.mime.isEmpty() ? DefaultMime(media.type) : media.mime),
		InlineImageLocation(),
		ImageWithLocation(),
		ImageWithLocation(),
		false,
		(media.fileDc ? media.fileDc : _session->mainDcId()),
		media.size);
	document->setNotSupportsStreaming();
	binding.documents.emplace(message.randomId, document);
	_documentKeys[document] = Key(chat.id, message.randomId);
	return document;
}

not_null<PhotoData*> Manager::mediaPhoto(
		Chat &chat,
		const Message &message) {
	auto &binding = chat.binding;
	if (const auto i = binding.photos.find(message.randomId)
		; i != end(binding.photos)) {
		return i->second;
	}
	const auto &media = message.media;
	const auto id = PhotoId(uint64(message.randomId));
	const auto access = FakeAccess(message.randomId);
	const auto dc = media.fileDc ? media.fileDc : _session->mainDcId();
	const auto width = (media.width > 0)
		? media.width
		: std::max(media.thumbWidth, 1) * 4;
	const auto height = (media.height > 0)
		? media.height
		: std::max(media.thumbHeight, 1) * 4;
	const auto large = ImageWithLocation{
		.location = ImageLocation(
			{ StorageFileLocation(
				dc,
				_session->userId(),
				MTP_inputPhotoFileLocation(
					MTP_long(id),
					MTP_long(access),
					MTP_bytes(QByteArray()),
					MTP_string(u"y"_q))) },
			width,
			height),
		.bytesCount = int(media.size),
	};
	const auto photo = _session->data().photo(
		id,
		access,
		QByteArray(),
		message.date,
		dc,
		false,
		QByteArray(),
		ImageWithLocation(),
		ImageWithLocation(),
		large,
		ImageWithLocation(),
		ImageWithLocation(),
		crl::time(0));
	binding.photos.emplace(message.randomId, photo);
	_photoKeys[photo] = Key(chat.id, message.randomId);
	return photo;
}

not_null<DocumentData*> Manager::externalDocument(const Media &media) {
	auto &owner = _session->data();
	const auto existing = owner.document(DocumentId(media.documentId));
	if (existing->hasRemoteLocation()) {
		return existing;
	}
	const auto result = owner.document(
		DocumentId(media.documentId),
		media.documentAccessHash,
		QByteArray(),
		media.documentDate,
		DocumentAttributes(media),
		media.mime,
		InlineImageLocation(),
		ImageWithLocation(),
		ImageWithLocation(),
		false,
		media.documentDc,
		media.size);
	if (!media.stickerSet.isEmpty()) {
		requestStickerSet(media.stickerSet);
	}
	return result;
}

void Manager::requestStickerSet(const QString &shortName) {
	if (_stickerSetsRequested.contains(shortName)) {
		return;
	}
	_stickerSetsRequested.emplace(shortName);
	_session->api().request(MTPmessages_GetStickerSet(
		MTP_inputStickerSetShortName(MTP_string(shortName)),
		MTP_int(0)
	)).done(crl::guard(this, [=](const MTPmessages_StickerSet &result) {
		result.match([&](const MTPDmessages_stickerSet &data) {
			auto &owner = _session->data();
			for (const auto &document : data.vdocuments().v) {
				const auto parsed = owner.processDocument(document);
				if (parsed->status == FileDownloadFailed) {
					parsed->status = FileReady;
				}
				owner.notifyDocumentLayoutChanged(parsed);
			}
		}, [](const MTPDmessages_stickerSetNotModified &) {
		});
	})).send();
}

bool Manager::ownsDocument(not_null<const DocumentData*> document) const {
	return _documentKeys.contains(document);
}

bool Manager::ownsPhoto(not_null<const PhotoData*> photo) const {
	return _photoKeys.contains(photo);
}

const Message *Manager::messageOf(int chatId, MsgId msgId) const {
	const auto i = _chats.find(chatId);
	if (i == end(_chats)) {
		return nullptr;
	}
	const auto randomId = randomIdOf(chatId, msgId);
	for (const auto &message : i->second.messages) {
		if (message.randomId == randomId) {
			return &message;
		}
	}
	return nullptr;
}

bool Manager::loadDocument(
		not_null<DocumentData*> document,
		const Data::FileOrigin &origin,
		const QString &toFile,
		bool autoLoading) {
	const auto i = _documentKeys.find(document);
	if (i == end(_documentKeys)) {
		return false;
	}
	const auto key = i->second;
	const auto viewable = document->isVideoFile()
		|| document->isAnimation()
		|| document->isVoiceMessage()
		|| document->isVideoMessage()
		|| document->isAudioFile()
		|| document->sticker()
		|| document->isImage();
	const auto saveTo = (autoLoading || viewable) ? QString() : toFile;
	const auto copy = origin;
	materialize(key, saveTo.isEmpty() ? Fn<void()>() : Fn<void()>([=] {
		const auto media = document->activeMediaView();
		if (media && media->loaded()) {
			document->save(copy, saveTo);
		}
	}));
	return true;
}

bool Manager::loadPhoto(not_null<PhotoData*> photo) {
	const auto i = _photoKeys.find(photo);
	if (i == end(_photoKeys)) {
		return false;
	}
	materialize(i->second, nullptr);
	return true;
}

void Manager::loadMedia(int chatId, MsgId msgId, Fn<void()> done) {
	const auto randomId = randomIdOf(chatId, msgId);
	if (!randomId) {
		return;
	}
	materialize(Key(chatId, randomId), std::move(done));
}

void Manager::materialize(Key key, Fn<void()> done) {
	const auto chat = find(key.first);
	const auto message = chat ? findMessage(*chat, key.second) : nullptr;
	if (!message || !HasFile(message->media) || _broken.contains(key)) {
		return;
	}
	for (const auto &held : _held) {
		if (held.key == key) {
			const auto loaded = (held.photo && held.photo->loaded())
				|| (held.document && held.document->loaded());
			if (loaded) {
				if (done) {
					done();
				}
				return;
			}
		}
	}
	if (done) {
		_waiters[key].push_back(std::move(done));
	}
	if (!message->media.stored) {
		startDownload(key.first, key.second);
		return;
	} else if (_materializing.contains(key)) {
		return;
	}
	_materializing.emplace(key);
	const auto photo = (message->media.type == MediaType::Photo);
	const auto name = Vault::FileName(key.first, key.second);
	const auto weak = base::make_weak(this);
	crl::async([=, store = _store] {
		auto plain = QByteArray();
		const auto ok = Vault::ReadFile(store, name, plain);
		auto image = (ok && photo)
			? Images::Read({ .content = plain }).image
			: QImage();
		crl::on_main(weak, [=, image = std::move(image)] {
			_materializing.remove(key);
			if (!ok) {
				LOG(("Tele Secret Error: could not read a stored file."));
				const auto owner = find(key.first);
				const auto entry = owner
					? findMessage(*owner, key.second)
					: nullptr;
				if (entry && !entry->out && entry->media.fileId) {
					entry->media.stored = false;
					save();
					startDownload(key.first, key.second);
				} else {
					_broken.emplace(key);
					_waiters.erase(key);
				}
				return;
			}
			present(key, plain, image);
		});
	});
}

void Manager::present(
		Key key,
		const QByteArray &bytes,
		const QImage &image) {
	const auto chat = find(key.first);
	if (!chat || !findMessage(*chat, key.second) || bytes.isEmpty()) {
		_waiters.erase(key);
		return;
	}
	auto &owner = _session->data();
	const auto &binding = chat->binding;
	if (const auto i = binding.photos.find(key.second)
		; i != end(binding.photos)) {
		const auto photo = i->second;
		if (image.isNull()) {
			_broken.emplace(key);
			_waiters.erase(key);
			return;
		}
		auto media = photo->createMediaView();
		media->set(
			Data::PhotoSize::Large,
			Data::PhotoSize::Large,
			image,
			bytes);
		hold({ .key = key, .photo = media, .size = int64(bytes.size()) });
		owner.photoLoadDone(photo);
	} else if (const auto j = binding.documents.find(key.second)
		; j != end(binding.documents)) {
		const auto document = j->second;
		auto media = document->createMediaView();
		media->setBytes(bytes);
		hold({
			.key = key,
			.document = media,
			.size = int64(bytes.size()),
		});
		owner.documentLoadDone(document);
	}
	runWaiters(key);
}

void Manager::runWaiters(Key key) {
	const auto i = _waiters.find(key);
	if (i == end(_waiters)) {
		return;
	}
	auto callbacks = std::move(i->second);
	_waiters.erase(i);
	for (const auto &callback : callbacks) {
		callback();
	}
}

void Manager::hold(Held held) {
	for (auto i = begin(_held); i != end(_held); ++i) {
		if (i->key == held.key) {
			_heldBytes -= i->size;
			_held.erase(i);
			break;
		}
	}
	_heldBytes += held.size;
	_held.push_back(std::move(held));
	while (_heldBytes > kHeldLimit && _held.size() > 1) {
		_heldBytes -= _held.front().size;
		_held.pop_front();
	}
}

void Manager::dropMedia(Chat &chat, const Message &message) {
	const auto key = Key(chat.id, message.randomId);
	cancelTransfer(key);
	_waiters.erase(key);
	_broken.remove(key);
	for (auto i = begin(_held); i != end(_held); ++i) {
		if (i->key == key) {
			_heldBytes -= i->size;
			_held.erase(i);
			break;
		}
	}
	auto &binding = chat.binding;
	if (const auto i = binding.documents.find(message.randomId)
		; i != end(binding.documents)) {
		const auto document = i->second;
		document->uploadingData = nullptr;
		_documentKeys.remove(document);
		binding.documents.erase(i);
	}
	if (const auto i = binding.photos.find(message.randomId)
		; i != end(binding.photos)) {
		const auto photo = i->second;
		photo->uploadingData = nullptr;
		_photoKeys.remove(photo);
		binding.photos.erase(i);
	}
	if (HasFile(message.media)) {
		Vault::RemoveFile(_store, Vault::FileName(chat.id, message.randomId));
	}
}

void Manager::itemRemoved(PeerId peerId, MsgId msgId) {
	const auto chat = findByPeer(peerId);
	if (!chat) {
		return;
	}
	auto &binding = chat->binding;
	const auto i = binding.randomIds.find(msgId);
	if (i == end(binding.randomIds)) {
		return;
	}
	const auto randomId = i->second;
	binding.randomIds.erase(i);
	binding.items.remove(randomId);
	const auto chatId = chat->id;
	crl::on_main(this, [=] {
		if (const auto chat = find(chatId)) {
			if (findMessage(*chat, randomId)) {
				deleteMessages(chatId, { randomId });
			}
		}
	});
}

Manager::Prepared Manager::PrepareFile(OutgoingFile &&file) {
	auto result = Prepared();
	auto bytes = std::move(file.content);
	if (bytes.isEmpty() && !file.path.isEmpty()) {
		auto f = QFile(file.path);
		if (f.size() > kMaxFileSize) {
			result.error = u"too big"_q;
			return result;
		} else if (f.open(QIODevice::ReadOnly)) {
			bytes = f.readAll();
		}
	}
	if (bytes.isEmpty()) {
		result.error = u"empty"_q;
		return result;
	} else if (bytes.size() > kMaxFileSize) {
		result.error = u"too big"_q;
		return result;
	}
	auto &media = result.media;
	media.type = file.type;
	media.mime = file.mime;
	media.fileName = file.name;
	media.width = file.width;
	media.height = file.height;
	media.duration = file.duration;
	media.title = file.title;
	media.performer = file.performer;
	media.waveform = file.waveform;
	if (media.type == MediaType::Photo) {
		auto image = file.image.isNull()
			? Images::Read({ .content = bytes }).image
			: file.image;
		if (image.isNull()) {
			media.type = MediaType::Document;
		} else {
			image = Opaque(image);
			if (image.width() > kPhotoSide || image.height() > kPhotoSide) {
				image = image.scaled(
					kPhotoSide,
					kPhotoSide,
					Qt::KeepAspectRatio,
					Qt::SmoothTransformation);
			}
			bytes = JpegBytes(image, kPhotoQuality);
			media.mime = u"image/jpeg"_q;
			media.fileName = QString();
			media.width = image.width();
			media.height = image.height();
			SetThumb(media, image);
			result.image = std::move(image);
		}
	} else if ((media.type == MediaType::Round
		|| media.type == MediaType::Video
		|| media.type == MediaType::Animation)
		&& !media.mime.startsWith(u"image/"_q)
		&& (media.width <= 0 || file.image.isNull())) {
		const auto info = ::Media::Clip::PrepareForSending(QString(), bytes);
		if (const auto video = std::get_if<
				Ui::PreparedFileInformation::Video>(&info.media)) {
			if (!media.duration && video->duration > 0) {
				media.duration = int(video->duration / 1000);
			}
			if (file.image.isNull()) {
				file.image = video->thumbnail;
			}
		}
		if (!file.image.isNull()
			&& (media.width <= 0 || media.height <= 0)) {
			media.width = file.image.width();
			media.height = file.image.height();
		}
		SetThumb(media, file.image);
	} else if (media.type == MediaType::Video
		|| media.type == MediaType::Round
		|| media.type == MediaType::Animation
		|| (media.type == MediaType::Document
			&& media.mime.startsWith(u"image/"_q))) {
		SetThumb(media, file.image);
	}
	if (media.mime.isEmpty()) {
		media.mime = DefaultMime(media.type);
	}
	if (media.type == MediaType::Round) {
		const auto side = std::max(media.width, media.height);
		if (side <= 0) {
			media.width = media.height = 384;
		}
	}
	media.size = bytes.size();
	result.bytes = std::move(bytes);
	return result;
}

void Manager::sendFile(int chatId, OutgoingFile file) {
	const auto chat = find(chatId);
	if (!chat || chat->state != ChatState::Ready) {
		return;
	}
	const auto weak = base::make_weak(this);
	auto caption = std::move(file.caption);
	const auto replyTo = file.replyTo;
	crl::async([=, file = std::move(file)]() mutable {
		auto prepared = PrepareFile(std::move(file));
		crl::on_main(weak, [=, prepared = std::move(prepared)]() mutable {
			sendPrepared(chatId, std::move(prepared), caption, replyTo);
		});
	});
}

void Manager::sendPrepared(
		int chatId,
		Prepared &&prepared,
		TextWithEntities caption,
		int64 replyTo) {
	const auto chat = find(chatId);
	if (!chat || chat->state != ChatState::Ready) {
		return;
	} else if (prepared.error == u"too big"_q) {
		toast(Lower(u"Files over 100 MB can't be sent in secret chats."_q));
		return;
	} else if (!prepared.error.isEmpty()) {
		toast(Lower(u"Couldn't read the file."_q));
		return;
	}
	TextUtilities::PrepareForSending(caption, 0);
	TextUtilities::Trim(caption);
	auto message = Message();
	message.randomId = RandomId();
	message.out = true;
	message.date = base::unixtime::now();
	message.state = MessageState::Sending;
	message.replyTo = replyTo;
	message.ttl = chat->ttl;
	message.media = std::move(prepared.media);
	message.media.key = RandomBytes(kFileKeySize);
	message.media.iv = RandomBytes(kFileKeySize);
	message.media.fileFingerprint = FileFingerprint(
		message.media.key,
		message.media.iv);
	message.text = ToText(
		caption.text,
		FromText(caption, sendLayer(*chat)));
	const auto key = Key(chatId, message.randomId);
	const auto media = message.media;
	const auto bytes = prepared.bytes;
	addMessage(*chat, std::move(message), true);
	present(key, bytes, prepared.image);
	setUploadProgress(key, 0, bytes.size());
	_transfers[key].upload = true;
	const auto name = Vault::FileName(chatId, key.second);
	const auto weak = base::make_weak(this);
	crl::async([=, store = _store] {
		const auto stored = Vault::WriteFile(store, name, bytes);
		auto encrypted = EncryptFile(bytes, media.key, media.iv);
		auto md5 = (encrypted.size() > kBigFileSize)
			? QByteArray()
			: Md5Hex(encrypted);
		crl::on_main(weak, [=, encrypted = std::move(encrypted)]() mutable {
			filePrepared(key, stored, std::move(encrypted), md5);
		});
	});
}

void Manager::filePrepared(
		Key key,
		bool stored,
		QByteArray encrypted,
		QByteArray md5) {
	const auto chat = find(key.first);
	const auto message = chat ? findMessage(*chat, key.second) : nullptr;
	const auto i = _transfers.find(key);
	if (!message || i == end(_transfers)) {
		Vault::RemoveFile(_store, Vault::FileName(key.first, key.second));
		return;
	} else if (encrypted.isEmpty()) {
		transferFailed(key, u"ENCRYPT_FAILED"_q);
		return;
	}
	message->media.stored = stored;
	if (!stored) {
		LOG(("Tele Secret Error: could not store a sent file."));
	}
	save();
	auto &transfer = i->second;
	transfer.total = encrypted.size();
	transfer.data = std::move(encrypted);
	transfer.md5 = md5;
	transfer.big = (transfer.total > kBigFileSize);
	transfer.parts = int((transfer.total + kPartSize - 1) / kPartSize);
	transfer.uploadId = uint64(RandomId());
	transfer.fingerprint = message->media.fileFingerprint;
	uploadNext(key);
}

void Manager::uploadNext(Key key) {
	const auto i = _transfers.find(key);
	if (i == end(_transfers)) {
		return;
	}
	auto &transfer = i->second;
	while (transfer.inFlight < kTransferInFlight
		&& transfer.nextOffset < transfer.total) {
		const auto offset = transfer.nextOffset;
		const auto part = int(offset / kPartSize);
		const auto size = std::min(
			int64(kPartSize),
			transfer.total - offset);
		transfer.nextOffset += size;
		++transfer.inFlight;
		const auto bytes = transfer.data.mid(int(offset), int(size));
		const auto done = crl::guard(this, [=](const MTPBool &) {
			uploadPartDone(key, size);
		});
		const auto fail = crl::guard(this, [=](const MTP::Error &error) {
			transferFailed(key, error.type());
		});
		const auto dc = MTP::uploadDcId(part % kTransferSessions);
		const auto requestId = transfer.big
			? _session->api().request(MTPupload_SaveBigFilePart(
				MTP_long(transfer.uploadId),
				MTP_int(part),
				MTP_int(transfer.parts),
				MTP_bytes(bytes)
			)).done(done).fail(fail).toDC(dc).send()
			: _session->api().request(MTPupload_SaveFilePart(
				MTP_long(transfer.uploadId),
				MTP_int(part),
				MTP_bytes(bytes)
			)).done(done).fail(fail).toDC(dc).send();
		transfer.requests.emplace(requestId);
	}
}

void Manager::uploadPartDone(Key key, int64 size) {
	const auto i = _transfers.find(key);
	if (i == end(_transfers)) {
		return;
	}
	auto &transfer = i->second;
	--transfer.inFlight;
	transfer.doneBytes += size;
	setUploadProgress(key, transfer.doneBytes, transfer.total);
	if (transfer.doneBytes >= transfer.total) {
		finishUpload(key);
	} else {
		uploadNext(key);
	}
}

void Manager::finishUpload(Key key) {
	const auto i = _transfers.find(key);
	const auto chat = find(key.first);
	const auto message = chat ? findMessage(*chat, key.second) : nullptr;
	if (i == end(_transfers) || !message) {
		cancelTransfer(key);
		return;
	}
	auto file = Packet();
	file.file = true;
	file.big = i->second.big;
	file.uploadId = i->second.uploadId;
	file.parts = i->second.parts;
	file.fingerprint = i->second.fingerprint;
	file.md5 = i->second.md5;
	message->media.fileSize = i->second.total;
	_transfers.erase(i);
	if (chat->state != ChatState::Ready) {
		setMessageState(*chat, key.second, MessageState::Failed);
		return;
	}
	auto data = OutboundText();
	data.randomId = message->randomId;
	data.text = message->text.text;
	data.entities = FromText(message->text, sendLayer(*chat));
	data.replyTo = message->replyTo;
	data.ttl = message->ttl;
	data.media = &message->media;
	dispatch(*chat, BuildMessage(data), data.randomId, false, &file);
}

void Manager::setUploadProgress(Key key, int64 offset, int64 size) {
	const auto chat = find(key.first);
	if (!chat) {
		return;
	}
	auto &owner = _session->data();
	const auto &binding = chat->binding;
	const auto done = (offset >= size);
	const auto apply = [&](std::unique_ptr<Data::UploadState> &state) {
		if (done) {
			state = nullptr;
			return;
		} else if (!state) {
			state = std::make_unique<Data::UploadState>(size);
		}
		state->offset = offset;
		state->size = size;
	};
	if (const auto i = binding.photos.find(key.second)
		; i != end(binding.photos)) {
		apply(i->second->uploadingData);
		owner.requestPhotoViewRepaint(i->second);
	} else if (const auto j = binding.documents.find(key.second)
		; j != end(binding.documents)) {
		apply(j->second->uploadingData);
		owner.requestDocumentViewRepaint(j->second);
	}
}

void Manager::transferFailed(Key key, const QString &type) {
	const auto i = _transfers.find(key);
	if (i == end(_transfers)) {
		return;
	}
	const auto upload = i->second.upload;
	cancelTransfer(key);
	LOG(("Tele Secret Error: file %1 failed in %2: %3"
		).arg(upload ? u"upload"_q : u"download"_q
		).arg(key.first
		).arg(type));
	const auto chat = find(key.first);
	if (!chat) {
		return;
	}
	if (upload) {
		setUploadProgress(key, 1, 1);
		setMessageState(*chat, key.second, MessageState::Failed);
		toast(Lower(u"Couldn't send the file: %1"_q).arg(type));
	} else if (_waiters.contains(key)) {
		_waiters.erase(key);
		toast(Lower(u"Couldn't download the file: %1"_q).arg(type));
	}
}

void Manager::cancelTransfer(Key key) {
	const auto i = _transfers.find(key);
	if (i == end(_transfers)) {
		return;
	}
	for (const auto requestId : i->second.requests) {
		_session->api().request(requestId).cancel();
	}
	_transfers.erase(i);
}

void Manager::startDownload(int chatId, int64 randomId) {
	const auto key = Key(chatId, randomId);
	const auto chat = find(chatId);
	const auto message = chat ? findMessage(*chat, randomId) : nullptr;
	if (!message
		|| message->out
		|| !HasFile(message->media)
		|| message->media.stored
		|| _transfers.contains(key)) {
		return;
	} else if (!message->media.fileId || message->media.fileSize <= 0) {
		_waiters.erase(key);
		return;
	}
	const auto &media = message->media;
	if (media.size > kMaxFileSize || media.fileSize > kMaxFileSize + 16) {
		if (_waiters.contains(key)) {
			_waiters.erase(key);
			toast(Lower(u"Files over 100 MB can't be downloaded in "
				"secret chats."_q));
		}
		return;
	}
	auto &transfer = _transfers[key];
	transfer.upload = false;
	transfer.total = media.fileSize;
	transfer.dcId = media.fileDc ? media.fileDc : _session->mainDcId();
	downloadNext(key);
}

void Manager::downloadNext(Key key) {
	const auto i = _transfers.find(key);
	const auto chat = find(key.first);
	const auto message = chat ? findMessage(*chat, key.second) : nullptr;
	if (i == end(_transfers) || !message) {
		cancelTransfer(key);
		return;
	}
	auto &transfer = i->second;
	const auto location = MTP_inputEncryptedFileLocation(
		MTP_long(message->media.fileId),
		MTP_long(message->media.fileAccessHash));
	while (transfer.inFlight < kTransferInFlight
		&& transfer.nextOffset < transfer.total) {
		const auto offset = transfer.nextOffset;
		transfer.nextOffset += kPartSize;
		++transfer.inFlight;
		const auto index = int(offset / kPartSize) % kTransferSessions;
		const auto requestId = _session->api().request(MTPupload_GetFile(
			MTP_flags(0),
			location,
			MTP_long(offset),
			MTP_int(kPartSize)
		)).done(crl::guard(this, [=](const MTPupload_File &result) {
			result.match([&](const MTPDupload_file &data) {
				downloadPartDone(key, offset, data.vbytes().v);
			}, [&](const MTPDupload_fileCdnRedirect &) {
				transferFailed(key, u"CDN_REDIRECT"_q);
			});
		})).fail(crl::guard(this, [=](const MTP::Error &error) {
			transferFailed(key, error.type());
		})).toDC(MTP::downloadDcId(transfer.dcId, index)).send();
		transfer.requests.emplace(requestId);
	}
}

void Manager::downloadPartDone(Key key, int64 offset, QByteArray bytes) {
	const auto i = _transfers.find(key);
	if (i == end(_transfers)) {
		return;
	}
	auto &transfer = i->second;
	--transfer.inFlight;
	const auto expected = std::min(transfer.total, offset + kPartSize);
	if (offset + int64(bytes.size()) < expected) {
		transferFailed(key, u"FILE_TRUNCATED"_q);
		return;
	}
	transfer.doneBytes += bytes.size();
	transfer.received.emplace(offset, std::move(bytes));
	if (transfer.doneBytes >= transfer.total) {
		finishDownload(key);
	} else {
		downloadNext(key);
	}
}

void Manager::finishDownload(Key key) {
	const auto i = _transfers.find(key);
	const auto chat = find(key.first);
	const auto message = chat ? findMessage(*chat, key.second) : nullptr;
	if (i == end(_transfers) || !message) {
		cancelTransfer(key);
		return;
	}
	auto encrypted = QByteArray();
	encrypted.reserve(int(i->second.total));
	for (const auto &[offset, part] : i->second.received) {
		if (offset != encrypted.size()) {
			transferFailed(key, u"FILE_PARTS_INVALID"_q);
			return;
		}
		encrypted.append(part);
	}
	encrypted.resize(int(std::min(int64(encrypted.size()), i->second.total)));
	_transfers.erase(i);
	const auto media = message->media;
	const auto name = Vault::FileName(key.first, key.second);
	const auto photo = (media.type == MediaType::Photo);
	const auto weak = base::make_weak(this);
	crl::async([=, store = _store, encrypted = std::move(encrypted)] {
		auto plain = QByteArray();
		const auto ok = DecryptFile(
			encrypted,
			media.key,
			media.iv,
			media.size,
			plain);
		const auto stored = ok && Vault::WriteFile(store, name, plain);
		auto image = (ok && photo)
			? Images::Read({ .content = plain }).image
			: QImage();
		crl::on_main(weak, [=, image = std::move(image)] {
			const auto chat = find(key.first);
			const auto message = chat
				? findMessage(*chat, key.second)
				: nullptr;
			if (!message) {
				Vault::RemoveFile(_store, name);
				return;
			} else if (!ok) {
				LOG(("Tele Secret Error: could not decrypt a file in %1."
					).arg(key.first));
				_broken.emplace(key);
				_waiters.erase(key);
				return;
			}
			message->media.stored = stored;
			save();
			present(key, plain, image);
		});
	});
}

void Manager::sendSticker(
		int chatId,
		not_null<DocumentData*> document,
		int64 replyTo) {
	const auto chat = find(chatId);
	const auto sticker = document->sticker();
	if (!chat || chat->state != ChatState::Ready || !sticker) {
		return;
	}
	auto access = uint64();
	document->mtpInput().match([&](const MTPDinputDocument &data) {
		access = data.vaccess_hash().v;
	}, [](const MTPDinputDocumentEmpty &) {
	});
	if (!access) {
		toast(Lower(u"This sticker can't be sent in secret chats."_q));
		return;
	}
	auto setName = sticker->set.shortName;
	if (setName.isEmpty() && sticker->set.id) {
		const auto &sets = _session->data().stickers().sets();
		if (const auto i = sets.find(sticker->set.id); i != end(sets)) {
			setName = i->second->shortName;
		}
	}
	auto message = Message();
	message.randomId = RandomId();
	message.out = true;
	message.date = base::unixtime::now();
	message.state = MessageState::Sending;
	message.replyTo = replyTo;
	message.ttl = chat->ttl;
	auto &media = message.media;
	media.type = MediaType::Sticker;
	media.external = true;
	media.documentId = document->id;
	media.documentAccessHash = access;
	media.documentDate = document->date;
	media.documentDc = document->videoPreloadLocation().dcId();
	media.mime = document->mimeString();
	media.size = document->size;
	media.width = document->dimensions.width();
	media.height = document->dimensions.height();
	media.emoji = sticker->alt;
	media.stickerSet = setName;
	if (!media.documentDc) {
		toast(Lower(u"This sticker can't be sent in secret chats."_q));
		return;
	}
	auto data = OutboundText();
	data.randomId = message.randomId;
	data.replyTo = replyTo;
	data.ttl = message.ttl;
	const auto object = [&] {
		data.media = &media;
		return BuildMessage(data);
	}();
	const auto randomId = message.randomId;
	addMessage(*chat, std::move(message), true);
	if (const auto current = find(chatId)) {
		dispatch(*current, object, randomId, false);
	}
}

} // namespace Tele::Secret
