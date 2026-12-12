#include "tele/tele_kept_store.h"

#include "base/random.h"
#include "base/timer.h"
#include "base/unixtime.h"
#include "core/file_location.h"
#include "core/version.h"
#include "data/data_channel.h"
#include "data/data_document.h"
#include "data/data_forum_topic.h"
#include "data/data_media_types.h"
#include "data/data_peer.h"
#include "data/data_photo.h"
#include "data/data_session.h"
#include "data/stickers/data_stickers.h"
#include "data/data_user.h"
#include "history/history.h"
#include "history/history_item.h"
#include "history/history_item_components.h"
#include "history/view/history_view_item_preview.h"
#include "main/main_session.h"
#include "storage/cache/storage_cache_database.h"
#include "storage/details/storage_file_utilities.h"
#include "storage/file_download.h"
#include "storage/serialize_document.h"
#include "storage/serialize_peer.h"
#include "storage/storage_account.h"
#include "tele/tele_options.h"
#include "tele/tele_recover_forwarded.h"

#include <crl/crl_object_on_queue.h>

#include <QtCore/QBuffer>
#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QSaveFile>

namespace Tele {
namespace {

using namespace Storage::details;

constexpr auto kMagic = quint32(0x7E1E4B50);
constexpr auto kLegacyVersion = qint32(1);
constexpr auto kVersion = qint32(2);
constexpr auto kFileMagic = quint32(0x7E1E4B46);
constexpr auto kFileVersion = qint32(1);
constexpr auto kChunkSize = 1024 * 1024;
constexpr auto kSizeLimit = int64(200) * 1024 * 1024;
constexpr auto kPruneTarget = kSizeLimit - kSizeLimit / 10;
constexpr auto kCompactSlack = int64(4) * 1024 * 1024;
constexpr auto kOverhead = int64(48);
constexpr auto kWriteDelay = crl::time(5000);
constexpr auto kPruneDelay = crl::time(3600) * 1000;
constexpr auto kMaxEntries = quint32(1000000);
constexpr auto kMaxEntities = quint32(100000);
constexpr auto kMaxVersions = quint32(10000);
constexpr auto kDay = TimeId(86400);

enum class EntryKind : quint8 {
	Deleted = 1,
	Edits = 2,
	Thread = 3,
};

constexpr auto kAllKinds = std::array{
	EntryKind::Deleted,
	EntryKind::Edits,
	EntryKind::Thread,
};

enum class Op : quint8 {
	Put = 1,
	Remove = 2,
	Media = 3,
};

enum class ContentKind : quint8 {
	Text = 0,
	Photo = 1,
	Document = 2,
};

enum class ExtraKind : quint8 {
	None = 0,
	Sticker = 1,
	Audio = 2,
};

constexpr auto kOutgoing = quint32(1);
constexpr auto kPost = quint32(2);
constexpr auto kHasFrom = quint32(4);
constexpr auto kRecoveredTag = quint32(0x7E1E4652);
constexpr auto kExpiresTag = quint32(0x7E1E5454);

struct Entry {
	TimeId stamp = 0;
	QByteArray blob;
	QString media;
	int64 mediaSize = 0;
	bool own = false;
	bool withChat = false;
	bool expiring = false;
	bool inferred = false;
	qint32 appVersion = AppVersion;
};

struct Content {
	TextWithEntities text;
	PhotoData *photo = nullptr;
	DocumentData *document = nullptr;
	bool spoiler = false;
};

using Entries = std::map<FullMsgId, Entry>;

struct Stored {
	EntryKind kind = EntryKind::Deleted;
	FullMsgId id;
	Entry entry;
};

[[nodiscard]] QString RandomHex() {
	return u"%1"_q.arg(base::RandomValue<uint64>(), 16, 16, QChar('0'));
}

[[nodiscard]] TimeId Retention() {
	const auto value = SavedHistoryPeriod();
	return (value == u"forever"_q)
		? TimeId(0)
		: (value == u"1"_q)
		? kDay
		: (value == u"30"_q)
		? (30 * kDay)
		: (7 * kDay);
}

[[nodiscard]] QDataStream &Prepared(QDataStream &stream) {
	stream.setVersion(QDataStream::Qt_5_1);
	return stream;
}

void WriteText(QDataStream &stream, const TextWithEntities &text) {
	stream << text.text << quint32(text.entities.size());
	for (const auto &entity : text.entities) {
		stream
			<< qint32(entity.type())
			<< qint32(entity.offset())
			<< qint32(entity.length())
			<< entity.data();
	}
}

[[nodiscard]] bool ReadText(QDataStream &stream, TextWithEntities &text) {
	auto count = quint32();
	stream >> text.text >> count;
	if (stream.status() != QDataStream::Ok || count > kMaxEntities) {
		return false;
	}
	text.entities.reserve(count);
	for (auto i = quint32(); i != count; ++i) {
		auto type = qint32();
		auto offset = qint32();
		auto length = qint32();
		auto data = QString();
		stream >> type >> offset >> length >> data;
		if (stream.status() != QDataStream::Ok) {
			return false;
		}
		const auto entity = EntityInText(
			EntityType(type),
			offset,
			length,
			data);
		if (type >= 0 && entity.validForText(text.text.size())) {
			text.entities.push_back(entity);
		}
	}
	return true;
}

[[nodiscard]] QByteArray SerializePhoto(not_null<PhotoData*> photo) {
	auto access = uint64();
	photo->mtpInput().match([&](const MTPDinputPhoto &data) {
		access = data.vaccess_hash().v;
	}, [](const auto &) {});
	auto dc = 0;
	const auto &large = photo->location(Data::PhotoSize::Large);
	if (const auto storage = std::get_if<StorageFileLocation>(
			&large.file().data)) {
		dc = storage->dcId();
	}
	auto result = QByteArray();
	auto stream = QDataStream(&result, QIODevice::WriteOnly);
	Prepared(stream)
		<< quint64(photo->id)
		<< quint64(access)
		<< photo->fileReference()
		<< qint32(photo->date())
		<< qint32(dc)
		<< quint8(photo->hasAttachedStickers() ? 1 : 0)
		<< photo->inlineThumbnailBytes();
	for (const auto size : {
			Data::PhotoSize::Small,
			Data::PhotoSize::Thumbnail,
			Data::PhotoSize::Large }) {
		const auto &location = photo->location(size);
		stream
			<< (location.valid() ? location.serialize() : QByteArray())
			<< qint32(photo->imageByteSize(size));
	}
	return result;
}

[[nodiscard]] PhotoData *DeserializePhoto(
		not_null<Main::Session*> session,
		const QByteArray &serialized) {
	auto stream = QDataStream(serialized);
	Prepared(stream);
	auto id = quint64();
	auto access = quint64();
	auto reference = QByteArray();
	auto date = qint32();
	auto dc = qint32();
	auto stickers = quint8();
	auto inlineThumbnail = QByteArray();
	stream >> id >> access >> reference >> date >> dc >> stickers;
	stream >> inlineThumbnail;
	auto images = std::array<ImageWithLocation, 3>();
	for (auto &image : images) {
		auto location = QByteArray();
		auto bytes = qint32();
		stream >> location >> bytes;
		if (!location.isEmpty()) {
			if (const auto parsed = ImageLocation::FromSerialized(location)) {
				image.location = *parsed;
			}
		}
		image.bytesCount = bytes;
	}
	if (stream.status() != QDataStream::Ok || !id) {
		return nullptr;
	}
	return session->data().photo(
		PhotoId(id),
		access,
		reference,
		date,
		dc,
		(stickers != 0),
		inlineThumbnail,
		images[0],
		images[1],
		images[2],
		ImageWithLocation(),
		ImageWithLocation(),
		crl::time(0)).get();
}

[[nodiscard]] QByteArray SerializeDocument(not_null<DocumentData*> document) {
	auto result = QByteArray();
	auto stream = QDataStream(&result, QIODevice::WriteOnly);
	Prepared(stream);
	Serialize::Document::writeToStream(stream, document);
	const auto seconds = document->hasDuration()
		? qint32(document->duration() / 1000)
		: qint32(0);
	if (const auto sticker = document->sticker()) {
		stream
			<< quint8(ExtraKind::Sticker)
			<< sticker->alt
			<< quint64(sticker->set.id)
			<< quint64(sticker->set.accessHash)
			<< quint8((sticker->setType == Data::StickersType::Masks)
				? 1
				: 0);
	} else if (const auto voice = document->voice()) {
		stream
			<< quint8(ExtraKind::Audio)
			<< quint8(1)
			<< seconds
			<< QString()
			<< QString()
			<< documentWaveformEncode5bit(voice->waveform);
	} else if (const auto song = document->song()) {
		stream
			<< quint8(ExtraKind::Audio)
			<< quint8(0)
			<< seconds
			<< song->title
			<< song->performer
			<< QByteArray();
	} else {
		stream << quint8(ExtraKind::None);
	}
	return result;
}

[[nodiscard]] DocumentData *DeserializeDocument(
		not_null<Main::Session*> session,
		const QByteArray &serialized,
		qint32 appVersion) {
	auto stream = QDataStream(serialized);
	Prepared(stream);
	const auto document = Serialize::Document::readFromStream(
		session,
		appVersion,
		stream);
	auto kind = quint8();
	stream >> kind;
	auto attributes = QVector<MTPDocumentAttribute>();
	if (kind == quint8(ExtraKind::Sticker)) {
		auto alt = QString();
		auto setId = quint64();
		auto setAccess = quint64();
		auto mask = quint8();
		stream >> alt >> setId >> setAccess >> mask;
		using Flag = MTPDdocumentAttributeSticker::Flag;
		attributes.push_back(MTP_documentAttributeSticker(
			MTP_flags(mask ? Flag::f_mask : Flag()),
			MTP_string(alt),
			(setId
				? MTP_inputStickerSetID(MTP_long(setId), MTP_long(setAccess))
				: MTP_inputStickerSetEmpty()),
			MTPMaskCoords()));
	} else if (kind == quint8(ExtraKind::Audio)) {
		auto voice = quint8();
		auto seconds = qint32();
		auto title = QString();
		auto performer = QString();
		auto waveform = QByteArray();
		stream >> voice >> seconds >> title >> performer >> waveform;
		using Flag = MTPDdocumentAttributeAudio::Flag;
		attributes.push_back(MTP_documentAttributeAudio(
			MTP_flags((voice ? Flag::f_voice : Flag())
				| (title.isEmpty() ? Flag() : Flag::f_title)
				| (performer.isEmpty() ? Flag() : Flag::f_performer)
				| (waveform.isEmpty() ? Flag() : Flag::f_waveform)),
			MTP_int(seconds),
			MTP_string(title),
			MTP_string(performer),
			MTP_bytes(waveform)));
	} else if (kind != quint8(ExtraKind::None)) {
		return nullptr;
	}
	if (!document || stream.status() != QDataStream::Ok) {
		return nullptr;
	}
	if (!attributes.isEmpty()) {
		document->setattributes(attributes);
	}
	return document;
}

void WriteContent(QDataStream &stream, not_null<const HistoryItem*> item) {
	const auto media = item->media();
	const auto photo = media ? media->photo() : nullptr;
	const auto document = media ? media->document() : nullptr;
	if (photo) {
		WriteText(stream, item->originalText());
		stream
			<< quint8(ContentKind::Photo)
			<< SerializePhoto(photo)
			<< quint8(media->hasSpoiler() ? 1 : 0);
	} else if (document) {
		WriteText(stream, item->originalText());
		stream
			<< quint8(ContentKind::Document)
			<< SerializeDocument(document)
			<< quint8(media->hasSpoiler() ? 1 : 0);
	} else if (!media || media->webpage()) {
		WriteText(stream, item->originalText());
		stream << quint8(ContentKind::Text);
	} else {
		auto options = HistoryView::ToPreviewOptions();
		options.hideSender = true;
		options.generateImages = false;
		options.ignoreGroup = true;
		WriteText(stream, item->toPreview(options).text);
		stream << quint8(ContentKind::Text);
	}
}

[[nodiscard]] std::optional<Content> ReadContent(
		QDataStream &stream,
		not_null<Main::Session*> session,
		qint32 appVersion) {
	auto result = Content();
	if (!ReadText(stream, result.text)) {
		return std::nullopt;
	}
	auto kind = quint8();
	stream >> kind;
	if (kind == quint8(ContentKind::Photo)
		|| kind == quint8(ContentKind::Document)) {
		auto serialized = QByteArray();
		auto spoiler = quint8();
		stream >> serialized >> spoiler;
		if (stream.status() != QDataStream::Ok) {
			return std::nullopt;
		}
		result.spoiler = (spoiler != 0);
		if (kind == quint8(ContentKind::Photo)) {
			result.photo = DeserializePhoto(session, serialized);
		} else {
			result.document = DeserializeDocument(
				session,
				serialized,
				appVersion);
		}
	} else if (kind != quint8(ContentKind::Text)) {
		return std::nullopt;
	}
	if (stream.status() != QDataStream::Ok) {
		return std::nullopt;
	}
	return result;
}

[[nodiscard]] not_null<HistoryItem*> MakeItem(
		not_null<History*> history,
		HistoryItemCommonFields &&fields,
		const Content &content) {
	fields.mediaSpoiler = content.spoiler;
	if (const auto photo = content.photo) {
		return history->makeMessage(
			std::move(fields),
			not_null<PhotoData*>(photo),
			content.text);
	} else if (const auto document = content.document) {
		return history->makeMessage(
			std::move(fields),
			not_null<DocumentData*>(document),
			content.text);
	}
	return history->makeMessage(
		std::move(fields),
		content.text,
		MTP_messageMediaEmpty());
}

[[nodiscard]] MessageFlags SnapshotFlags(not_null<const HistoryItem*> item) {
	auto result = MessageFlags(MessageFlag::FakeHistoryItem);
	if (item->out()) {
		result |= MessageFlag::Outgoing;
	}
	if (item->isPost()) {
		result |= MessageFlag::Post;
	}
	if (item->from() != item->history()->peer) {
		result |= MessageFlag::HasFromId;
	}
	return result;
}

[[nodiscard]] QByteArray SerializeDeleted(not_null<const HistoryItem*> item) {
	const auto history = item->history();
	const auto from = item->from();
	const auto reply = item->replyTo();
	const auto author = item->Get<HistoryMessageSigned>();
	const auto via = item->viaBot();
	auto flags = quint32();
	if (item->out()) {
		flags |= kOutgoing;
	}
	if (item->isPost()) {
		flags |= kPost;
	}
	if (from != history->peer) {
		flags |= kHasFrom;
	}
	auto peer = QByteArray();
	if (from != history->peer && !from->isSelf()) {
		auto buffer = QDataStream(&peer, QIODevice::WriteOnly);
		Serialize::writePeer(Prepared(buffer), from);
	}
	auto result = QByteArray();
	auto stream = QDataStream(&result, QIODevice::WriteOnly);
	Prepared(stream)
		<< quint32(flags)
		<< SerializePeerId(from->id)
		<< qint32(item->date())
		<< SerializePeerId(reply.messageId.peer)
		<< qint64(reply.messageId.msg.bare)
		<< qint64(reply.topicRootId.bare)
		<< SerializePeerId(reply.monoforumPeerId)
		<< qint32(reply.quoteOffset);
	WriteText(stream, reply.quote);
	stream
		<< (author ? author->author : QString())
		<< quint64(item->groupId().raw())
		<< quint64(via ? peerToUser(via->id).bare : 0)
		<< peer;
	WriteContent(stream, item);
	if (const auto source = RecoveredFrom(item)) {
		stream
			<< kRecoveredTag
			<< SerializePeerId(source->peer)
			<< qint64(source->msgId.bare)
			<< source->name;
	}
	if (const auto expires = item->ttlDestroyAt()) {
		stream << kExpiresTag << qint32(expires);
	}
	return result;
}

[[nodiscard]] TimeId ExpiresAt(const Entry &entry) {
	constexpr auto kSize = int(sizeof(quint32) + sizeof(qint32));
	const auto &blob = entry.blob;
	if (!entry.expiring || blob.size() < kSize) {
		return 0;
	}
	auto stream = QDataStream(blob.mid(blob.size() - kSize));
	Prepared(stream);
	auto tag = quint32();
	auto expires = qint32();
	stream >> tag >> expires;
	return (stream.status() == QDataStream::Ok && tag == kExpiresTag)
		? TimeId(expires)
		: TimeId(0);
}

[[nodiscard]] std::optional<RecoveredSource> ReadRecovered(
		QDataStream &stream) {
	if (stream.atEnd()) {
		return std::nullopt;
	}
	auto tag = quint32();
	stream >> tag;
	if (stream.status() != QDataStream::Ok || tag != kRecoveredTag) {
		return std::nullopt;
	}
	auto peer = quint64();
	auto msg = qint64();
	auto name = QString();
	stream >> peer >> msg >> name;
	if (stream.status() != QDataStream::Ok) {
		return std::nullopt;
	}
	return RecoveredSource{
		.peer = DeserializePeerId(peer),
		.msgId = MsgId(msg),
		.name = name,
	};
}

[[nodiscard]] HistoryItem *DeserializeDeleted(
		not_null<History*> history,
		MsgId id,
		const QByteArray &blob,
		qint32 appVersion) {
	const auto session = &history->session();
	auto stream = QDataStream(blob);
	Prepared(stream);
	auto flags = quint32();
	auto from = quint64();
	auto date = qint32();
	auto replyPeer = quint64();
	auto replyId = qint64();
	auto topicRootId = qint64();
	auto monoforumPeer = quint64();
	auto quoteOffset = qint32();
	auto quote = TextWithEntities();
	stream
		>> flags
		>> from
		>> date
		>> replyPeer
		>> replyId
		>> topicRootId
		>> monoforumPeer
		>> quoteOffset;
	if (!ReadText(stream, quote)) {
		return nullptr;
	}
	auto author = QString();
	auto grouped = quint64();
	auto via = quint64();
	auto peer = QByteArray();
	stream >> author >> grouped >> via >> peer;
	if (stream.status() != QDataStream::Ok) {
		return nullptr;
	}
	const auto fromId = DeserializePeerId(from);
	if (!peer.isEmpty() && fromId && !session->data().peerLoaded(fromId)) {
		auto buffer = QDataStream(peer);
		Serialize::readPeer(session, appVersion, Prepared(buffer));
	}
	const auto content = ReadContent(stream, session, appVersion);
	if (!content) {
		return nullptr;
	}
	const auto recovered = ReadRecovered(stream);
	auto replyTo = FullReplyTo{
		.messageId = FullMsgId(DeserializePeerId(replyPeer), MsgId(replyId)),
		.quote = std::move(quote),
		.topicRootId = MsgId(topicRootId),
		.monoforumPeerId = DeserializePeerId(monoforumPeer),
		.quoteOffset = quoteOffset,
	};
	if (replyTo.topicRootId == Data::ForumTopic::kGeneralId
		&& !replyTo.messageId) {
		replyTo.topicRootId = 0;
	}
	auto messageFlags = MessageFlags();
	if (flags & kOutgoing) {
		messageFlags |= MessageFlag::Outgoing;
	}
	if (flags & kPost) {
		messageFlags |= MessageFlag::Post;
	}
	if ((flags & kHasFrom) && fromId) {
		messageFlags |= MessageFlag::HasFromId;
	}
	if (replyTo.messageId || replyTo.topicRootId) {
		messageFlags |= MessageFlag::HasReplyInfo;
	}
	if (!author.isEmpty()) {
		messageFlags |= MessageFlag::HasPostAuthor;
	}
	const auto result = MakeItem(history, {
		.id = id,
		.flags = messageFlags,
		.from = fromId,
		.replyTo = std::move(replyTo),
		.date = date,
		.viaBotId = UserId(via),
		.postAuthor = author,
		.groupedId = grouped,
	}, *content);
	if (recovered) {
		SetRecoveredFrom(result, *recovered);
	}
	return result;
}

[[nodiscard]] QByteArray SerializeEdits(const KeptEditRecord &record) {
	auto result = QByteArray();
	auto stream = QDataStream(&result, QIODevice::WriteOnly);
	Prepared(stream)
		<< qint32(record.since)
		<< quint8(record.original ? 1 : 0)
		<< quint32(record.versions.size());
	for (const auto &version : record.versions) {
		stream
			<< qint32(version.date)
			<< quint8(version.original ? 1 : 0);
		WriteContent(stream, version.item);
	}
	return result;
}

[[nodiscard]] std::optional<KeptEditRecord> DeserializeEdits(
		not_null<const HistoryItem*> item,
		const QByteArray &blob,
		qint32 appVersion) {
	const auto history = item->history();
	const auto session = &history->session();
	auto stream = QDataStream(blob);
	Prepared(stream);
	auto since = qint32();
	auto original = quint8();
	auto count = quint32();
	stream >> since >> original >> count;
	if (stream.status() != QDataStream::Ok || count > kMaxVersions) {
		return std::nullopt;
	}
	auto result = KeptEditRecord{
		.since = since,
		.original = (original != 0),
	};
	auto parsed = std::vector<std::tuple<TimeId, bool, Content>>();
	parsed.reserve(count);
	for (auto i = quint32(); i != count; ++i) {
		auto date = qint32();
		auto first = quint8();
		stream >> date >> first;
		auto content = ReadContent(stream, session, appVersion);
		if (!content) {
			return std::nullopt;
		}
		parsed.emplace_back(date, (first != 0), std::move(*content));
	}
	if (parsed.empty()) {
		return std::nullopt;
	}
	const auto from = item->from()->id;
	result.versions.reserve(parsed.size());
	for (const auto &[date, first, content] : parsed) {
		const auto snapshot = MakeItem(history, {
			.id = history->nextNonHistoryEntryId(),
			.flags = SnapshotFlags(item),
			.from = from,
			.date = date,
		}, content);
		result.versions.push_back({
			.item = snapshot,
			.date = date,
			.original = first,
		});
	}
	return result;
}

[[nodiscard]] bool WriteEncryptedFile(
		const QString &source,
		QByteArray bytes,
		const QString &path,
		const MTP::AuthKeyPtr &key) {
	auto input = std::unique_ptr<QIODevice>();
	if (!source.isEmpty()) {
		input = std::make_unique<QFile>(source);
	} else {
		input = std::make_unique<QBuffer>(&bytes);
	}
	if (!input->open(QIODevice::ReadOnly)) {
		return false;
	}
	QDir().mkpath(QFileInfo(path).absolutePath());
	auto output = QFile(path);
	if (!output.open(QIODevice::WriteOnly)) {
		return false;
	}
	auto stream = QDataStream(&output);
	Prepared(stream) << kFileMagic << kFileVersion;
	while (stream.status() == QDataStream::Ok) {
		const auto chunk = input->read(kChunkSize);
		if (chunk.isEmpty()) {
			break;
		}
		auto data = EncryptedDescriptor(chunk.size());
		data.stream.writeRawData(chunk.constData(), chunk.size());
		stream << PrepareEncrypted(data, key);
	}
	const auto ok = (stream.status() == QDataStream::Ok)
		&& input->atEnd()
		&& output.flush();
	output.close();
	if (!ok) {
		QFile::remove(path);
	}
	return ok;
}

[[nodiscard]] bool DecryptFile(
		const QString &from,
		QIODevice &output,
		const MTP::AuthKeyPtr &key) {
	auto input = QFile(from);
	if (!input.open(QIODevice::ReadOnly)) {
		return false;
	}
	auto stream = QDataStream(&input);
	Prepared(stream);
	auto magic = quint32();
	auto version = qint32();
	stream >> magic >> version;
	if (stream.status() != QDataStream::Ok
		|| magic != kFileMagic
		|| version != kFileVersion) {
		return false;
	}
	const auto skip = int(sizeof(uint32));
	while (!stream.atEnd()) {
		auto encrypted = QByteArray();
		stream >> encrypted;
		auto data = EncryptedDescriptor();
		if (stream.status() != QDataStream::Ok
			|| !DecryptLocal(data, encrypted, key)
			|| data.data.size() < skip) {
			return false;
		}
		const auto size = data.data.size() - skip;
		if (output.write(data.data.constData() + skip, size) != size) {
			return false;
		}
	}
	return true;
}

[[nodiscard]] QByteArray DecryptBytes(
		const QString &from,
		const MTP::AuthKeyPtr &key) {
	auto result = QByteArray();
	auto buffer = QBuffer(&result);
	buffer.open(QIODevice::WriteOnly);
	return DecryptFile(from, buffer, key) ? result : QByteArray();
}

[[nodiscard]] bool DecryptToFile(
		const QString &from,
		const QString &to,
		const MTP::AuthKeyPtr &key) {
	QDir().mkpath(QFileInfo(to).absolutePath());
	auto output = QFile(to);
	if (!output.open(QIODevice::WriteOnly)) {
		return false;
	}
	const auto ok = DecryptFile(from, output, key) && output.flush();
	output.close();
	if (!ok) {
		QFile::remove(to);
	}
	return ok;
}

[[nodiscard]] QString JournalPath(const QString &folder) {
	return folder + u"journal"_q;
}

[[nodiscard]] int64 Weight(const Entry &entry) {
	return entry.blob.size() + entry.mediaSize;
}

[[nodiscard]] int64 Footprint(const Entry &entry) {
	return kOverhead
		+ entry.blob.size()
		+ entry.media.size() * int64(sizeof(QChar));
}

void WriteKey(QDataStream &stream, Op op, EntryKind kind, FullMsgId id) {
	stream
		<< quint8(op)
		<< quint8(kind)
		<< SerializePeerId(id.peer)
		<< qint64(id.msg.bare);
}

void WritePut(
		QDataStream &stream,
		EntryKind kind,
		FullMsgId id,
		const Entry &entry) {
	WriteKey(stream, Op::Put, kind, id);
	stream
		<< qint32(entry.stamp)
		<< quint8((entry.own ? 1 : 0)
			| (entry.withChat ? 2 : 0)
			| (entry.inferred ? 4 : 0)
			| (entry.expiring ? 8 : 0))
		<< qint32(entry.appVersion)
		<< entry.blob
		<< entry.media
		<< qint64(entry.mediaSize);
}

class Store;

class Writer final {
public:
	Writer(base::weak_ptr<Store> store, QString folder, uint64 owner);

