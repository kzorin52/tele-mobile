#include "tele/tele_drafts.h"

#include "base/random.h"
#include "base/unixtime.h"
#include "data/components/scheduled_messages.h"
#include "data/data_document.h"
#include "data/data_forum_topic.h"
#include "data/data_peer.h"
#include "data/data_session.h"
#include "data/data_thread.h"
#include "history/history.h"
#include "history/history_item.h"
#include "main/main_session.h"
#include "storage/details/storage_file_utilities.h"
#include "storage/localimageloader.h"
#include "storage/storage_account.h"
#include "iv/iv_rich_page.h"
#include "tele/tele_docked_media.h"
#include "tele/tele_drafts_rich.h"
#include "tele/tele_lowercase.h"

#include <QtCore/QBuffer>
#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtGui/QImageReader>
#include <QtGui/QPainter>

namespace Tele {
namespace {

constexpr auto kMagic = quint32(0x46524454);
constexpr auto kVersion = qint32(5);
constexpr auto kFileMagic = quint32(0x46444454);
constexpr auto kFileVersion = qint32(1);
constexpr auto kDockedMagic = quint32(0x4B434454);
constexpr auto kDockedVersion = qint32(4);
constexpr auto kChunkSize = 1024 * 1024;
constexpr auto kThumbnailSize = 160;
constexpr auto kPreviewSide = 1280;
constexpr auto kPreviewPixels = int64(64) * 1024 * 1024;
constexpr auto kDiscardedPerChat = 5;
constexpr auto kDiscardedLifetime = TimeId(7 * 86400);

using namespace Storage::details;

[[nodiscard]] std::map<
		not_null<Main::Session*>,
		std::unique_ptr<DraftsStore>> &Stores() {
	static auto result = std::map<
		not_null<Main::Session*>,
		std::unique_ptr<DraftsStore>>();
	return result;
}

[[nodiscard]] bool IsStoredName(const QString &name) {
	if (name.size() != 16) {
		return false;
	}
	for (const auto ch : name) {
		const auto code = ch.unicode();
		if (!((code >= '0' && code <= '9') || (code >= 'a' && code <= 'f'))) {
			return false;
		}
	}
	return true;
}

[[nodiscard]] QString RandomHex() {
	return u"%1"_q.arg(base::RandomValue<uint64>(), 16, 16, QChar('0'));
}

[[nodiscard]] QString SafeName(QString name) {
	for (auto &ch : name) {
		if (ch < QChar(32) || u"\\/:*?\"<>|"_q.contains(ch)) {
			ch = QChar('_');
		}
	}
	name = name.trimmed();
	while (name.startsWith('.')) {
		name = name.mid(1);
	}
	return name.isEmpty() ? u"file"_q : name;
}

[[nodiscard]] QString UniqueName(
		const QString &name,
		base::flat_set<QString> &used) {
	const auto info = QFileInfo(name);
	const auto base = info.completeBaseName();
	const auto suffix = info.suffix();
	auto result = name;
	for (auto i = 2; used.contains(result.toLower()); ++i) {
		result = suffix.isEmpty()
			? u"%1 (%2)"_q.arg(base).arg(i)
			: u"%1 (%2).%3"_q.arg(base).arg(i).arg(suffix);
	}
	used.emplace(result.toLower());
	return result;
}

[[nodiscard]] QByteArray PrepareThumbnail(QImage image) {
	if (image.isNull()) {
		return QByteArray();
	}
	if (image.width() > kThumbnailSize || image.height() > kThumbnailSize) {
		image = image.scaled(
			kThumbnailSize,
			kThumbnailSize,
			Qt::KeepAspectRatio,
			Qt::SmoothTransformation);
	}
	auto flat = QImage(image.size(), QImage::Format_RGB32);
	flat.fill(Qt::white);
	{
		auto p = QPainter(&flat);
		p.drawImage(0, 0, image);
	}
	auto result = QByteArray();
	auto buffer = QBuffer(&result);
	buffer.open(QIODevice::WriteOnly);
	flat.save(&buffer, "JPG", 80);
	return result;
}

[[nodiscard]] int64 WriteEncryptedFile(
		const DraftFileSource &source,
		const QString &path,
		const MTP::AuthKeyPtr &key) {
	auto bytes = source.bytes;
	if (source.path.isEmpty() && bytes.isEmpty() && !source.image.isNull()) {
		auto buffer = QBuffer(&bytes);
		buffer.open(QIODevice::WriteOnly);
		source.image.save(&buffer, "PNG");
	}
	auto input = std::unique_ptr<QIODevice>();
	if (!source.path.isEmpty()) {
		input = std::make_unique<QFile>(source.path);
	} else {
		input = std::make_unique<QBuffer>(&bytes);
	}
	if (!input->open(QIODevice::ReadOnly)) {
		return -1;
	}
	auto output = QFile(path);
	if (!output.open(QIODevice::WriteOnly)) {
		return -1;
	}
	auto stream = QDataStream(&output);
	stream.setVersion(QDataStream::Qt_5_1);
	stream << kFileMagic << kFileVersion;
	auto total = int64();
	while (stream.status() == QDataStream::Ok) {
		const auto chunk = input->read(kChunkSize);
		if (chunk.isEmpty()) {
			break;
		}
		auto data = EncryptedDescriptor(chunk.size());
		data.stream.writeRawData(chunk.constData(), chunk.size());
		stream << PrepareEncrypted(data, key);
		total += chunk.size();
	}
	const auto ok = (stream.status() == QDataStream::Ok)
		&& input->atEnd()
		&& output.flush();
	output.close();
	if (!ok) {
		QFile::remove(path);
		return -1;
	}
	return total;
}

[[nodiscard]] bool DecryptStoredFile(
		const QString &from,
		const QString &to,
		const MTP::AuthKeyPtr &key) {
	auto input = QFile(from);
	if (!input.open(QIODevice::ReadOnly)) {
		return false;
	}
	auto stream = QDataStream(&input);
	stream.setVersion(QDataStream::Qt_5_1);
	auto magic = quint32();
	auto version = qint32();
	stream >> magic >> version;
	if (stream.status() != QDataStream::Ok
		|| magic != kFileMagic
		|| version != kFileVersion) {
		return false;
	}
	auto output = QFile(to);
	if (!output.open(QIODevice::WriteOnly)) {
		return false;
	}
	auto ok = true;
	while (ok && !stream.atEnd()) {
		auto encrypted = QByteArray();
		stream >> encrypted;
		auto data = EncryptedDescriptor();
		const auto skip = int(sizeof(uint32));
		ok = (stream.status() == QDataStream::Ok)
			&& DecryptLocal(data, encrypted, key)
			&& (data.data.size() >= skip);
		if (ok) {
			const auto size = data.data.size() - skip;
			ok = (output.write(data.data.constData() + skip, size) == size);
		}
	}
	ok = ok && output.flush();
	output.close();
	if (!ok) {
		QFile::remove(to);
	}
	return ok;
}

[[nodiscard]] qint32 WebPageFlags(const Data::WebPageDraft &webpage) {
	return (webpage.forceLargeMedia ? 1 : 0)
		| (webpage.forceSmallMedia ? 2 : 0)
		| (webpage.invert ? 4 : 0)
		| (webpage.manual ? 8 : 0)
		| (webpage.removed ? 16 : 0);
}

void ApplyWebPageFlags(Data::WebPageDraft &webpage, qint32 flags) {
	webpage.forceLargeMedia = (flags & 1) != 0;
	webpage.forceSmallMedia = (flags & 2) != 0;
	webpage.invert = (flags & 4) != 0;
	webpage.manual = (flags & 8) != 0;
	webpage.removed = (flags & 16) != 0;
}

void Serialize(QDataStream &stream, const SavedDraft &draft) {
	const auto quoteTags = TextUtilities::ConvertEntitiesToTextTags(
		draft.reply.quote.entities);
	stream
		<< quint64(draft.id)
		<< SerializePeerId(draft.thread.peer)
		<< qint64(draft.thread.topicRootId.bare)
		<< SerializePeerId(draft.thread.monoforumPeerId)
		<< draft.name
		<< draft.text.text
		<< TextUtilities::SerializeTags(draft.text.tags)
		<< SerializePeerId(draft.reply.messageId.peer)
		<< qint64(draft.reply.messageId.msg.bare)
		<< draft.reply.quote.text
		<< TextUtilities::SerializeTags(quoteTags)
		<< qint32(draft.reply.quoteOffset)
		<< SerializePeerId(draft.reply.storyId.peer)
		<< qint32(draft.reply.storyId.story)
		<< qint32(draft.reply.todoItemId)
		<< draft.reply.pollOption
		<< quint64(draft.webpage.id)
		<< draft.webpage.url
		<< WebPageFlags(draft.webpage)
		<< qint32(draft.filesWay)
		<< qint32((draft.invertCaption ? 1 : 0) | (draft.discarded ? 2 : 0))
		<< qint32(draft.created)
		<< qint32(draft.edited)
		<< quint32(draft.files.size());
	for (const auto &file : draft.files) {
		stream
			<< file.name
			<< file.stored
			<< qint64(file.size)
			<< file.thumbnail
			<< qint32(file.spoiler ? 1 : 0)
			<< file.caption.text
			<< TextUtilities::SerializeTags(file.caption.tags)
			<< qint32(file.ttl)
			<< qint32(file.type)
			<< file.modifications
			<< file.cover;
	}
	stream << draft.richData << qint64(draft.price);
}

[[nodiscard]] std::optional<SavedDraft> Deserialize(
		QDataStream &stream,
		qint32 version) {
	auto id = quint64();
	auto peer = quint64();
	auto topicRootId = qint64();
	auto monoforumPeerId = quint64();
	auto name = QString();
	auto text = QString();
	auto tags = QByteArray();
	auto replyPeer = quint64();
	auto replyMsg = qint64();
	auto quote = QString();
	auto quoteTags = QByteArray();
	auto quoteOffset = qint32();
	auto storyPeer = quint64();
	auto storyId = qint32();
	auto todoItemId = qint32();
	auto pollOption = QByteArray();
	auto webpageId = quint64();
	auto webpageUrl = QString();
	auto webpageFlags = qint32();
	auto filesWay = qint32();
	auto flags = qint32();
	auto created = qint32();
	auto edited = qint32();
	auto filesCount = quint32();
	stream
		>> id
		>> peer
		>> topicRootId
		>> monoforumPeerId
		>> name
		>> text
		>> tags
		>> replyPeer
		>> replyMsg
		>> quote
		>> quoteTags
		>> quoteOffset
		>> storyPeer
		>> storyId
		>> todoItemId
		>> pollOption
		>> webpageId
		>> webpageUrl
		>> webpageFlags
		>> filesWay
		>> flags
		>> created
		>> edited
		>> filesCount;
	if (!CheckStreamStatus(stream) || filesCount > 1024) {
		return std::nullopt;
	}
	auto result = SavedDraft{
		.id = id,
		.thread = {
			.peer = DeserializePeerId(peer),
			.topicRootId = MsgId(topicRootId),
			.monoforumPeerId = DeserializePeerId(monoforumPeerId),
		},
		.name = name,
		.text = {
			text,
			TextUtilities::DeserializeTags(tags, int(text.size())),
		},
		.filesWay = filesWay,
		.invertCaption = (flags & 1) != 0,
		.discarded = (flags & 2) != 0,
		.created = TimeId(created),
		.edited = TimeId(edited),
	};
	result.reply.messageId = FullMsgId(
		DeserializePeerId(replyPeer),
		MsgId(replyMsg));
	result.reply.quote = TextWithEntities{
		quote,
		TextUtilities::ConvertTextTagsToEntities(
			TextUtilities::DeserializeTags(quoteTags, int(quote.size()))),
	};
	result.reply.quoteOffset = quoteOffset;
	result.reply.storyId = FullStoryId{
		DeserializePeerId(storyPeer),
		StoryId(storyId),
	};
	result.reply.todoItemId = todoItemId;
	result.reply.pollOption = pollOption;
	result.reply.topicRootId = result.thread.topicRootId;
	result.reply.monoforumPeerId = result.thread.monoforumPeerId;
	result.webpage.id = WebPageId(webpageId);
	result.webpage.url = webpageUrl;
	ApplyWebPageFlags(result.webpage, webpageFlags);
	for (auto i = quint32(); i != filesCount; ++i) {
		auto file = SavedDraftFile();
		auto size = qint64();
		auto spoiler = qint32();
		stream
			>> file.name
			>> file.stored
			>> size
			>> file.thumbnail
			>> spoiler;
		if (version >= 3) {
			auto captionTags = QByteArray();
			stream >> file.caption.text >> captionTags;
			file.caption.tags = TextUtilities::DeserializeTags(
				captionTags,
				int(file.caption.text.size()));
		}
		if (version >= 4) {
			auto ttl = qint32();
			stream >> ttl;
			file.ttl = ttl;
		}
		if (version >= 5) {
			auto type = qint32();
			stream >> type >> file.modifications >> file.cover;
			file.type = type;
		}
		if (!CheckStreamStatus(stream)) {
			return std::nullopt;
		}
		file.size = size;
		file.spoiler = (spoiler != 0);
		result.files.push_back(std::move(file));
	}
	if (version >= 2) {
		stream >> result.richData;
		if (!CheckStreamStatus(stream)) {
			return std::nullopt;
		}
	}
	if (version >= 5) {
		auto price = qint64();
		stream >> price;
		if (!CheckStreamStatus(stream)) {
			return std::nullopt;
		}
		result.price = uint64(std::max(price, qint64()));
	}
	return result;
}

} // namespace

DraftsThread DraftsThread::From(not_null<Data::Thread*> thread) {
	return {
		.peer = thread->peer()->id,
		.topicRootId = thread->topicRootId(),
		.monoforumPeerId = thread->monoforumPeerId(),
	};
}

DraftsStore::DraftsStore(not_null<Main::Session*> session)
: _session(session) {
	QDir(tempFolder()).removeRecursively();
	readDocked();
	read();
	_session->data().newItemAdded(
	) | rpl::filter([](not_null<HistoryItem*> item) {
		return item->isSending();
	}) | rpl::on_next([=](not_null<HistoryItem*> item) {
		noteSent(item->history()->peer->id);
	}, _lifetime);
}

DraftsStore::~DraftsStore() {
	QDir(tempFolder()).removeRecursively();
}

not_null<Main::Session*> DraftsStore::session() const {
	return _session;
}

const std::vector<SavedDraft> &DraftsStore::list() const {
	return _list;
}

std::vector<SavedDraft> DraftsStore::saved(DraftsThread thread) const {
	auto result = std::vector<SavedDraft>();
	for (const auto &draft : _list) {
		if (!draft.discarded && draft.thread == thread) {
			result.push_back(draft);
		}
	}
	return result;
}

int DraftsStore::discardedCount(DraftsThread thread) const {
	return int(ranges::count_if(_list, [&](const SavedDraft &draft) {
		return draft.discarded && draft.thread == thread;
	}));
}

void DraftsStore::addDiscarded(
		DraftsThread thread,
		TextWithTags text,
		FullReplyTo reply,
		Data::WebPageDraft webpage) {
	const auto trimmed = text.text.trimmed();
	if (!thread || trimmed.isEmpty()) {
		return;
	}
	for (const auto &draft : _list) {
		if (draft.thread == thread && draft.text.text.trimmed() == trimmed) {
			if (draft.discarded) {
				update(draft);
			}
			return;
		}
	}
	const auto now = base::unixtime::now();
	_list.insert(begin(_list), SavedDraft{
		.id = generateId(),
		.thread = thread,
		.text = std::move(text),
		.reply = NormalizeDraftReply(reply, thread),
		.webpage = webpage,
		.discarded = true,
		.created = now,
		.edited = now,
	});
	prune();
	changed();
}

void DraftsStore::noteSent(PeerId peer) {
	_sent[peer] = crl::now();
}

bool DraftsStore::sentSince(PeerId peer, crl::time when) const {
	const auto i = _sent.find(peer);
	return (i != end(_sent)) && (i->second >= when);
}

void DraftsStore::trackScheduled(not_null<History*> history) {
	if (_scheduled.contains(history)) {
		return;
	}
	auto &scheduled = _session->scheduledMessages();
	_scheduled.emplace(history, scheduled.count(history));
	scheduled.updates(history) | rpl::on_next([=] {
		const auto now = _session->scheduledMessages().count(history);
		auto &was = _scheduled[history];
		if (now > was) {
			noteSent(history->peer->id);
		}
		was = now;
	}, _lifetime);
}

bool DraftsStore::prune() {
	const auto now = base::unixtime::now();
	auto counts = base::flat_map<DraftsThread, int>();
	const auto was = _list.size();
	_list.erase(ranges::remove_if(_list, [&](const SavedDraft &draft) {
		if (!draft.discarded) {
			return false;
		} else if (draft.edited + kDiscardedLifetime < now) {
			return true;
		}
		return (++counts[draft.thread] > kDiscardedPerChat);
	}), end(_list));
	return (_list.size() != was);
}

int DraftsStore::savedCount(DraftsThread thread) const {
	return int(ranges::count_if(_list, [&](const SavedDraft &draft) {
		return !draft.discarded && draft.thread == thread;
	}));
}

int DraftsStore::savedCount() const {
	return int(ranges::count(_list, false, &SavedDraft::discarded));
}

const SavedDraft *DraftsStore::find(uint64 id) const {
	const auto i = ranges::find(_list, id, &SavedDraft::id);
	return (i != end(_list)) ? &*i : nullptr;
}

rpl::producer<> DraftsStore::changes() const {
	return _changes.events();
}

uint64 DraftsStore::generateId() const {
	while (true) {
		const auto result = base::RandomValue<uint64>();
		if (result && !find(result)) {
			return result;
		}
	}
}

uint64 DraftsStore::add(SavedDraft draft) {
	const auto now = base::unixtime::now();
	draft.id = generateId();
	draft.created = draft.edited = now;
	_list.insert(begin(_list), std::move(draft));
	const auto result = _list.front().id;
	if (_list.front().discarded) {
		prune();
	}
	changed();
	return result;
}

void DraftsStore::update(SavedDraft draft) {
	const auto i = ranges::find(_list, draft.id, &SavedDraft::id);
	if (i == end(_list)) {
		return;
	}
	draft.edited = base::unixtime::now();
	_list.erase(i);
	_list.insert(begin(_list), std::move(draft));
	changed();
}

void DraftsStore::remove(uint64 id) {
	const auto i = ranges::find(_list, id, &SavedDraft::id);
	if (i == end(_list)) {
		return;
	}
	_list.erase(i);
	auto editing = false;
	for (auto j = begin(_editing); j != end(_editing);) {
		if (j->second.id == id) {
			j = _editing.erase(j);
			editing = true;
		} else {
			++j;
		}
	}
	changed();
	if (editing) {
		_editingChanges.fire({});
	}
}

uint64 DraftsStore::duplicate(uint64 id) {
	const auto existing = find(id);
	if (!existing) {
		return 0;
	}
	auto copy = *existing;
	copy.discarded = false;
	if (!copy.name.isEmpty()) {
		copy.name = Lower(u"%1 (copy)"_q).arg(copy.name);
	}
	return add(std::move(copy));
}

void DraftsStore::startEditing(
		DraftsThread thread,
		uint64 id,
		std::shared_ptr<Data::Draft> before,
		std::shared_ptr<Data::Draft> beforeRich) {
	if (!thread || !find(id)) {
		return;
	}
	_editing[thread] = Editing{ id, std::move(before), std::move(beforeRich) };
	_editingChanges.fire({});
}

void DraftsStore::stopEditing(DraftsThread thread) {
	if (_editing.remove(thread)) {
		_editingChanges.fire({});
	}
}

uint64 DraftsStore::editing(DraftsThread thread) const {
	const auto i = _editing.find(thread);
	return (i != end(_editing) && find(i->second.id)) ? i->second.id : 0;
}

auto DraftsStore::editingList() const
-> std::vector<std::pair<DraftsThread, uint64>> {
	auto result = std::vector<std::pair<DraftsThread, uint64>>();
	for (const auto &[thread, editing] : _editing) {
		if (find(editing.id)) {
			result.emplace_back(thread, editing.id);
		}
	}
	return result;
}

std::shared_ptr<Data::Draft> DraftsStore::editingBefore(
		DraftsThread thread) const {
	const auto i = _editing.find(thread);
	return (i != end(_editing)) ? i->second.before : nullptr;
}

std::shared_ptr<Data::Draft> DraftsStore::editingBeforeRich(
		DraftsThread thread) const {
	const auto i = _editing.find(thread);
	return (i != end(_editing)) ? i->second.beforeRich : nullptr;
}

rpl::producer<> DraftsStore::editingChanges() const {
	return _editingChanges.events();
}

void DraftsStore::importFiles(
		std::vector<DraftFileSource> sources,
		Fn<void(std::optional<std::vector<SavedDraftFile>>)> done) {
	const auto key = _session->local().peekLegacyLocalKey();
	if (!key) {
		done(std::nullopt);
		return;
	}
	const auto path = folder();
	auto names = std::vector<QString>();
	for (auto &source : sources) {
		if (!source.reuse.isEmpty() && !QFile::exists(path + source.reuse)) {
			source.reuse = QString();
		}
		const auto name = source.reuse.isEmpty()
			? generateStoredName()
			: source.reuse;
		_importing.emplace(name);
		names.push_back(name);
	}
	crl::async([=, sources = std::move(sources)] {
		QDir().mkpath(path);
		auto result = std::vector<SavedDraftFile>();
		auto failed = false;
		for (auto i = 0; i != int(sources.size()); ++i) {
			const auto &source = sources[i];
			auto file = SavedDraftFile{
				.name = source.name,
				.stored = names[i],
				.size = source.size,
				.thumbnail = PrepareThumbnail(source.thumbnail),
				.spoiler = source.spoiler,
				.caption = source.caption,
				.ttl = source.ttl,
				.type = source.type,
				.modifications = source.modifications,
			};
			if (source.reuse.isEmpty()) {
				const auto size = WriteEncryptedFile(
					source,
					path + names[i],
					key);
				if (size < 0) {
					failed = true;
					break;
				}
				file.size = size;
			}
			result.push_back(std::move(file));
		}
		crl::on_main(this, [=, result = std::move(result)]() mutable {
			for (const auto &name : names) {
				_importing.remove(name);
			}
			if (failed) {
				collectGarbage();
				done(std::nullopt);
			} else {
				done(std::move(result));
			}
		});
	});
}

void DraftsStore::exportFiles(
		std::vector<SavedDraftFile> files,
		Fn<void(QStringList)> done) {
	const auto key = _session->local().peekLegacyLocalKey();
	if (!key) {
		done(QStringList());
		return;
	}
	const auto from = folder();
	const auto to = tempFolder() + RandomHex() + '/';
	crl::async([=] {
		auto result = QStringList();
		auto used = base::flat_set<QString>();
		QDir().mkpath(to);
		for (const auto &file : files) {
			const auto target = to + UniqueName(SafeName(file.name), used);
			if (!DecryptStoredFile(from + file.stored, target, key)) {
				result.clear();
				break;
			}
			result.push_back(target);
		}
		crl::on_main(this, [=] {
			for (auto i = 0; i != int(result.size()); ++i) {
				_exported[result[i]] = files[i].stored;
			}
			done(result);
		});
	});
}

void DraftsStore::prepareView(
		std::vector<SavedDraftFile> files,
		Fn<void()> done) {
	const auto key = _session->local().peekLegacyLocalKey();
	files.erase(ranges::remove_if(files, [&](const SavedDraftFile &file) {
		const auto view = ViewKey(file);
		return (_viewPaths.contains(file.stored)
				&& (!ViewEdited(file) || _viewPreviews.contains(view)))
			|| _viewPreparing.contains(view)
			|| fileMissing(file);
	}), end(files));
	if (!key || files.empty()) {
		return;
	}
	for (const auto &file : files) {
		_viewPreparing.emplace(ViewKey(file));
	}
	const auto from = folder();
	const auto to = tempFolder() + u"view/"_q;
	const auto sideLimit = PhotoSideLimit();
	crl::async([=] {
		auto paths = base::flat_map<QString, QString>();
		auto previews = base::flat_map<QString, QImage>();
		auto durations = base::flat_map<QString, crl::time>();
		auto dimensions = base::flat_map<QString, QSize>();
		for (const auto &file : files) {
			const auto folder = to + file.stored + '/';
			const auto target = folder + SafeName(file.name);
			QDir().mkpath(folder);
			if (!DecryptStoredFile(from + file.stored, target, key)) {
				continue;
			}
			paths.emplace(file.stored, target);
			if (ViewEdited(file)) {
				auto cover = QString();
				if (!file.cover.isEmpty()) {
					cover = folder + u"cover.png"_q;
					if (!DecryptStoredFile(from + file.cover, cover, key)) {
						cover = QString();
					}
				}
				auto view = DockedVideoView(
					target,
					cover,
					file.modifications,
					sideLimit);
				if (!view.preview.isNull()) {
					previews.emplace(ViewKey(file), std::move(view.preview));
					durations.emplace(ViewKey(file), view.duration);
					dimensions.emplace(ViewKey(file), view.dimensions);
				}
				continue;
			}
			auto reader = QImageReader(target);
			reader.setAutoTransform(true);
			const auto size = reader.size();
			if (!reader.canRead()
				|| size.isEmpty()
				|| size.width() * int64(size.height()) > kPreviewPixels) {
				continue;
			}
			auto image = reader.read();
			if (image.isNull()) {
				continue;
			} else if (image.width() > kPreviewSide
				|| image.height() > kPreviewSide) {
				image = image.scaled(
					kPreviewSide,
					kPreviewSide,
					Qt::KeepAspectRatio,
					Qt::SmoothTransformation);
			}
			previews.emplace(
				file.stored,
				image.convertToFormat(QImage::Format_ARGB32_Premultiplied));
		}
		crl::on_main(this, [=] {
			for (const auto &file : files) {
				_viewPreparing.remove(ViewKey(file));
			}
			for (const auto &[stored, path] : paths) {
				_viewPaths[stored] = path;
			}
			for (const auto &[view, image] : previews) {
				_viewPreviews[view] = image;
			}
			for (const auto &[view, duration] : durations) {
				_viewDurations[view] = duration;
			}
			for (const auto &[view, size] : dimensions) {
				_viewDimensions[view] = size;
			}
			done();
		});
	});
}

QString DraftsStore::viewPath(const QString &stored) const {
	const auto i = _viewPaths.find(stored);
	return (i != end(_viewPaths)) ? i->second : QString();
}

QImage DraftsStore::viewPreview(const QString &key) const {
	const auto i = _viewPreviews.find(key);
	return (i != end(_viewPreviews)) ? i->second : QImage();
}

crl::time DraftsStore::viewDuration(const QString &key) const {
	const auto i = _viewDurations.find(key);
	return (i != end(_viewDurations)) ? i->second : crl::time();
}

QSize DraftsStore::viewDimensions(const QString &key) const {
	const auto i = _viewDimensions.find(key);
	return (i != end(_viewDimensions)) ? i->second : QSize();
}

bool DraftsStore::ViewEdited(const SavedDraftFile &file) {
	return !file.modifications.isEmpty() || !file.cover.isEmpty();
}

QString DraftsStore::ViewKey(const SavedDraftFile &file) {
	return !ViewEdited(file)
		? file.stored
		: u"%1:%2:%3"_q.arg(
			file.stored,
			QString::number(qHash(file.modifications), 16),
			file.cover);
}

QByteArray DraftThumbnail(const QImage &image) {
	return PrepareThumbnail(image);
}

namespace {

[[nodiscard]] base::flat_set<not_null<const DocumentData*>> &StillVideos() {
	static auto result = base::flat_set<not_null<const DocumentData*>>();
	return result;
}

} // namespace

void MarkDraftVideoStill(not_null<DocumentData*> document) {
	if (StillVideos().emplace(document).second) {
		document->session().lifetime().add([=] {
			StillVideos().remove(document);
		});
	}
	if (!document->goodThumbnailNoData()) {
		document->setGoodThumbnailChecked(false);
	}
}

bool DraftVideoStill(not_null<const DocumentData*> document) {
	return StillVideos().contains(document);
}

void AppendDraftVideoStatus(
		not_null<const DocumentData*> document,
		QString &text) {
	if (!text.isEmpty() && DraftVideoStill(document)) {
		text += u" \u00B7 "_q + Lower(u"edited"_q);
	}
}

QString DraftsStore::storedForExported(const QString &path) const {
	const auto i = _exported.find(path);
	return (i != end(_exported)) ? i->second : QString();
}

void DraftsStore::rememberExportedEdits(
		const QString &path,
		const SavedDraftFile &file,
		const QString &coverPath) {
	if (ViewEdited(file) || file.type) {
		_edits[path] = { file, coverPath };
	}
}

auto DraftsStore::exportedEdits(const QString &path) const
-> std::optional<std::pair<SavedDraftFile, QString>> {
	const auto i = _edits.find(path);
	return (i != end(_edits))
		? std::make_optional(i->second)
		: std::nullopt;
}

bool DraftsStore::fileMissing(const SavedDraftFile &file) const {
	return file.stored.isEmpty() || !QFile::exists(folder() + file.stored);
}

bool DraftsStore::broken(const SavedDraft &draft) const {
	return (!draft.richData.isEmpty() && !draft.rich)
		|| ranges::any_of(draft.files, [&](const SavedDraftFile &file) {
		return fileMissing(file);
	});
}

QString DraftsStore::tempFolder() const {
	return _session->local().tempDirectory() + u"tele_drafts/"_q;
}

QString DraftsStore::generateStoredName() const {
	const auto path = folder();
	while (true) {
		const auto result = RandomHex();
		if (!_importing.contains(result) && !QFile::exists(path + result)) {
			return result;
		}
	}
}

QString DraftsStore::folder() const {
	const auto support = _session->local().supportModePath();
	return QFileInfo(support).absolutePath() + u"/tele_drafts/"_q;
}

void DraftsStore::changed() {
	write();
	collectGarbage();
	_changes.fire({});
}

void DraftsStore::read() {
	auto file = FileReadDescriptor();
	const auto key = _session->local().peekLegacyLocalKey();
	if (!key || !ReadEncryptedFile(file, u"index"_q, folder(), key)) {
		return;
	}
	auto magic = quint32();
	auto version = qint32();
	auto owner = quint64();
	auto count = quint32();
	file.stream >> magic >> version >> owner >> count;
	if (!CheckStreamStatus(file.stream)
		|| magic != kMagic
		|| version < 1
		|| version > kVersion) {
		return;
	} else if (owner != _session->uniqueId()) {
		wipe();
		return;
	}
	for (auto i = quint32(); i != count; ++i) {
		auto draft = Deserialize(file.stream, version);
		if (!draft) {
			break;
		} else if (draft->id && draft->thread && !find(draft->id)) {
			if (!draft->richData.isEmpty()) {
				draft->rich = ParseRichDraft(_session, draft->richData);
			}
			_list.push_back(std::move(*draft));
		}
	}
	ranges::stable_sort(_list, ranges::greater(), &SavedDraft::edited);
	if (prune() || version != kVersion) {
		write();
	}
	collectGarbage();
}

void DraftsStore::write() {
	const auto key = _session->local().peekLegacyLocalKey();
	if (!key) {
		return;
	}
	auto size = sizeof(quint32) * 3 + sizeof(quint64);
	for (const auto &draft : _list) {
		size += 256 + draft.text.text.size() * sizeof(QChar);
		for (const auto &file : draft.files) {
			size += 96
				+ file.thumbnail.size()
				+ file.modifications.size()
				+ (file.caption.text.size() + file.cover.size())
					* sizeof(QChar);
		}
		size += 4 + draft.richData.size();
	}
	auto data = EncryptedDescriptor(size);
	data.stream
		<< kMagic
		<< kVersion
		<< quint64(_session->uniqueId())
		<< quint32(_list.size());
	for (const auto &draft : _list) {
		Serialize(data.stream, draft);
	}
	auto file = FileWriteDescriptor(u"index"_q, folder());
	file.writeEncrypted(data, key);
}

const base::flat_map<DockedKey, SavedDocked> &DraftsStore::docked() const {
	return _docked;
}

void DraftsStore::setDocked(DockedKey key, SavedDocked docked) {
	if (docked.files.empty()) {
		if (!_docked.remove(key)) {
			collectGarbage();
			return;
		}
	} else {
		_docked[key] = std::move(docked);
	}
	writeDocked();
	collectGarbage();
}

void DraftsStore::readDocked() {
	auto file = FileReadDescriptor();
	const auto key = _session->local().peekLegacyLocalKey();
	if (!key || !ReadEncryptedFile(file, u"docked"_q, folder(), key)) {
		return;
	}
	auto magic = quint32();
	auto version = qint32();
	auto owner = quint64();
	auto count = quint32();
	file.stream >> magic >> version >> owner >> count;
	if (!CheckStreamStatus(file.stream)
		|| magic != kDockedMagic
		|| version < 1
		|| version > kDockedVersion
		|| owner != _session->uniqueId()) {
		return;
	}
	for (auto i = quint32(); i != count; ++i) {
		auto peer = quint64();
		auto topicRootId = qint64();
		auto monoforumPeerId = quint64();
		auto flags = qint32();
		auto way = qint32();
		auto filesCount = quint32();
		auto price = qint64();
		file.stream
			>> peer
			>> topicRootId
			>> monoforumPeerId
			>> flags
			>> way;
		if (version >= 4) {
			file.stream >> price;
		}
		file.stream >> filesCount;
		if (!CheckStreamStatus(file.stream) || filesCount > 1024) {
			return;
		}
		auto docked = SavedDocked{
			.way = way,
			.price = price,
			.collapsed = (flags & 2) != 0,
			.invert = (flags & 8) != 0,
		};
		for (auto j = quint32(); j != filesCount; ++j) {
			auto entry = SavedDockedFile();
			auto size = qint64();
			auto spoiler = qint32();
			auto type = qint32();
			file.stream
				>> entry.file.name
				>> entry.file.stored
				>> size
				>> entry.file.thumbnail
				>> spoiler
				>> entry.path
				>> type;
			if (version >= 2) {
				auto coverSize = qint64();
				file.stream
					>> entry.cover.name
					>> entry.cover.stored
					>> coverSize
					>> entry.cover.thumbnail
					>> entry.modifications;
				entry.cover.size = coverSize;
			}
			if (version >= 3) {
				auto captionTags = QByteArray();
				file.stream >> entry.file.caption.text >> captionTags;
				entry.file.caption.tags = TextUtilities::DeserializeTags(
					captionTags,
					int(entry.file.caption.text.size()));
			}
			if (version >= 4) {
				auto ttl = qint32();
				file.stream >> ttl;
				entry.file.ttl = ttl;
			}
			if (!CheckStreamStatus(file.stream)) {
				return;
			}
			entry.file.size = size;
			entry.file.spoiler = (spoiler != 0);
			entry.type = type;
			docked.files.push_back(std::move(entry));
		}
		const auto dockedKey = DockedKey{
			.thread = {
				.peer = DeserializePeerId(peer),
				.topicRootId = MsgId(topicRootId),
				.monoforumPeerId = DeserializePeerId(monoforumPeerId),
			},
			.scheduled = (flags & 1) != 0,
			.stashed = (flags & 4) != 0,
		};
		if (dockedKey && !docked.files.empty()) {
			_docked[dockedKey] = std::move(docked);
		}
	}
}

void DraftsStore::writeDocked() {
	const auto key = _session->local().peekLegacyLocalKey();
	if (!key) {
		return;
	}
	auto size = sizeof(quint32) * 3 + sizeof(quint64);
	for (const auto &[dockedKey, docked] : _docked) {
		size += 64;
		for (const auto &entry : docked.files) {
			size += 192
				+ (entry.file.name.size() + entry.path.size()) * sizeof(QChar)
				+ entry.file.thumbnail.size()
				+ entry.cover.name.size() * sizeof(QChar)
				+ entry.cover.thumbnail.size()
				+ entry.modifications.size();
		}
	}
	auto data = EncryptedDescriptor(size);
	data.stream
		<< kDockedMagic
		<< kDockedVersion
		<< quint64(_session->uniqueId())
		<< quint32(_docked.size());
	for (const auto &[dockedKey, docked] : _docked) {
		data.stream
			<< SerializePeerId(dockedKey.thread.peer)
			<< qint64(dockedKey.thread.topicRootId.bare)
			<< SerializePeerId(dockedKey.thread.monoforumPeerId)
			<< qint32((dockedKey.scheduled ? 1 : 0)
				| (docked.collapsed ? 2 : 0)
				| (dockedKey.stashed ? 4 : 0)
				| (docked.invert ? 8 : 0))
			<< qint32(docked.way)
			<< qint64(docked.price)
			<< quint32(docked.files.size());
		for (const auto &entry : docked.files) {
			data.stream
				<< entry.file.name
				<< entry.file.stored
				<< qint64(entry.file.size)
				<< entry.file.thumbnail
				<< qint32(entry.file.spoiler ? 1 : 0)
				<< entry.path
				<< qint32(entry.type)
				<< entry.cover.name
				<< entry.cover.stored
				<< qint64(entry.cover.size)
				<< entry.cover.thumbnail
				<< entry.modifications
				<< entry.file.caption.text
				<< TextUtilities::SerializeTags(entry.file.caption.tags)
				<< qint32(entry.file.ttl);
		}
	}
	auto file = FileWriteDescriptor(u"docked"_q, folder());
	file.writeEncrypted(data, key);
}

void DraftsStore::wipe() {
	QDir(folder()).removeRecursively();
}

void DraftsStore::collectGarbage() {
	auto used = _importing;
	for (const auto &draft : _list) {
		for (const auto &file : draft.files) {
			used.emplace(file.stored);
			if (!file.cover.isEmpty()) {
				used.emplace(file.cover);
			}
		}
	}
	for (const auto &[key, docked] : _docked) {
		for (const auto &entry : docked.files) {
			if (!entry.file.stored.isEmpty()) {
				used.emplace(entry.file.stored);
			}
			if (!entry.cover.stored.isEmpty()) {
				used.emplace(entry.cover.stored);
			}
		}
	}
	const auto path = folder();
	for (const auto &name : QDir(path).entryList(QDir::Files)) {
		if (IsStoredName(name) && !used.contains(name)) {
			QFile::remove(path + name);
		}
	}
	for (auto i = begin(_viewPaths); i != end(_viewPaths);) {
		if (used.contains(i->first)) {
			++i;
			continue;
		}
		QDir(QFileInfo(i->second).absolutePath()).removeRecursively();
		const auto stored = i->first;
		const auto owned = [&](const QString &key) {
			return (key == stored) || key.startsWith(stored + ':');
		};
		for (auto j = begin(_viewPreviews); j != end(_viewPreviews);) {
			j = owned(j->first) ? _viewPreviews.erase(j) : (j + 1);
		}
		for (auto j = begin(_viewDurations); j != end(_viewDurations);) {
			j = owned(j->first) ? _viewDurations.erase(j) : (j + 1);
		}
		for (auto j = begin(_viewDimensions); j != end(_viewDimensions);) {
			j = owned(j->first) ? _viewDimensions.erase(j) : (j + 1);
		}
		i = _viewPaths.erase(i);
	}
}

DraftsStore &Drafts(not_null<Main::Session*> session) {
	auto &stores = Stores();
	const auto i = stores.find(session);
	if (i != end(stores)) {
		return *i->second;
	}
	session->lifetime().add([=] {
		Stores().erase(session);
	});
	return *stores.emplace(
		session,
		std::make_unique<DraftsStore>(session)).first->second;
}

Data::Thread *ResolveDraftsThread(
		not_null<Main::Session*> session,
		DraftsThread thread) {
	const auto peer = thread ? session->data().peerLoaded(thread.peer) : nullptr;
	if (!peer) {
		return nullptr;
	}
	const auto history = session->data().history(peer);
	return history->threadFor(thread.topicRootId, thread.monoforumPeerId);
}

QString DraftsThreadName(
		not_null<Main::Session*> session,
		DraftsThread thread) {
	const auto peer = session->data().peerLoaded(thread.peer);
	if (!peer) {
		return Lower(u"Unknown chat"_q);
	}
	auto result = peer->name();
	const auto separator = u" \u203A "_q;
	if (thread.topicRootId) {
		const auto resolved = ResolveDraftsThread(session, thread);
		result += separator + (resolved
			? resolved->chatListName()
			: Lower(u"Topic"_q));
	} else if (thread.monoforumPeerId) {
		const auto sublist = session->data().peerLoaded(
			thread.monoforumPeerId);
		result += separator + (sublist
			? sublist->name()
			: Lower(u"Unknown chat"_q));
	}
	return result;
}

bool AssignRichDraft(
		not_null<Main::Session*> session,
		SavedDraft &draft,
		std::shared_ptr<const Iv::RichPage> page) {
	if (!page) {
		draft.rich = nullptr;
		draft.richData = QByteArray();
		return true;
	}
	auto data = SerializeRichDraft(session, *page);
	if (data.isEmpty()) {
		return false;
	}
	const auto summary = Iv::FlattenRichPageSummary(*page, false);
	draft.text = TextWithTags{ summary.text, {} };
	draft.files.clear();
	draft.webpage = Data::WebPageDraft();
	draft.rich = std::move(page);
	draft.richData = std::move(data);
	return true;
}

FullReplyTo NormalizeDraftReply(FullReplyTo reply, DraftsThread thread) {
	if (reply.messageId.msg == thread.topicRootId
		&& reply.quote.empty()) {
		reply.messageId = FullMsgId();
	}
	reply.topicRootId = thread.topicRootId;
	reply.monoforumPeerId = thread.monoforumPeerId;
	return reply;
}

} // namespace Tele