	void append(
		QByteArray ops,
		std::vector<QString> drop,
		const MTP::AuthKeyPtr &key);
	void compact(
		std::vector<Stored> entries,
		std::vector<QString> drop,
		const MTP::AuthKeyPtr &key);
	void clear();

private:
	void fail();

	const base::weak_ptr<Store> _store;
	const QString _folder;
	const uint64 _owner = 0;
	bool _broken = false;

};

class Store final : public base::has_weak_ptr {
public:
	explicit Store(not_null<Main::Session*> session);
	~Store();

	[[nodiscard]] static Store *Find(not_null<Main::Session*> session);

	void storeDeleted(
		not_null<HistoryItem*> item,
		bool own,
		bool withChat,
		bool inferred);
	void markDeletedWithChat(FullMsgId id);
	void forgetDeleted(FullMsgId id);
	void forgetDeletedBelow(PeerId peer, MsgId till);
	[[nodiscard]] std::vector<KeptDeletedRestored> restoreDeleted(
		not_null<History*> history,
		bool own);

	void storeEdits(
		not_null<const HistoryItem*> item,
		const KeptEditRecord &record);
	void forgetEdits(FullMsgId id);
	[[nodiscard]] std::optional<KeptEditRecord> restoreEdits(
		not_null<const HistoryItem*> item);

	void storeThread(FullMsgId id, QByteArray blob);
	void forgetThread(FullMsgId id);
	void forgetPeer(PeerId peer);
	[[nodiscard]] std::vector<KeptThreadRecord> threads();

	[[nodiscard]] rpl::producer<int64> sizeValue() const;
	void clear();
	void writeFailed();

private:
	[[nodiscard]] static base::flat_map<
		not_null<Main::Session*>,
		not_null<Store*>> &Registry();

	[[nodiscard]] QString folder() const;
	[[nodiscard]] QString mediaFolder() const;
	[[nodiscard]] QString tempFolder() const;
	[[nodiscard]] Entries &list(EntryKind kind);
	[[nodiscard]] bool ensureLoaded();
	void read();
	[[nodiscard]] bool readJournal(const MTP::AuthKeyPtr &key);
	[[nodiscard]] bool readLegacy(const MTP::AuthKeyPtr &key);
	[[nodiscard]] bool apply(QDataStream &stream);
	void tally(const Entry &entry, int sign);
	void set(EntryKind kind, FullMsgId id, Entry entry);
	void put(EntryKind kind, FullMsgId id, Entry entry);
	Entries::iterator erase(EntryKind kind, Entries::iterator i);
	void write();
	void compact(const MTP::AuthKeyPtr &key);
	void flush();
	void changed();
	void prune();
	void collectGarbage();
	void copyMedia(FullMsgId id, not_null<HistoryItem*> item);
	void copyMediaFrom(FullMsgId id, QString source, QByteArray bytes);
	void mediaCopied(FullMsgId id, const QString &name, int64 size);
	void restoreMedia(const Entry &entry, not_null<HistoryItem*> item);

	const not_null<Main::Session*> _session;
	Entries _deleted;
	Entries _edits;
	Entries _threads;
	base::flat_set<PeerId> _restored;
	QByteArray _pending;
	std::vector<QString> _drop;
	int64 _bytes = 0;
	int64 _live = 0;
	int64 _journal = 0;
	rpl::variable<int64> _size = 0;
	base::Timer _writeTimer;
	base::Timer _pruneTimer;
	crl::object_on_queue<Writer> _writer;
	bool _loaded = false;
	bool _closing = false;
	bool _compact = false;
	rpl::lifetime _lifetime;

};

Store::Store(not_null<Main::Session*> session)
: _session(session)
, _writeTimer([=] { write(); })
, _pruneTimer([=] { prune(); })
, _writer(base::make_weak(this), folder(), session->uniqueId()) {
	Registry().emplace(session, this);
	QDir(tempFolder()).removeRecursively();

	rpl::merge(
		KeepDeletedPersistValue(),
		EditHistoryPersistValue()
	) | rpl::filter(
		rpl::mappers::_1
	) | rpl::on_next([=](bool) {
		ensureLoaded();
	}, _lifetime);

	SavedHistoryPeriodValue(
	) | rpl::skip(1) | rpl::on_next([=](const QString &) {
		if (_loaded) {
			prune();
		}
	}, _lifetime);

	session->data().sessionDataAboutToBeCleared(
	) | rpl::on_next([=] {
		_closing = true;
		flush();
	}, _lifetime);

	_pruneTimer.callEach(kPruneDelay);
}

Store::~Store() {
	flush();
	QDir(tempFolder()).removeRecursively();
	Registry().remove(_session);
}

base::flat_map<
		not_null<Main::Session*>,
		not_null<Store*>> &Store::Registry() {
	static auto result = base::flat_map<
		not_null<Main::Session*>,
		not_null<Store*>>();
	return result;
}

Store *Store::Find(not_null<Main::Session*> session) {
	const auto &registry = Registry();
	const auto i = registry.find(session);
	return (i != end(registry)) ? i->second.get() : nullptr;
}

QString Store::folder() const {
	const auto support = _session->local().supportModePath();
	return QFileInfo(support).absolutePath() + u"/tele_kept/"_q;
}

QString Store::mediaFolder() const {
	return folder() + u"media/"_q;
}

QString Store::tempFolder() const {
	return _session->local().tempDirectory() + u"tele_kept/"_q;
}

Entries &Store::list(EntryKind kind) {
	return (kind == EntryKind::Deleted)
		? _deleted
		: (kind == EntryKind::Edits)
		? _edits
		: _threads;
}

bool Store::ensureLoaded() {
	if (!_loaded && (KeepDeletedPersist() || EditHistoryPersist())) {
		_loaded = true;
		read();
		prune();
		collectGarbage();
	}
	return _loaded;
}

void Store::read() {
	const auto key = _session->local().peekLegacyLocalKey();
	if (!key) {
		return;
	}
	if (!readJournal(key) && readLegacy(key)) {
		_compact = true;
	}
	_size = _bytes;
	if (_compact) {
		_writeTimer.callOnce(kWriteDelay);
	}
}

bool Store::readJournal(const MTP::AuthKeyPtr &key) {
	auto file = QFile(JournalPath(folder()));
	if (!file.open(QIODevice::ReadOnly)) {
		return false;
	}
	auto stream = QDataStream(&file);
	Prepared(stream);
	auto magic = quint32();
	auto version = qint32();
	stream >> magic >> version;
	if (stream.status() != QDataStream::Ok
		|| magic != kMagic
		|| version != kVersion) {
		_compact = true;
		return false;
	}
	while (!stream.atEnd()) {
		auto encrypted = QByteArray();
		stream >> encrypted;
		auto data = EncryptedDescriptor();
		if (stream.status() != QDataStream::Ok
			|| !DecryptLocal(data, encrypted, key)
			|| !apply(data.stream)) {
			_compact = true;
			break;
		}
	}
	_journal = file.size();
	return true;
}

bool Store::readLegacy(const MTP::AuthKeyPtr &key) {
	auto file = FileReadDescriptor();
	if (!ReadEncryptedFile(file, u"index"_q, folder(), key)) {
		return false;
	}
	auto magic = quint32();
	auto version = qint32();
	auto owner = quint64();
	auto appVersion = qint32();
	auto count = quint32();
	file.stream >> magic >> version >> owner >> appVersion >> count;
	if (file.stream.status() != QDataStream::Ok
		|| magic != kMagic
		|| version != kLegacyVersion
		|| owner != _session->uniqueId()
		|| count > kMaxEntries) {
		return false;
	}
	for (auto i = quint32(); i != count; ++i) {
		auto kind = quint8();
		auto peer = quint64();
		auto msg = qint64();
		auto entry = Entry();
		auto stamp = qint32();
		auto own = quint8();
		auto mediaSize = qint64();
		file.stream
			>> kind
			>> peer
			>> msg
			>> stamp
			>> own
			>> entry.blob
			>> entry.media
			>> mediaSize;
		if (file.stream.status() != QDataStream::Ok) {
			break;
		}
		entry.stamp = stamp;
		entry.own = (own & 1) != 0;
		entry.withChat = (own & 2) != 0;
		entry.mediaSize = mediaSize;
		entry.appVersion = appVersion;
		const auto id = FullMsgId(DeserializePeerId(peer), MsgId(msg));
		if (!id.peer || !id.msg) {
			continue;
		} else if (kind == quint8(EntryKind::Deleted)
			|| kind == quint8(EntryKind::Edits)) {
			set(EntryKind(kind), id, std::move(entry));
		}
	}
	return true;
}

bool Store::apply(QDataStream &stream) {
	auto owner = quint64();
	stream >> owner;
	if (stream.status() != QDataStream::Ok
		|| owner != _session->uniqueId()) {
		return false;
	}
	while (!stream.atEnd()) {
		auto op = quint8();
		auto kind = quint8();
		auto peer = quint64();
		auto msg = qint64();
		stream >> op >> kind >> peer >> msg;
		if (stream.status() != QDataStream::Ok
			|| (kind != quint8(EntryKind::Deleted)
				&& kind != quint8(EntryKind::Edits)
				&& kind != quint8(EntryKind::Thread))) {
			return false;
		}
		const auto id = FullMsgId(DeserializePeerId(peer), MsgId(msg));
		auto &entries = list(EntryKind(kind));
		if (op == quint8(Op::Put)) {
			auto entry = Entry();
			auto stamp = qint32();
			auto own = quint8();
			auto appVersion = qint32();
			auto mediaSize = qint64();
			stream
				>> stamp
				>> own
				>> appVersion
				>> entry.blob
				>> entry.media
				>> mediaSize;
			if (stream.status() != QDataStream::Ok) {
				return false;
			}
			entry.stamp = stamp;
			entry.own = (own & 1) != 0;
			entry.withChat = (own & 2) != 0;
			entry.inferred = (own & 4) != 0;
			entry.expiring = (own & 8) != 0;
			entry.appVersion = appVersion;
			entry.mediaSize = mediaSize;
			if (id.peer
				&& (id.msg || kind == quint8(EntryKind::Thread))) {
				set(EntryKind(kind), id, std::move(entry));
			}
		} else if (op == quint8(Op::Remove)) {
			const auto i = entries.find(id);
			if (i != end(entries)) {
				tally(i->second, -1);
				entries.erase(i);
			}
		} else if (op == quint8(Op::Media)) {
			auto media = QString();
			auto mediaSize = qint64();
			stream >> media >> mediaSize;
			if (stream.status() != QDataStream::Ok) {
				return false;
			}
			const auto i = entries.find(id);
			if (i != end(entries)) {
				tally(i->second, -1);
				i->second.media = media;
				i->second.mediaSize = mediaSize;
				tally(i->second, 1);
			}
		} else {
			return false;
		}
	}
	return true;
}

void Store::tally(const Entry &entry, int sign) {
	_bytes += sign * Weight(entry);
	_live += sign * Footprint(entry);
}

void Store::set(EntryKind kind, FullMsgId id, Entry entry) {
	auto &entries = list(kind);
	const auto [i, inserted] = entries.try_emplace(id);
	if (!inserted) {
		tally(i->second, -1);
	}
	i->second = std::move(entry);
	tally(i->second, 1);
}

void Store::put(EntryKind kind, FullMsgId id, Entry entry) {
	auto stream = QDataStream(
		&_pending,
		QIODevice::WriteOnly | QIODevice::Append);
	WritePut(Prepared(stream), kind, id, entry);
	set(kind, id, std::move(entry));
}

Entries::iterator Store::erase(EntryKind kind, Entries::iterator i) {
	auto stream = QDataStream(
		&_pending,
		QIODevice::WriteOnly | QIODevice::Append);
	WriteKey(Prepared(stream), Op::Remove, kind, i->first);
	if (!i->second.media.isEmpty()) {
		_drop.push_back(mediaFolder() + i->second.media);
	}
	tally(i->second, -1);
	return list(kind).erase(i);
}

void Store::write() {
	_writeTimer.cancel();
	const auto key = _session->local().peekLegacyLocalKey();
	if (!_loaded || !key) {
		return;
	} else if (_compact || _journal > 2 * _live + kCompactSlack) {
		compact(key);
		return;
	} else if (_pending.isEmpty() && _drop.empty()) {
		return;
	}
	_journal += kOverhead + _pending.size();
	_writer.with([
		ops = base::take(_pending),
		drop = base::take(_drop),
		key
	](Writer &writer) mutable {
		writer.append(std::move(ops), std::move(drop), key);
	});
}

void Store::compact(const MTP::AuthKeyPtr &key) {
	auto entries = std::vector<Stored>();
	entries.reserve(_deleted.size() + _edits.size() + _threads.size());
	for (const auto kind : kAllKinds) {
		for (const auto &[id, entry] : list(kind)) {
			entries.push_back({ kind, id, entry });
		}
	}
	_compact = false;
	_journal = _live;
	_pending = QByteArray();
	_writer.with([
		entries = std::move(entries),
		drop = base::take(_drop),
		key
	](Writer &writer) mutable {
		writer.compact(std::move(entries), std::move(drop), key);
	});
}

void Store::flush() {
	if (_writeTimer.isActive() || _compact) {
		write();
	}
	_writer.with_sync([](Writer &) {
	});
}

void Store::changed() {
	if (_bytes > kSizeLimit) {
		prune();
	}
	_size = _bytes;
	if (!_writeTimer.isActive()) {
		_writeTimer.callOnce(kWriteDelay);
	}
}

void Store::prune() {
	if (!_loaded) {
		return;
	}
	auto removed = false;
	const auto now = base::unixtime::now();
	for (auto i = begin(_deleted); i != end(_deleted);) {
		const auto expires = ExpiresAt(i->second);
		if (expires && expires <= now) {
			i = erase(EntryKind::Deleted, i);
			removed = true;
		} else {
			++i;
		}
	}
	if (const auto retention = Retention()) {
		for (const auto kind : kAllKinds) {
			auto &entries = list(kind);
			for (auto i = begin(entries); i != end(entries);) {
				if (i->second.stamp + retention < now) {
					i = erase(kind, i);
					removed = true;
				} else {
					++i;
				}
			}
		}
	}
	if (_bytes > kSizeLimit) {
		auto order = std::vector<std::tuple<TimeId, EntryKind, FullMsgId>>();
		order.reserve(_deleted.size() + _edits.size() + _threads.size());
		for (const auto kind : kAllKinds) {
			for (const auto &[id, entry] : list(kind)) {
				order.emplace_back(entry.stamp, kind, id);
			}
		}
		ranges::sort(order, ranges::less(), [](const auto &value) {
			return std::get<0>(value);
		});
		for (const auto &[stamp, kind, id] : order) {
			if (_bytes <= kPruneTarget) {
				break;
			}
			erase(kind, list(kind).find(id));
			removed = true;
		}
	}
	_size = _bytes;
	if (removed && !_writeTimer.isActive()) {
		_writeTimer.callOnce(kWriteDelay);
	}
}

void Store::collectGarbage() {
	auto used = base::flat_set<QString>();
	for (const auto entries : { &_deleted, &_edits }) {
		for (const auto &[id, entry] : *entries) {
			if (!entry.media.isEmpty()) {
				used.emplace(entry.media);
			}
		}
	}
	crl::async([path = mediaFolder(), used = std::move(used)] {
		const auto names = QDir(path).entryList(QDir::Files);
		for (const auto &name : names) {
			if (!used.contains(name)) {
				QFile::remove(path + name);
			}
		}
	});
}

void Store::storeDeleted(
		not_null<HistoryItem*> item,
		bool own,
		bool withChat,
		bool inferred) {
	if (!KeepDeletedPersist() || !ensureLoaded()) {
		return;
	}
	const auto id = item->fullId();
	if (const auto i = _deleted.find(id); i != end(_deleted)) {
		if (i->second.inferred && !inferred) {
			auto entry = i->second;
			entry.inferred = false;
			put(EntryKind::Deleted, id, std::move(entry));
			changed();
		}
		return;
	}
	put(EntryKind::Deleted, id, Entry{
		.stamp = base::unixtime::now(),
		.blob = SerializeDeleted(item),
		.own = own,
		.withChat = withChat,
		.expiring = (item->ttlDestroyAt() != 0),
		.inferred = inferred,
	});
	copyMedia(id, item);
	changed();
}

void Store::markDeletedWithChat(FullMsgId id) {
	if (!KeepDeletedPersist() || !ensureLoaded()) {
		return;
	}
	const auto i = _deleted.find(id);
	if (i == end(_deleted) || i->second.withChat) {
		return;
	}
	auto entry = i->second;
	entry.withChat = true;
	put(EntryKind::Deleted, id, std::move(entry));
	changed();
}

void Store::forgetDeleted(FullMsgId id) {
	if (_closing || !_loaded) {
		return;
	}
	const auto i = _deleted.find(id);
	if (i == end(_deleted)) {
		return;
	}
	erase(EntryKind::Deleted, i);
	changed();
}

void Store::forgetDeletedBelow(PeerId peer, MsgId till) {
	if (_closing || !ensureLoaded()) {
		return;
	}
	auto removed = false;
	auto i = _deleted.lower_bound(FullMsgId(peer, MsgId()));
	while (i != end(_deleted) && i->first.peer == peer && i->first.msg < till) {
		i = erase(EntryKind::Deleted, i);
		removed = true;
	}
	if (removed) {
		changed();
	}
}

void Store::copyMedia(FullMsgId id, not_null<HistoryItem*> item) {
	const auto media = item->media();
	if (!media) {
		return;
	}
	const auto weak = base::make_weak(this);
	const auto fromCache = [=](Storage::Cache::Key key) {
		_session->data().cache().get(key, [=](QByteArray &&bytes) {
			if (bytes.isEmpty()) {
				return;
			}
			crl::on_main(weak, [=, bytes = std::move(bytes)]() mutable {
				copyMediaFrom(id, QString(), std::move(bytes));
			});
		});
	};
	if (const auto photo = media->photo()) {
		const auto &large = photo->location(Data::PhotoSize::Large);
		if (const auto key = large.file().cacheKey()) {
			fromCache(key);
		}
	} else if (const auto document = media->document()) {
		if (document->size > kSizeLimit) {
			return;
		}
		const auto path = document->filepath(true);
		if (!path.isEmpty()) {
			copyMediaFrom(id, path, QByteArray());
		} else if (document->loadedInMediaCache()) {
			if (const auto key = document->cacheKey()) {
				fromCache(key);
			}
		}
	}
}

void Store::copyMediaFrom(FullMsgId id, QString source, QByteArray bytes) {
	const auto key = _session->local().peekLegacyLocalKey();
	if (!key || !_deleted.contains(id)) {
		return;
	}
	const auto name = RandomHex();
	const auto path = mediaFolder() + name;
	const auto weak = base::make_weak(this);
	crl::async([=, bytes = std::move(bytes)]() mutable {
		const auto ok = WriteEncryptedFile(source, std::move(bytes), path, key);
		const auto size = ok ? QFileInfo(path).size() : int64();
		crl::on_main([=] {
			if (const auto strong = weak.get()) {
				if (ok) {
					strong->mediaCopied(id, name, size);
				}
			} else if (ok) {
				QFile::remove(path);
			}
		});
	});
}

void Store::mediaCopied(FullMsgId id, const QString &name, int64 size) {
	const auto i = _deleted.find(id);
	if (_closing || i == end(_deleted) || !i->second.media.isEmpty()) {
		QFile::remove(mediaFolder() + name);
		return;
	}
	tally(i->second, -1);
	i->second.media = name;
	i->second.mediaSize = size;
	tally(i->second, 1);
	auto stream = QDataStream(
		&_pending,
		QIODevice::WriteOnly | QIODevice::Append);
	WriteKey(Prepared(stream), Op::Media, EntryKind::Deleted, id);
	stream << name << qint64(size);
	changed();
}

void Store::restoreMedia(const Entry &entry, not_null<HistoryItem*> item) {
	const auto media = item->media();
	const auto key = _session->local().peekLegacyLocalKey();
	if (entry.media.isEmpty() || !media || !key) {
		return;
	}
	const auto path = mediaFolder() + entry.media;
	if (const auto photo = media->photo()) {
		const auto &large = photo->location(Data::PhotoSize::Large);
		const auto cacheKey = large.file().cacheKey();
		auto bytes = cacheKey ? DecryptBytes(path, key) : QByteArray();
		if (!bytes.isEmpty()) {
			_session->data().cache().putIfEmpty(
				cacheKey,
				Storage::Cache::Database::TaggedValue(
					std::move(bytes),
					Data::kImageCacheTag));
		}
		return;
	}
	const auto document = media->document();
	if (!document || !document->filepath(true).isEmpty()) {
		return;
	}
	const auto cacheKey = document->cacheKey();
	if (cacheKey && entry.mediaSize <= Storage::kMaxFileInMemory) {
		auto bytes = DecryptBytes(path, key);
		if (!bytes.isEmpty()) {
			_session->data().cache().putIfEmpty(
				cacheKey,
				Storage::Cache::Database::TaggedValue(
					std::move(bytes),
					document->cacheTag()));
			document->setLoadedInMediaCache(true);
		}
		return;
	}
	const auto name = document->filename().isEmpty()
		? entry.media
		: document->filename();
	const auto to = tempFolder() + entry.media + '/' + name;
	const auto weak = base::make_weak(this);
	const auto raw = document;
	crl::async([=] {
		const auto ok = DecryptToFile(path, to, key);
		crl::on_main(weak, [=] {
			if (ok && raw->filepath(true).isEmpty()) {
				raw->setLocation(Core::FileLocation(to));
				_session->data().requestDocumentViewRepaint(raw);
			}
		});
	});
}

std::vector<KeptDeletedRestored> Store::restoreDeleted(
		not_null<History*> history,
		bool own) {
	if (!KeepDeletedPersist() || !ensureLoaded()) {
		return {};
	}
	const auto peer = history->peer->id;
	if (!_restored.emplace(peer).second) {
		return {};
	}
	auto &owner = history->owner();
	auto result = std::vector<KeptDeletedRestored>();
	auto broken = std::vector<FullMsgId>();
	const auto now = base::unixtime::now();
	const auto channel = history->peer->asChannel();
	const auto cleared = channel ? channel->availableMinId() : MsgId();
	for (auto i = _deleted.lower_bound(FullMsgId(peer, MsgId()))
		; i != end(_deleted) && i->first.peer == peer
		; ++i) {
		const auto &[id, entry] = *i;
		const auto expires = ExpiresAt(entry);
		if ((expires && expires <= now) || id.msg < cleared) {
			broken.push_back(id);
			continue;
		} else if ((entry.own && !own) || owner.message(id)) {
			continue;
		}
		const auto item = DeserializeDeleted(
			history,
			id.msg,
			entry.blob,
			entry.appVersion);
		if (!item) {
			broken.push_back(id);
			continue;
		}
		restoreMedia(entry, item);
		result.push_back({
			.item = item,
			.withChat = entry.withChat,
			.expires = expires,
			.inferred = entry.inferred,
		});
	}
	for (const auto &id : broken) {
		erase(EntryKind::Deleted, _deleted.find(id));
	}
	if (!broken.empty()) {
		changed();
	}
	return result;
}

void Store::storeEdits(
		not_null<const HistoryItem*> item,
		const KeptEditRecord &record) {
	if (!EditHistoryPersist()
		|| !item->isRegular()
		|| !ensureLoaded()) {
		return;
	}
	const auto id = item->fullId();
	if (record.versions.empty()) {
		forgetEdits(id);
		return;
	}
	put(EntryKind::Edits, id, Entry{
		.stamp = base::unixtime::now(),
		.blob = SerializeEdits(record),
	});
	changed();
}

void Store::forgetEdits(FullMsgId id) {
	if (_closing || !_loaded) {
		return;
	}
	const auto i = _edits.find(id);
	if (i != end(_edits)) {
		erase(EntryKind::Edits, i);
		changed();
	}
}

std::optional<KeptEditRecord> Store::restoreEdits(
		not_null<const HistoryItem*> item) {
	if (!EditHistoryPersist()
		|| !item->isRegular()
		|| !ensureLoaded()) {
		return std::nullopt;
	}
	const auto i = _edits.find(item->fullId());
	if (i == end(_edits)) {
		return std::nullopt;
	}
	auto result = DeserializeEdits(
		item,
		i->second.blob,
		i->second.appVersion);
	if (!result) {
		erase(EntryKind::Edits, i);
		changed();
	}
	return result;
}

void Store::storeThread(FullMsgId id, QByteArray blob) {
	if (!KeepDeletedPersist() || !ensureLoaded()) {
		return;
	}
	put(EntryKind::Thread, id, Entry{
		.stamp = base::unixtime::now(),
		.blob = std::move(blob),
	});
	changed();
}

void Store::forgetThread(FullMsgId id) {
	if (_closing || !_loaded) {
		return;
	}
	const auto i = _threads.find(id);
	if (i != end(_threads)) {
		erase(EntryKind::Thread, i);
		changed();
	}
}

void Store::forgetPeer(PeerId peer) {
	if (_closing || !_loaded) {
		return;
	}
	auto removed = false;
	for (const auto kind : { EntryKind::Deleted, EntryKind::Thread }) {
		auto &entries = list(kind);
		auto i = entries.lower_bound(FullMsgId(peer, MsgId()));
		while (i != end(entries) && i->first.peer == peer) {
			i = erase(kind, i);
			removed = true;
		}
	}
	if (removed) {
		changed();
	}
}

std::vector<KeptThreadRecord> Store::threads() {
	if (!KeepDeletedPersist() || !ensureLoaded()) {
		return {};
	}
	auto result = std::vector<KeptThreadRecord>();
	result.reserve(_threads.size());
	for (const auto &[id, entry] : _threads) {
		result.push_back({
			.id = id,
			.blob = entry.blob,
			.appVersion = entry.appVersion,
		});
	}
	return result;
}

rpl::producer<int64> Store::sizeValue() const {
	return _size.value();
}

void Store::clear() {
	_writeTimer.cancel();
	_deleted.clear();
	_edits.clear();
	_threads.clear();
	_pending = QByteArray();
	_drop.clear();
	_bytes = 0;
	_live = 0;
	_journal = 0;
	_compact = false;
	_size = 0;
	_loaded = true;
	_writer.with([](Writer &writer) {
		writer.clear();
	});
}

void Store::writeFailed() {
	_compact = true;
}

Writer::Writer(base::weak_ptr<Store> store, QString folder, uint64 owner)
: _store(std::move(store))
, _folder(std::move(folder))
, _owner(owner) {
}

void Writer::append(
		QByteArray ops,
		std::vector<QString> drop,
		const MTP::AuthKeyPtr &key) {
	if (!_broken) {
		auto data = EncryptedDescriptor(sizeof(quint64) + ops.size());
		data.stream << quint64(_owner);
		data.stream.writeRawData(ops.constData(), ops.size());
		const auto encrypted = PrepareEncrypted(data, key);
		QDir().mkpath(_folder);
		auto file = QFile(JournalPath(_folder));
		if (!file.open(QIODevice::WriteOnly | QIODevice::Append)) {
			fail();
		} else {
			const auto was = file.size();
			auto stream = QDataStream(&file);
			Prepared(stream);
			if (!was) {
				stream << kMagic << kVersion;
			}
			stream << encrypted;
			if (stream.status() != QDataStream::Ok || !file.flush()) {
				file.resize(was);
				fail();
			}
		}
	}
	for (const auto &path : drop) {
		QFile::remove(path);
	}
}

void Writer::compact(
		std::vector<Stored> entries,
		std::vector<QString> drop,
		const MTP::AuthKeyPtr &key) {
	QDir().mkpath(_folder);
	auto file = QSaveFile(JournalPath(_folder));
	auto ok = file.open(QIODevice::WriteOnly);
	if (ok) {
		auto stream = QDataStream(&file);
		Prepared(stream) << kMagic << kVersion;
		auto data = std::optional<EncryptedDescriptor>();
		const auto flush = [&] {
			stream << PrepareEncrypted(*data, key);
			data.reset();
		};
		for (const auto &[kind, id, entry] : entries) {
			if (!data) {
				data.emplace(kChunkSize);
				data->stream << quint64(_owner);
			}
			WritePut(data->stream, kind, id, entry);
			if (data->data.size() >= kChunkSize) {
				flush();
			}
		}
		if (data) {
			flush();
		}
		ok = (stream.status() == QDataStream::Ok) && file.commit();
	}
	if (ok) {
		_broken = false;
		const auto legacy = _folder + u"index"_q;
		for (const auto postfix : { 's', '0', '1' }) {
			QFile::remove(legacy + QChar(postfix));
		}
	} else {
		fail();
	}
	for (const auto &path : drop) {
		QFile::remove(path);
	}
}

void Writer::clear() {
	QDir(_folder).removeRecursively();
	_broken = false;
}

void Writer::fail() {
	_broken = true;
	crl::on_main(_store, [store = _store] {
		store->writeFailed();
	});
}

[[nodiscard]] Store *StoreFor(not_null<const HistoryItem*> item) {
	return Store::Find(&item->history()->session());
}

} // namespace

void SetupKeptStore(not_null<Main::Session*> session) {
	session->lifetime().make_state<Store>(session);
}

void StoreKeptDeleted(
		not_null<HistoryItem*> item,
		bool own,
		bool withChat,
		bool inferred) {
	if (const auto store = StoreFor(item)) {
		store->storeDeleted(item, own, withChat, inferred);
	}
}

void MarkKeptDeletedWithChat(
		not_null<Main::Session*> session,
		FullMsgId id) {
	if (const auto store = Store::Find(session)) {
		store->markDeletedWithChat(id);
	}
}

void ForgetKeptDeleted(not_null<const HistoryItem*> item) {
	if (const auto store = StoreFor(item)) {
		store->forgetDeleted(item->fullId());
	}
}

void ForgetKeptDeletedBelow(
		not_null<Main::Session*> session,
		PeerId peer,
		MsgId till) {
	if (const auto store = Store::Find(session)) {
		store->forgetDeletedBelow(peer, till);
	}
}

std::vector<KeptDeletedRestored> RestoreKeptDeleted(
		not_null<History*> history,
		bool own) {
	const auto store = Store::Find(&history->session());
	return store
		? store->restoreDeleted(history, own)
		: std::vector<KeptDeletedRestored>();
}

void StoreEditVersions(
		not_null<const HistoryItem*> item,
		const KeptEditRecord &record) {
	if (const auto store = StoreFor(item)) {
		store->storeEdits(item, record);
	}
}

void ForgetEditVersions(not_null<const HistoryItem*> item) {
	if (const auto store = StoreFor(item)) {
		store->forgetEdits(item->fullId());
	}
}

std::optional<KeptEditRecord> RestoreEditVersions(
		not_null<const HistoryItem*> item) {
	const auto store = StoreFor(item);
	return store ? store->restoreEdits(item) : std::nullopt;
}

void StoreKeptThread(
		not_null<Main::Session*> session,
		FullMsgId id,
		QByteArray blob) {
	if (const auto store = Store::Find(session)) {
		store->storeThread(id, std::move(blob));
	}
}

void ForgetKeptThread(not_null<Main::Session*> session, FullMsgId id) {
	if (const auto store = Store::Find(session)) {
		store->forgetThread(id);
	}
}

void ForgetKeptPeer(not_null<Main::Session*> session, PeerId peer) {
	if (const auto store = Store::Find(session)) {
		store->forgetPeer(peer);
	}
}

std::vector<KeptThreadRecord> KeptThreads(
		not_null<Main::Session*> session) {
	const auto store = Store::Find(session);
	return store ? store->threads() : std::vector<KeptThreadRecord>();
}

rpl::producer<int64> SavedHistorySizeValue(
		not_null<Main::Session*> session) {
	const auto store = Store::Find(session);
	return store ? store->sizeValue() : rpl::single(int64());
}

void ClearSavedHistory(not_null<Main::Session*> session) {
	if (const auto store = Store::Find(session)) {
		store->clear();
	}
}

} // namespace Tele
