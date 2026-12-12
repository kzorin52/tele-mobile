#include "tele/tele_save_selected.h"

#include "base/timer.h"
#include "base/unixtime.h"
#include "base/zlib_help.h"
#include "chat_helpers/compose/compose_show.h"
#include "core/application.h"
#include "core/core_settings.h"
#include "core/file_utilities.h"
#include "data/data_document.h"
#include "data/data_document_media.h"
#include "data/data_file_origin.h"
#include "data/data_media_types.h"
#include "data/data_peer.h"
#include "data/data_photo.h"
#include "data/data_photo_media.h"
#include "data/data_session.h"
#include "history/history.h"
#include "history/history_inner_widget.h"
#include "history/history_item.h"
#include "history/view/history_view_list_widget.h"
#include "info/info_controller.h"
#include "info/info_wrap_widget.h"
#include "lang/lang_keys.h"
#include "main/main_session.h"
#include "platform/platform_file_utilities.h"
#include "storage/storage_shared_media.h"
#include "tele/tele_download_cleanup.h"
#include "tele/tele_file_names.h"
#include "tele/tele_lowercase.h"
#include "tele/tele_options.h"
#include "tele/tele_protected.h"
#include "tele/tele_translations.h"
#include "ui/boxes/confirm_box.h"
#include "ui/image/image.h"
#include "ui/text/text_utilities.h"
#include "ui/toast/toast.h"
#include "ui/widgets/popup_menu.h"
#include "window/window_session_controller.h"
#include "styles/style_menu_icons.h"
#include "styles/style_widgets.h"

#include <QtCore/QBuffer>

#include <crl/crl_object_on_queue.h>

#include <atomic>
#include <cstdio>

#ifdef Q_OS_WIN
#include <windows.h>
#endif // Q_OS_WIN

namespace Tele {
namespace {

constexpr auto kParallel = 3;
constexpr auto kMaxQueued = 4;
constexpr auto kMaxQueuedBytes = int64(64 * 1024 * 1024);
constexpr auto kMaxNameTries = 10000;
constexpr auto kThumbnailTries = 10;
constexpr auto kTickInterval = crl::time(100);
constexpr auto kIdleTicks = 30;
constexpr auto kChunk = qint64(1024 * 1024);
constexpr auto kMax16 = quint64(0xFFFFULL);
constexpr auto kMax32 = quint64(0xFFFFFFFFULL);
constexpr auto kPhotoWeight = int64(256 * 1024);
constexpr auto kMaxTitleLength = 80;

enum class Mode {
	Folder,
	Zip,
};

struct Source {
	FullMsgId itemId;
	PhotoData *photo = nullptr;
	DocumentData *document = nullptr;
	TimeId date = 0;
};

[[nodiscard]] std::optional<Source> SourceOf(not_null<HistoryItem*> item) {
	if (item->isService()
		|| IsStoryMsgId(item->id)
		|| !AllowsForwarding(item->history()->peer)
		|| ForbidsForward(item)
		|| ForbidsSaving(item)) {
		return std::nullopt;
	}
	const auto media = item->media();
	if (!media || media->ttlSeconds()) {
		return std::nullopt;
	}
	if (dynamic_cast<Data::MediaPhoto*>(media)) {
		if (const auto photo = media->photo()) {
			return Source{
				.itemId = item->fullId(),
				.photo = photo,
				.date = photo->date() ? photo->date() : item->date(),
			};
		}
	} else if (dynamic_cast<Data::MediaFile*>(media)) {
		if (const auto document = media->document()) {
			return Source{
				.itemId = item->fullId(),
				.document = document,
				.date = item->date(),
			};
		}
	}
	return std::nullopt;
}

[[nodiscard]] std::vector<Source> Collect(
		not_null<Main::Session*> session,
		MessageIdsList ids) {
	ranges::sort(ids);
	auto result = std::vector<Source>();
	auto photos = base::flat_set<not_null<PhotoData*>>();
	auto documents = base::flat_set<not_null<DocumentData*>>();
	for (const auto &id : ids) {
		const auto item = session->data().message(id);
		if (!item) {
			continue;
		}
		const auto source = SourceOf(item);
		if (!source) {
			continue;
		} else if (source->photo && !photos.emplace(source->photo).second) {
			continue;
		} else if (source->document
			&& !documents.emplace(source->document).second) {
			continue;
		}
		result.push_back(*source);
	}
	return result;
}

void Put16(QByteArray &to, quint16 value) {
	to.append(char(value & 0xFF));
	to.append(char((value >> 8) & 0xFF));
}

void Put32(QByteArray &to, quint32 value) {
	Put16(to, quint16(value & 0xFFFF));
	Put16(to, quint16((value >> 16) & 0xFFFF));
}

void Put64(QByteArray &to, quint64 value) {
	Put32(to, quint32(value & 0xFFFFFFFFULL));
	Put32(to, quint32((value >> 32) & 0xFFFFFFFFULL));
}

struct Shared {
	std::atomic<bool> cancelled = false;
	std::atomic<int64> current = 0;
};

enum class WriteResult {
	Done,
	Skipped,
	Broken,
};

enum class FinishResult {
	Done,
	Failed,
	Kept,
};

[[nodiscard]] QString NumberedPath(const QString &path, int index) {
	const auto info = QFileInfo(path);
	const auto suffix = info.suffix();
	const auto extension = suffix.isEmpty() ? QString() : ('.' + suffix);
	auto prefix = path.chopped(extension.size());
	static const auto numbered = QRegularExpression(u" \\((\\d+)\\)$"_q);
	if (const auto match = numbered.match(prefix); match.hasMatch()) {
		prefix.chop(match.capturedLength());
	}
	return prefix + u" (%1)"_q.arg(index) + extension;
}

[[nodiscard]] QString OpenNew(QFile &file, const QString &path) {
	auto result = path;
	for (auto i = 2; i != kMaxNameTries; ++i) {
		file.setFileName(result);
		if (file.open(QIODevice::WriteOnly | QIODevice::NewOnly)) {
			return result;
		} else if (!QFileInfo::exists(result)) {
			return QString();
		}
		result = NumberedPath(path, i);
	}
	return QString();
}

[[nodiscard]] QString ReserveFile(const QString &path) {
	auto file = QFile();
	const auto result = OpenNew(file, path);
	file.close();
	return result;
}

[[nodiscard]] QString FreePath(const QString &path) {
	auto result = path;
	for (auto i = 2; QFileInfo::exists(result) && i != kMaxNameTries; ++i) {
		result = NumberedPath(path, i);
	}
	return result;
}

[[nodiscard]] bool ReplaceFile(const QString &from, const QString &to) {
#ifdef Q_OS_WIN
	const auto source = QDir::toNativeSeparators(from);
	const auto target = QDir::toNativeSeparators(to);
	return MoveFileExW(
		reinterpret_cast<const wchar_t*>(source.utf16()),
		reinterpret_cast<const wchar_t*>(target.utf16()),
		MOVEFILE_REPLACE_EXISTING) != 0;
#else // Q_OS_WIN
	return std::rename(
		QFile::encodeName(from).constData(),
		QFile::encodeName(to).constData()) == 0;
#endif // Q_OS_WIN
}

[[nodiscard]] QByteArray EncodeJpeg(const QImage &image) {
	auto result = QByteArray();
	auto buffer = QBuffer(&result);
	if (!buffer.open(QIODevice::WriteOnly)
		|| !image.save(&buffer, "JPG")) {
		return QByteArray();
	}
	return result;
}

class ZipWriter final {
public:
	ZipWriter(QString path, std::shared_ptr<Shared> shared);
	ZipWriter(const ZipWriter &) = delete;
	ZipWriter &operator=(const ZipWriter &) = delete;
	~ZipWriter();

	[[nodiscard]] WriteResult addFile(
		const QString &name,
		const QString &source,
		const QDateTime &time);
	[[nodiscard]] WriteResult addBytes(
		const QString &name,
		const QByteArray &bytes,
		const QDateTime &time);
	[[nodiscard]] FinishResult finish();
	[[nodiscard]] const QString &part() const {
		return _part;
	}

private:
	struct Record {
		QByteArray name;
		quint32 crc = 0;
		quint64 size = 0;
		quint64 offset = 0;
		quint16 time = 0;
		quint16 date = 0;
		bool zip64 = false;
	};

	[[nodiscard]] static Record MakeRecord(
		const QString &name,
		QDateTime time);
	[[nodiscard]] bool ensureOpen();
	[[nodiscard]] bool begin(Record &record, quint64 expected);
	[[nodiscard]] bool append(Record &record, const char *data, qint64 size);
	[[nodiscard]] bool end(const Record &record);
	[[nodiscard]] WriteResult rollback(const Record &record);
	[[nodiscard]] bool writeOut(QByteArray &data);
	WriteResult broken();

	const QString _path;
	const QString _part;
	const std::shared_ptr<Shared> _shared;
	QFile _file;
	std::vector<Record> _records;
	quint64 _offset = 0;
	bool _broken = false;
	bool _finished = false;
	bool _kept = false;

};

ZipWriter::ZipWriter(QString path, std::shared_ptr<Shared> shared)
: _path(std::move(path))
, _part(_path + u".part"_q)
, _shared(std::move(shared)) {
}

ZipWriter::~ZipWriter() {
	if (!_finished && !_kept) {
		if (_file.isOpen()) {
			_file.close();
		}
		QFile::remove(_part);
	}
}

ZipWriter::Record ZipWriter::MakeRecord(
		const QString &name,
		QDateTime time) {
	if (!time.isValid() || time.date().year() < 1980) {
		time = QDateTime(QDate(1980, 1, 1), QTime(0, 0));
	}
	const auto date = time.date();
	const auto clock = time.time();
	return {
		.name = name.toUtf8(),
		.time = quint16((clock.hour() << 11)
			| (clock.minute() << 5)
			| (clock.second() / 2)),
		.date = quint16((std::min(date.year() - 1980, 127) << 9)
			| (date.month() << 5)
			| date.day()),
	};
}

bool ZipWriter::ensureOpen() {
	if (_broken) {
		return false;
	} else if (_file.isOpen()) {
		return true;
	}
	_file.setFileName(_part);
	if (!_file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
		_broken = true;
		return false;
	}
	return true;
}

bool ZipWriter::begin(Record &record, quint64 expected) {
	record.offset = _offset;
	record.zip64 = (expected >= kMax32);
	_shared->current = 0;
	auto header = QByteArray();
	Put32(header, 0x04034B50);
	Put16(header, record.zip64 ? 45 : 20);
	Put16(header, 0x0800);
	Put16(header, 0);
	Put16(header, record.time);
	Put16(header, record.date);
	Put32(header, 0);
	Put32(header, record.zip64 ? quint32(kMax32) : 0);
	Put32(header, record.zip64 ? quint32(kMax32) : 0);
	Put16(header, quint16(record.name.size()));
	Put16(header, record.zip64 ? 20 : 0);
	header.append(record.name);
	if (record.zip64) {
		Put16(header, 0x0001);
		Put16(header, 16);
		Put64(header, 0);
		Put64(header, 0);
	}
	if (_file.write(header) != header.size()) {
		return false;
	}
	_offset += quint64(header.size());
	return true;
}

bool ZipWriter::append(Record &record, const char *data, qint64 size) {
	if (_file.write(data, size) != size) {
		return false;
	}
	record.crc = quint32(::crc32(
		record.crc,
		reinterpret_cast<const Bytef*>(data),
		uInt(size)));
	record.size += quint64(size);
	_offset += quint64(size);
	_shared->current += size;
	return true;
}

bool ZipWriter::end(const Record &record) {
	auto patch = QByteArray();
	Put32(patch, record.crc);
	if (!record.zip64) {
		Put32(patch, quint32(record.size));
		Put32(patch, quint32(record.size));
	}
	if (!_file.seek(qint64(record.offset) + 14)
		|| _file.write(patch) != patch.size()) {
		return false;
	}
	if (record.zip64) {
		auto sizes = QByteArray();
		Put64(sizes, record.size);
		Put64(sizes, record.size);
		const auto at = qint64(record.offset) + 30 + record.name.size() + 4;
		if (!_file.seek(at) || _file.write(sizes) != sizes.size()) {
			return false;
		}
	}
	if (!_file.seek(qint64(_offset))) {
		return false;
	}
	_records.push_back(record);
	return true;
}

WriteResult ZipWriter::rollback(const Record &record) {
	_offset = record.offset;
	return (_file.seek(qint64(_offset)) && _file.resize(qint64(_offset)))
		? WriteResult::Skipped
		: broken();
}

WriteResult ZipWriter::broken() {
	_broken = true;
	return WriteResult::Broken;
}

WriteResult ZipWriter::addFile(
		const QString &name,
		const QString &source,
		const QDateTime &time) {
	if (!ensureOpen()) {
		return WriteResult::Broken;
	}
	auto input = QFile(source);
	if (!input.open(QIODevice::ReadOnly)) {
		return WriteResult::Skipped;
	}
	auto record = MakeRecord(name, time);
	if (!begin(record, quint64(std::max(input.size(), qint64(0))))) {
		return broken();
	}
	auto buffer = QByteArray(kChunk, Qt::Uninitialized);
	while (true) {
		if (_shared->cancelled) {
			return broken();
		}
		const auto read = input.read(buffer.data(), kChunk);
		if (read < 0) {
			return rollback(record);
		} else if (!read) {
			break;
		} else if (!append(record, buffer.constData(), read)) {
			return broken();
		}
	}
	if (!record.zip64 && record.size >= kMax32) {
		return rollback(record);
	}
	return end(record) ? WriteResult::Done : broken();
}

WriteResult ZipWriter::addBytes(
		const QString &name,
		const QByteArray &bytes,
		const QDateTime &time) {
	if (!ensureOpen()) {
		return WriteResult::Broken;
	}
	auto record = MakeRecord(name, time);
	if (!begin(record, quint64(bytes.size()))) {
		return broken();
	}
	for (auto from = qint64(0); from < bytes.size(); from += kChunk) {
		const auto size = std::min(kChunk, qint64(bytes.size()) - from);
		if (!append(record, bytes.constData() + from, size)) {
			return broken();
		}
	}
	return end(record) ? WriteResult::Done : broken();
}

bool ZipWriter::writeOut(QByteArray &data) {
	if (_file.write(data) != data.size()) {
		return false;
	}
	_offset += quint64(data.size());
	data.clear();
	return true;
}

FinishResult ZipWriter::finish() {
	if (_broken || _records.empty() || !_file.isOpen()) {
		return FinishResult::Failed;
	}
	const auto directoryOffset = _offset;
	auto directory = QByteArray();
	for (const auto &record : _records) {
		const auto sizes64 = (record.size >= kMax32);
		const auto offset64 = (record.offset >= kMax32);
		auto extra = QByteArray();
		if (sizes64) {
			Put64(extra, record.size);
			Put64(extra, record.size);
		}
		if (offset64) {
			Put64(extra, record.offset);
		}
		Put32(directory, 0x02014B50);
		Put16(directory, quint16((3 << 8) | 45));
		Put16(directory, (record.zip64 || sizes64 || offset64) ? 45 : 20);
		Put16(directory, 0x0800);
		Put16(directory, 0);
		Put16(directory, record.time);
		Put16(directory, record.date);
		Put32(directory, record.crc);
		Put32(directory, sizes64 ? quint32(kMax32) : quint32(record.size));
		Put32(directory, sizes64 ? quint32(kMax32) : quint32(record.size));
		Put16(directory, quint16(record.name.size()));
		Put16(directory, extra.isEmpty() ? 0 : quint16(extra.size() + 4));
		Put16(directory, 0);
		Put16(directory, 0);
		Put16(directory, 0);
		Put32(directory, quint32(0100644) << 16);
		Put32(
			directory,
			offset64 ? quint32(kMax32) : quint32(record.offset));
		directory.append(record.name);
		if (!extra.isEmpty()) {
			Put16(directory, 0x0001);
			Put16(directory, quint16(extra.size()));
			directory.append(extra);
		}
		if (directory.size() >= kChunk && !writeOut(directory)) {
			return FinishResult::Failed;
		}
	}
	if (!writeOut(directory)) {
		return FinishResult::Failed;
	}
	const auto directorySize = _offset - directoryOffset;
	const auto count = quint64(_records.size());
	auto tail = QByteArray();
	if (count >= kMax16
		|| directorySize >= kMax32
		|| directoryOffset >= kMax32) {
		const auto recordOffset = _offset;
		Put32(tail, 0x06064B50);
		Put64(tail, 44);
		Put16(tail, quint16((3 << 8) | 45));
		Put16(tail, 45);
		Put32(tail, 0);
		Put32(tail, 0);
		Put64(tail, count);
		Put64(tail, count);
		Put64(tail, directorySize);
		Put64(tail, directoryOffset);
		Put32(tail, 0x07064B50);
		Put32(tail, 0);
		Put64(tail, recordOffset);
		Put32(tail, 1);
	}
	Put32(tail, 0x06054B50);
	Put16(tail, 0);
	Put16(tail, 0);
	Put16(tail, quint16(std::min(count, kMax16)));
	Put16(tail, quint16(std::min(count, kMax16)));
	Put32(tail, quint32(std::min(directorySize, kMax32)));
	Put32(tail, quint32(std::min(directoryOffset, kMax32)));
	Put16(tail, 0);
	if (!writeOut(tail) || !_file.flush()) {
		return FinishResult::Failed;
	}
	_file.close();
	if (_file.error() != QFileDevice::NoError || _shared->cancelled) {
		return FinishResult::Failed;
	} else if (!ReplaceFile(_part, _path)) {
		_kept = true;
		return FinishResult::Kept;
	}
	_finished = true;
	return FinishResult::Done;
}

[[nodiscard]] QString WriteBytesTo(
		const QString &target,
		const QByteArray &bytes,
		const QDateTime &time,
		Shared &shared) {
	if (shared.cancelled) {
		return QString();
	}
	shared.current = 0;
	auto file = QFile();
	const auto path = OpenNew(file, target);
	if (path.isEmpty()) {
		return QString();
	}
	SkipDownloadRecording(path);
	if (file.write(bytes) != bytes.size() || !file.flush()) {
		file.close();
		QFile::remove(path);
		return QString();
	}
	shared.current += bytes.size();
	if (time.isValid()) {
		file.setFileTime(time, QFileDevice::FileModificationTime);
		file.setFileTime(time, QFileDevice::FileAccessTime);
	}
	file.close();
	return path;
}

[[nodiscard]] QString CopyTo(
		const QString &source,
		const QString &target,
		Shared &shared) {
	if (shared.cancelled) {
		return QString();
	}
	shared.current = 0;
	auto input = QFile(source);
	if (!input.open(QIODevice::ReadOnly)) {
		return QString();
	}
	auto output = QFile();
	const auto path = OpenNew(output, target);
	if (path.isEmpty()) {
		return QString();
	}
	SkipDownloadRecording(path);
	const auto fail = [&] {
		output.close();
		QFile::remove(path);
		return QString();
	};
	auto buffer = QByteArray(kChunk, Qt::Uninitialized);
	while (true) {
		if (shared.cancelled) {
			return fail();
		}
		const auto read = input.read(buffer.data(), kChunk);
		if (read < 0) {
			return fail();
		} else if (!read) {
			break;
		} else if (output.write(buffer.constData(), read) != read) {
			return fail();
		}
		shared.current += read;
	}
	if (!output.flush()) {
		return fail();
	}
	output.close();
	return path;
}

class Writer final {
public:
	Writer(std::shared_ptr<Shared> shared, QString zip, QString staging);
	~Writer();

	[[nodiscard]] WriteResult add(
		const QString &name,
		const QString &local,
		const QByteArray &bytes,
		const QImage &image,
		const QDateTime &time);
	[[nodiscard]] QString save(
		const QString &target,
		const QString &local,
		const QByteArray &bytes,
		const QImage &image,
		const QDateTime &time);
	[[nodiscard]] FinishResult finish();
	[[nodiscard]] QString part() const;
	void setCleanupDone(Fn<void()> callback);

private:
	const std::shared_ptr<Shared> _shared;
	const QString _staging;
	std::optional<ZipWriter> _zip;
	Fn<void()> _cleanupDone;

};

Writer::Writer(std::shared_ptr<Shared> shared, QString zip, QString staging)
: _shared(std::move(shared))
, _staging(std::move(staging)) {
	if (!zip.isEmpty()) {
		_zip.emplace(std::move(zip), _shared);
	}
}

Writer::~Writer() {
	_zip.reset();
	if (!_staging.isEmpty()) {
		QDir(_staging).removeRecursively();
	}
	if (_cleanupDone) {
		_cleanupDone();
	}
}

WriteResult Writer::add(
		const QString &name,
		const QString &local,
		const QByteArray &bytes,
		const QImage &image,
		const QDateTime &time) {
	if (!_zip) {
		return WriteResult::Broken;
	} else if (_shared->cancelled) {
		return WriteResult::Skipped;
	} else if (!local.isEmpty()) {
		return _zip->addFile(name, local, time);
	}
	const auto data = bytes.isEmpty() ? EncodeJpeg(image) : bytes;
	return data.isEmpty()
		? WriteResult::Skipped
		: _zip->addBytes(name, data, time);
}

QString Writer::save(
		const QString &target,
		const QString &local,
		const QByteArray &bytes,
		const QImage &image,
		const QDateTime &time) {
	if (!local.isEmpty()) {
		return CopyTo(local, target, *_shared);
	}
	const auto data = bytes.isEmpty() ? EncodeJpeg(image) : bytes;
	return data.isEmpty()
		? QString()
		: WriteBytesTo(target, data, time, *_shared);
}

FinishResult Writer::finish() {
	return (!_zip || _shared->cancelled)
		? FinishResult::Failed
		: _zip->finish();
}

QString Writer::part() const {
	return _zip ? _zip->part() : QString();
}

void Writer::setCleanupDone(Fn<void()> callback) {
	_cleanupDone = std::move(callback);
}

[[nodiscard]] QString NameKey(const QString &path) {
	return QDir::cleanPath(path).normalized(
		QString::NormalizationForm_C).toCaseFolded();
}

[[nodiscard]] QString UniquePath(
		const QString &path,
		base::flat_set<QString> &used,
		bool checkDisk) {
	const auto taken = [&](const QString &value) {
		return used.contains(NameKey(value))
			|| (checkDisk && QFileInfo::exists(value));
	};
	auto result = path;
	if (used.contains(NameKey(result))) {
		const auto info = QFileInfo(path);
		const auto suffix = info.suffix();
		const auto extension = suffix.isEmpty()
			? QString()
			: ('.' + suffix);
		const auto prefix = path.chopped(extension.size());
		for (auto i = 2; taken(result); ++i) {
			result = prefix + u" (%1)"_q.arg(i) + extension;
		}
	}
	used.emplace(NameKey(result));
	return result;
}

enum class State : uchar {
	Pending,
	Loading,
	Waiting,
	Ready,
	Writing,
	Done,
	Failed,
};

struct Entry {
	Source source;
	std::shared_ptr<Data::PhotoMedia> photoMedia;
	std::shared_ptr<Data::DocumentMedia> documentMedia;
	QString target;
	QString name;
	QString local;
	QByteArray bytes;
	QImage image;
	QDateTime time;
	int64 weight = 1;
	float64 progress = 0.;
	State state = State::Pending;
	int idleTicks = 0;
	bool own = false;
	bool staged = false;
	bool reserved = false;
};

struct BarState {
	bool shown = false;
	bool finished = false;
	TextWithEntities name;
	QImage thumbnail;
	int64 ready = 0;
	int64 total = 0;
	QString path;
	Fn<void()> cancel;
};

[[nodiscard]] rpl::variable<BarState> &Bar() {
	static auto result = rpl::variable<BarState>();
	return result;
}

bool BarVisible = false;

class Job final : public std::enable_shared_from_this<Job> {
public:
	Job(
		std::shared_ptr<ChatHelpers::Show> show,
		not_null<Main::Session*> session,
		Mode mode,
		QString destination,
		QString staging,
		std::vector<Source> sources);

	void start();
	void cancel();

private:
	void plan();
	void tick();
	[[nodiscard]] bool canStartMore(int active) const;
	bool begin(Entry &entry);
	void check(Entry &entry);
	void wait(Entry &entry);
	bool resolvePhoto(Entry &entry);
	bool resolveDocument(Entry &entry);
	void dropReservation(Entry &entry);
	void write(int index);
	void written(int index, const QString &path, bool ok, bool broken);
	void maybeFinish();
	void complete(FinishResult result, const QString &part);
	void fail();
	void sessionGone();
	void cancelLoaders();
	void release();
	void updateBar(bool finished = false);
	void hideBar();
	[[nodiscard]] bool ownsBar() const;
	[[nodiscard]] QImage thumbnail() const;

	const std::shared_ptr<ChatHelpers::Show> _show;
	const base::weak_ptr<Main::Session> _session;
	const Mode _mode;
	const QString _destination;
	const QString _staging;
	const std::shared_ptr<Shared> _shared;
	crl::object_on_queue<Writer> _writer;
	std::vector<Entry> _entries;
	base::Timer _timer;
	std::shared_ptr<Job> _self;
	rpl::lifetime _lifetime;
	QString _lastSaved;
	std::vector<DocumentId> _stagedDocuments;
	int _writing = 0;
	int64 _writingBytes = 0;
	bool _barStarted = false;
	bool _finishing = false;
	bool _ended = false;
	bool _ticking = false;

};

std::weak_ptr<Job> BarOwner;

Job::Job(
	std::shared_ptr<ChatHelpers::Show> show,
	not_null<Main::Session*> session,
	Mode mode,
	QString destination,
	QString staging,
	std::vector<Source> sources)
: _show(std::move(show))
, _session(base::make_weak(session))
, _mode(mode)
, _destination(std::move(destination))
, _staging(std::move(staging))
, _shared(std::make_shared<Shared>())
, _writer(
	std::shared_ptr<Shared>(_shared),
	QString((_mode == Mode::Zip) ? _destination : QString()),
	QString(_staging))
, _timer([=] { tick(); }) {
	_entries.reserve(sources.size());
	for (const auto &source : sources) {
		auto entry = Entry{
			.source = source,
			.time = base::unixtime::parse(source.date),
		};
		if (const auto photo = source.photo) {
			const auto size = photo->imageByteSize(Data::PhotoSize::Large);
			entry.weight = (size > 0) ? int64(size) : kPhotoWeight;
		} else {
			entry.weight = std::max(source.document->size, int64(1));
		}
		_entries.push_back(std::move(entry));
	}
}

void Job::start() {
	const auto session = _session.get();
	if (!session) {
		return;
	}
	_self = shared_from_this();
	plan();
	session->lifetime().add([weak = weak_from_this()] {
		if (const auto strong = weak.lock()) {
			strong->sessionGone();
		}
	});
	session->data().documentLoadProgress(
	) | rpl::on_next([=](not_null<DocumentData*> document) {
		tick();
	}, _lifetime);
	session->downloaderTaskFinished(
	) | rpl::on_next([=] {
		tick();
	}, _lifetime);
	_timer.callEach(kTickInterval);
	tick();
}

void Job::plan() {
	const auto root = (_mode == Mode::Zip) ? _staging : _destination;
	const auto directory = QDir(root);
	auto used = base::flat_set<QString>();
	for (auto &entry : _entries) {
		auto path = QString();
		if (const auto photo = entry.source.photo) {
			path = TemplatedPhotoPath(
				photo,
				entry.source.itemId,
				u".jpg"_q,
				root);
			if (path.isEmpty()) {
				path = filedialogDefaultName(
					u"photo"_q,
					u".jpg"_q,
					root,
					false,
					entry.source.date);
			}
		} else {
			const auto nameItem = FileNameItem(entry.source.itemId);
			path = DocumentFileNameForSave(
				entry.source.document,
				false,
				QString(),
				directory);
		}
		if (path.isEmpty()) {
			entry.state = State::Failed;
			continue;
		}
		entry.target = UniquePath(path, used, _mode == Mode::Folder);
		entry.name = directory.relativeFilePath(entry.target);
		if (entry.name.isEmpty() || entry.name.startsWith(u".."_q)) {
			entry.name = QFileInfo(entry.target).fileName();
		}
	}
}

void Job::tick() {
	if (_ended || _ticking) {
		return;
	}
	_ticking = true;
	const auto guard = gsl::finally([&] { _ticking = false; });
	if (!_session.get()) {
		sessionGone();
		return;
	}
	auto active = 0;
	for (auto &entry : _entries) {
		if (entry.state == State::Loading) {
			check(entry);
			if (entry.state == State::Loading) {
				++active;
			}
		} else if (entry.state == State::Waiting) {
			wait(entry);
		}
	}
	for (auto i = 0; i != int(_entries.size()); ++i) {
		if (_entries[i].state == State::Ready) {
			write(i);
		}
	}
	for (auto i = 0; i != int(_entries.size()); ++i) {
		auto &entry = _entries[i];
		if (!canStartMore(active)) {
			break;
		} else if (entry.state != State::Pending) {
			continue;
		} else if (begin(entry)) {
			++active;
		} else if (entry.state == State::Ready) {
			write(i);
		}
	}
	for (auto &entry : _entries) {
		if (entry.state >= State::Ready) {
			entry.photoMedia = nullptr;
			entry.documentMedia = nullptr;
		}
	}
	updateBar();
	maybeFinish();
}

bool Job::canStartMore(int active) const {
	return (active < kParallel)
		&& (_writing < kMaxQueued)
		&& (_writingBytes < kMaxQueuedBytes);
}

bool Job::resolvePhoto(Entry &entry) {
	const auto media = entry.photoMedia.get();
	if (!media || !media->loaded()) {
		return false;
	}
	const auto video = media->videoContent(Data::PhotoSize::Large);
	entry.bytes = video.isEmpty()
		? media->imageBytes(Data::PhotoSize::Large)
		: video;
	if (entry.bytes.isEmpty()) {
		if (const auto image = media->image(Data::PhotoSize::Large)) {
			entry.image = image->original();
		}
	}
	entry.state = (entry.bytes.isEmpty() && entry.image.isNull())
		? State::Failed
		: State::Ready;
	return true;
}

bool Job::resolveDocument(Entry &entry) {
	const auto document = entry.source.document;
	const auto path = document->filepath(true);
	if (!path.isEmpty()) {
		const auto info = QFileInfo(path);
		const auto target = QFileInfo(entry.target);
		if (_mode == Mode::Folder
			&& (info == target || info.absoluteDir() == target.absoluteDir())) {
			if (info != target) {
				dropReservation(entry);
			}
			entry.reserved = false;
			_lastSaved = path;
			entry.state = State::Done;
			return true;
		}
		dropReservation(entry);
		entry.local = path;
		entry.staged = (_mode == Mode::Zip) && (info == target);
		entry.state = State::Ready;
		return true;
	}
	const auto bytes = entry.documentMedia
		? entry.documentMedia->bytes()
		: QByteArray();
	if (!bytes.isEmpty()) {
		dropReservation(entry);
		entry.bytes = bytes;
		entry.state = State::Ready;
		return true;
	}
	return false;
}

void Job::dropReservation(Entry &entry) {
	if (!entry.reserved) {
		return;
	}
	entry.reserved = false;
	const auto info = QFileInfo(entry.target);
	if (info.exists() && !info.size()) {
		QFile::remove(entry.target);
	}
}

bool Job::begin(Entry &entry) {
	const auto origin = Data::FileOrigin(entry.source.itemId);
	if (const auto photo = entry.source.photo) {
		if (!entry.photoMedia) {
			entry.photoMedia = photo->createMediaView();
		}
		if (resolvePhoto(entry)) {
			return false;
		}
		entry.photoMedia->wanted(Data::PhotoSize::Large, origin);
		if (resolvePhoto(entry)) {
			return false;
		}
		entry.state = State::Loading;
		entry.idleTicks = 0;
		return true;
	}
	const auto document = entry.source.document;
	if (!entry.documentMedia) {
		entry.documentMedia = document->createMediaView();
	}
	if (resolveDocument(entry)) {
		return false;
	} else if (!document->loadingFilePath().isEmpty()) {
		entry.state = State::Waiting;
		return false;
	}
	if (_mode == Mode::Folder) {
		const auto reserved = ReserveFile(entry.target);
		if (reserved.isEmpty()) {
			entry.state = State::Failed;
			return false;
		}
		entry.target = reserved;
		entry.reserved = true;
	} else {
		_stagedDocuments.push_back(document->id);
	}
	SkipDownloadRecording(entry.target);
	entry.own = true;
	entry.state = State::Loading;
	entry.idleTicks = 0;
	document->save(origin, entry.target);
	return true;
}

void Job::check(Entry &entry) {
	if (const auto photo = entry.source.photo) {
		if (resolvePhoto(entry)) {
			return;
		}
		entry.progress = photo->progress();
		if (photo->failed(Data::PhotoSize::Large)
			|| (!photo->loading() && ++entry.idleTicks > kIdleTicks)) {
			entry.state = State::Failed;
		}
		return;
	}
	const auto document = entry.source.document;
	if (document->loading()) {
		entry.progress = document->progress();
		entry.idleTicks = 0;
		return;
	} else if (resolveDocument(entry)) {
		return;
	} else if (document->status == FileDownloadFailed
		|| document->cancelled()
		|| ++entry.idleTicks > kIdleTicks) {
		dropReservation(entry);
		entry.state = State::Failed;
	}
}

void Job::wait(Entry &entry) {
	const auto document = entry.source.document;
	if (document->loading()) {
		entry.progress = document->progress();
	} else if (!resolveDocument(entry)) {
		entry.state = State::Pending;
	}
}

void Job::write(int index) {
	auto &entry = _entries[index];
	entry.state = State::Writing;
	const auto size = entry.bytes.size() + entry.image.sizeInBytes();
	++_writing;
	_writingBytes += size;
	const auto weak = weak_from_this();
	const auto done = [=](const QString &path, bool ok, bool broken) {
		crl::on_main([=] {
			if (const auto strong = weak.lock()) {
				strong->_writingBytes -= size;
				strong->written(index, path, ok, broken);
			}
		});
	};
	if (_mode == Mode::Zip) {
		_writer.with([
			=,
			name = entry.name,
			local = entry.local,
			bytes = entry.bytes,
			image = entry.image,
			time = entry.time,
			staged = entry.staged
		](Writer &writer) {
			const auto result = writer.add(name, local, bytes, image, time);
			if (staged) {
				QFile::remove(local);
			}
			done(
				QString(),
				result == WriteResult::Done,
				result == WriteResult::Broken);
		});
	} else {
		_writer.with([
			=,
			target = entry.target,
			local = entry.local,
			bytes = entry.bytes,
			image = entry.image,
			time = entry.source.photo ? entry.time : QDateTime()
		](Writer &writer) {
			const auto path = writer.save(target, local, bytes, image, time);
			done(path, !path.isEmpty(), false);
		});
	}
	entry.bytes = QByteArray();
	entry.image = QImage();
}

void Job::written(int index, const QString &path, bool ok, bool broken) {
	if (_ended) {
		return;
	}
	--_writing;
	auto &entry = _entries[index];
	entry.state = ok ? State::Done : State::Failed;
	if (ok && _mode == Mode::Folder) {
		entry.target = path;
		_lastSaved = path;
		Platform::File::PostprocessDownloaded(
			QFileInfo(path).absoluteFilePath());
	}
	if (broken) {
		fail();
		return;
	}
	tick();
}

void Job::maybeFinish() {
	if (_ended || _finishing || _writing) {
		return;
	}
	for (const auto &entry : _entries) {
		if (entry.state != State::Done && entry.state != State::Failed) {
			return;
		}
	}
	_finishing = true;
	_timer.cancel();
	if (_mode == Mode::Folder) {
		complete(FinishResult::Done, QString());
		return;
	}
	const auto weak = weak_from_this();
	_writer.with([=](Writer &writer) {
		const auto result = writer.finish();
		const auto part = writer.part();
		crl::on_main([=] {
			if (const auto strong = weak.lock()) {
				strong->complete(result, part);
			}
		});
	});
}

void Job::complete(FinishResult result, const QString &part) {
	if (_ended) {
		return;
	}
	_ended = true;
	_timer.cancel();
	auto saved = 0;
	auto failed = 0;
	for (const auto &entry : _entries) {
		if (entry.state == State::Done) {
			++saved;
		} else {
			++failed;
		}
	}
	const auto zip = (_mode == Mode::Zip);
	if (result == FinishResult::Kept) {
		hideBar();
		_show->showToast({
			.text = Ui::Text::Link(
				Lower(u"Couldn't rename the archive, it was kept as %1"_q)
					.arg(QFileInfo(part).fileName()),
				u"internal:show_saved"_q),
			.filter = [=](const auto ...) {
				File::ShowInFolder(part);
				return false;
			},
		});
		release();
		return;
	} else if (result != FinishResult::Done || !saved) {
		hideBar();
		_show->showToast(Lower(zip
			? u"Couldn't save the file."_q
			: u"Couldn't save the files."_q));
		release();
		return;
	}
	const auto path = zip ? _destination : _lastSaved;
	if (zip) {
		Platform::File::PostprocessDownloaded(
			QFileInfo(path).absoluteFilePath());
	}
	updateBar(true);
	auto folder = QDir(_destination).dirName();
	if (folder.isEmpty()) {
		folder = QDir::toNativeSeparators(_destination);
	}
	auto text = zip
		? Lower(u"Saved %1"_q).arg(QFileInfo(_destination).fileName())
		: Lower(Plural(
			u"Saved %1 file to %2"_q,
			u"Saved %1 files to %2"_q,
			saved)).arg(QString::number(saved), folder);
	if (failed) {
		text += u" ("_q
			+ Lower(Plural(
				u"%1 file wasn't saved"_q,
				u"%1 files weren't saved"_q,
				failed)).arg(failed)
			+ u")"_q;
	}
	_show->showToast({
		.text = Ui::Text::Link(text, u"internal:show_saved"_q),
		.filter = [=](const auto ...) {
			File::ShowInFolder(path);
			return false;
		},
	});
	release();
}

void Job::fail() {
	if (_ended) {
		return;
	}
	_ended = true;
	_timer.cancel();
	_shared->cancelled = true;
	cancelLoaders();
	hideBar();
	_show->showToast(Lower(u"Couldn't save the file."_q));
	release();
}

void Job::cancel() {
	if (_ended) {
		return;
	}
	_ended = true;
	_timer.cancel();
	_shared->cancelled = true;
	if (_session.get()) {
		cancelLoaders();
	}
	hideBar();
	release();
}

void Job::sessionGone() {
	_shared->cancelled = true;
	_entries.clear();
	if (!_ended) {
		_ended = true;
		_timer.cancel();
		hideBar();
		release();
	}
}

void Job::cancelLoaders() {
	for (auto &entry : _entries) {
		const auto document = entry.source.document;
		if (!document || !entry.own || entry.state != State::Loading) {
			continue;
		}
		const auto loading = document->loadingFilePath();
		if (document->loading()
			&& !loading.isEmpty()
			&& NameKey(loading) == NameKey(entry.target)) {
			document->cancel();
		}
		dropReservation(entry);
	}
}

void Job::release() {
	_lifetime.destroy();
	_entries.clear();
	if (!_stagedDocuments.empty()) {
		_writer.with([
			weak = _session,
			ids = base::take(_stagedDocuments)
		](Writer &writer) {
			writer.setCleanupDone([=] {
				crl::on_main(weak, [=] {
					const auto session = weak.get();
					for (const auto id : ids) {
						(void)session->data().document(id)->location(true);
					}
				});
			});
		});
	}
	crl::on_main([keep = std::move(_self)] {});
}

bool Job::ownsBar() const {
	const auto owner = BarOwner.lock();
	return !owner || (owner.get() == this) || owner->_ended;
}

void Job::updateBar(bool finished) {
	if (!ownsBar()) {
		return;
	}
	const auto owner = BarOwner.lock();
	if (!owner || owner.get() != this) {
		BarOwner = weak_from_this();
		_barStarted = false;
	}
	auto total = int64(0);
	auto ready = int64(0);
	auto writing = int64(0);
	for (const auto &entry : _entries) {
		const auto weight = entry.weight;
		total += 2 * weight;
		switch (entry.state) {
		case State::Pending:
		case State::Waiting:
			break;
		case State::Loading:
			ready += int64(weight * std::clamp(entry.progress, 0., 1.));
			break;
		case State::Ready:
			ready += weight;
			break;
		case State::Writing:
			ready += weight;
			writing = std::max(writing, weight);
			break;
		case State::Done:
		case State::Failed:
			ready += 2 * weight;
			break;
		}
	}
	ready += std::min(int64(_shared->current), writing);
	auto state = _barStarted ? Bar().current() : BarState();
	state.shown = true;
	state.finished = finished;
	state.path = (_mode == Mode::Zip) ? _destination : _lastSaved;
	state.total = std::max(total, int64(1));
	state.ready = finished
		? state.total
		: std::min(ready, state.total - 1);
	if (!_barStarted) {
		_barStarted = true;
		const auto count = int(_entries.size());
		state.name = TextWithEntities{ (_mode == Mode::Zip)
			? QFileInfo(_destination).fileName()
			: tr::lng_profile_files(tr::now, lt_count, count) };
		state.cancel = [weak = weak_from_this()] {
			if (const auto strong = weak.lock()) {
				strong->cancel();
			}
		};
		state.thumbnail = thumbnail();
	}
	Bar() = std::move(state);
}

QImage Job::thumbnail() const {
	const auto count = std::min(int(_entries.size()), kThumbnailTries);
	for (auto i = 0; i != count; ++i) {
		const auto &source = _entries[i].source;
		if (const auto photo = source.photo) {
			const auto media = photo->createMediaView();
			if (const auto image = media->thumbnailInline()) {
				return image->original();
			}
		} else if (const auto document = source.document) {
			const auto media = document->createMediaView();
			if (const auto image = media->thumbnailInline()) {
				return image->original();
			}
		}
	}
	return QImage();
}

void Job::hideBar() {
	const auto owner = BarOwner.lock();
	if (!owner || owner.get() == this) {
		Bar() = BarState();
	}
}

[[nodiscard]] QString StartFolder(not_null<Main::Session*> session) {
	const auto remembered = SaveSelectedFolder();
	if (!remembered.isEmpty() && QDir(remembered).exists()) {
		return remembered;
	}
	const auto path = Core::App().settings().downloadPath();
	return QDir::cleanPath((path.isEmpty() || path == FileDialog::Tmp())
		? File::DefaultDownloadPath(session)
		: path);
}

[[nodiscard]] QString ArchiveName(
		not_null<Main::Session*> session,
		const std::vector<Source> &sources) {
	auto title = QString();
	if (!sources.empty()) {
		if (const auto item = session->data().message(
				sources.front().itemId)) {
			const auto peer = item->history()->peer;
			title = peer->isSelf()
				? tr::lng_saved_messages(tr::now)
				: peer->name();
		}
	}
	const auto illegal = u"<>:\"/\\|?*"_q;
	auto clean = QString();
	for (const auto &ch : title) {
		const auto category = ch.category();
		if (ch.unicode() >= 0x20
			&& category != QChar::Other_Control
			&& category != QChar::Other_Format
			&& !illegal.contains(ch)) {
			clean.append(ch);
		}
	}
	if (clean.size() > kMaxTitleLength) {
		clean.truncate(kMaxTitleLength);
		if (clean.back().isHighSurrogate()) {
			clean.chop(1);
		}
	}
	clean = clean.trimmed();
	while (clean.endsWith('.')) {
		clean.chop(1);
	}
	if (clean.isEmpty()) {
		clean = Lower(u"Files"_q);
	}
	return clean
		+ ' '
		+ QDate::currentDate().toString(u"yyyy-MM-dd"_q)
		+ u".zip"_q;
}

[[nodiscard]] QString StagingFolder(const QString &zip) {
	const auto prefix = zip + u".files"_q;
	auto result = prefix;
	for (auto i = 2; QFileInfo::exists(result); ++i) {
		result = prefix + u" (%1)"_q.arg(i);
	}
	return result;
}

void Start(
		std::shared_ptr<ChatHelpers::Show> show,
		not_null<Main::Session*> session,
		Mode mode,
		const QString &destination,
		std::vector<Source> sources) {
	auto staging = QString();
	if (mode == Mode::Zip) {
		staging = StagingFolder(destination);
		if (!QDir().mkpath(staging)) {
			show->showToast(Lower(u"Couldn't save the file."_q));
			return;
		}
	} else if (!QDir().mkpath(destination)) {
		show->showToast(Lower(u"Couldn't save the files."_q));
		return;
	}
	std::make_shared<Job>(
		std::move(show),
		session,
		mode,
		destination,
		staging,
		std::move(sources))->start();
}

void ChooseDestination(
		not_null<Window::SessionController*> controller,
		MessageIdsList ids,
		Mode mode,
		Fn<void()> done) {
	const auto session = &controller->session();
	const auto show = controller->uiShow();
	const auto start = [=](const QString &destination) {
		auto sources = Collect(session, ids);
		if (sources.empty()) {
			return;
		}
		if (done) {
			done();
		}
		Start(show, session, mode, destination, std::move(sources));
	};
	if (mode == Mode::Folder) {
		FileDialog::GetFolder(
			Core::App().getFileDialogParent(),
			tr::lng_download_path_choose(tr::now),
			StartFolder(session),
			crl::guard(controller.get(), [=](const QString &result) {
				if (result.isEmpty()) {
					return;
				}
				const auto folder = QDir::cleanPath(result);
				SetSaveSelectedFolder(folder);
				start(folder);
			}));
		return;
	}
	const auto initial = QDir(StartFolder(session)).filePath(
		ArchiveName(session, Collect(session, ids)));
	FileDialog::GetWritePath(
		Core::App().getFileDialogParent(),
		Lower(u"Save as ZIP"_q),
		u"ZIP archive (*.zip)"_q,
		initial,
		crl::guard(controller.get(), [=](const QString &result) {
			if (result.isEmpty()) {
				return;
			}
			auto path = QDir::cleanPath(result);
			if (QFileInfo(path).suffix().compare(
					u"zip"_q,
					Qt::CaseInsensitive)) {
				path = FreePath(path + u".zip"_q);
			}
			SetSaveSelectedFolder(QFileInfo(path).absolutePath());
			start(path);
		}));
}

void AddActions(
		not_null<Ui::PopupMenu*> menu,
		not_null<Window::SessionController*> controller,
		MessageIdsList ids,
		Fn<void()> done) {
	const auto count = int(Collect(&controller->session(), ids).size());
	if (!count) {
		return;
	}
	const auto weak = base::make_weak(controller);
	const auto choose = [=](Mode mode) {
		if (const auto strong = weak.get()) {
			ChooseDestination(strong, ids, mode, done);
		}
	};
	menu->addAction(
		Lower(Plural(
			u"Save %1 file to folder…"_q,
			u"Save %1 files to folder…"_q,
			count)).arg(count),
		[=] { choose(Mode::Folder); },
		&st::menuIconShowInFolder);
	menu->addAction(
		Lower(Plural(
			u"Save %1 file as ZIP…"_q,
			u"Save %1 files as ZIP…"_q,
			count)).arg(count),
		[=] { choose(Mode::Zip); },
		&st::menuIconArchive);
}

[[nodiscard]] bool InfoSectionSaves(
		not_null<Window::SessionNavigation*> navigation) {
	const auto controller = dynamic_cast<Info::AbstractController*>(
		navigation.get());
	if (!controller) {
		return false;
	}
	const auto section = controller->section();
	if (section.type() == Info::Section::Type::Profile) {
		return true;
	}
	return (section.type() == Info::Section::Type::Media)
		&& (section.mediaType() != Storage::SharedMediaType::Link);
}

[[nodiscard]] MessageIdsList InfoIds(
		not_null<Main::Session*> session,
		const std::vector<Info::SelectedItem> &items) {
	auto result = MessageIdsList();
	result.reserve(items.size());
	for (const auto &item : items) {
		if (item.globalId.sessionUniqueId == session->uniqueId()) {
			result.push_back(item.globalId.itemId);
		}
	}
	return result;
}

} // namespace

bool CanSaveSelected(not_null<HistoryItem*> item) {
	return SaveSelected() && SourceOf(item).has_value();
}

int CountSaveSelected(
		not_null<Main::Session*> session,
		const std::vector<HistoryView::SelectedItem> &items) {
	if (!SaveSelected()) {
		return 0;
	}
	auto result = 0;
	for (const auto &item : items) {
		if (const auto message = session->data().message(item.msgId)) {
			if (SourceOf(message)) {
				++result;
			}
		}
	}
	return result;
}

bool AddSaveSelectedActions(
		not_null<Ui::PopupMenu*> menu,
		not_null<Window::SessionController*> controller,
		const std::vector<HistoryView::SelectedItem> &items,
		not_null<HistoryView::ListWidget*> list) {
	if (!SaveSelected()) {
		return false;
	}
	auto ids = MessageIdsList();
	ids.reserve(items.size());
	for (const auto &item : items) {
		ids.push_back(item.msgId);
	}
	const auto weak = base::make_weak(list);
	AddActions(menu, controller, std::move(ids), [=] {
		if (const auto strong = weak.get()) {
			strong->cancelSelection();
		}
	});
	return true;
}

bool AddSaveSelectedActions(
		not_null<Ui::PopupMenu*> menu,
		not_null<Window::SessionController*> controller,
		const std::vector<not_null<HistoryItem*>> &items,
		not_null<HistoryInner*> list) {
	if (!SaveSelected()) {
		return false;
	}
	auto ids = MessageIdsList();
	ids.reserve(items.size());
	for (const auto &item : items) {
		ids.push_back(item->fullId());
	}
	const auto weak = base::make_weak(list);
	AddActions(menu, controller, std::move(ids), [=] {
		if (const auto strong = weak.get()) {
			strong->clearSelected();
		}
	});
	return true;
}

void ShowSaveSelectedMenu(
		not_null<QWidget*> button,
		not_null<Window::SessionController*> controller,
		const MessageIdsList &ids,
		Fn<void()> done) {
	if (!SaveSelected() || Collect(&controller->session(), ids).empty()) {
		return;
	}
	const auto menu = Ui::CreateChild<Ui::PopupMenu>(
		button.get(),
		st::popupMenuWithIcons);
	AddActions(menu, controller, ids, std::move(done));
	menu->popup(button->mapToGlobal(QPoint(0, button->height())));
}

bool CanSaveSelectedInfoItems(
		not_null<Main::Session*> session,
		const std::vector<Info::SelectedItem> &items) {
	if (!SaveSelected() || items.empty()) {
		return false;
	}
	for (const auto &id : InfoIds(session, items)) {
		if (const auto item = session->data().message(id)) {
			if (SourceOf(item)) {
				return true;
			}
		}
	}
	return false;
}

void ShowSaveSelectedInfoItemsMenu(
		not_null<QWidget*> button,
		not_null<Window::SessionController*> controller,
		const std::vector<Info::SelectedItem> &items,
		Fn<void()> done) {
	ShowSaveSelectedMenu(
		button,
		controller,
		InfoIds(&controller->session(), items),
		std::move(done));
}

bool CanSaveSelectedInInfo(
		not_null<Window::SessionNavigation*> navigation,
		const std::vector<Info::SelectedItem> &items) {
	return InfoSectionSaves(navigation)
		&& CanSaveSelectedInfoItems(&navigation->session(), items);
}

bool AddSaveSelectedInInfoActions(
		not_null<Ui::PopupMenu*> menu,
		not_null<Window::SessionNavigation*> navigation,
		MessageIdsList ids,
		Fn<void()> done) {
	if (!SaveSelected() || !InfoSectionSaves(navigation)) {
		return false;
	}
	AddActions(
		menu,
		navigation->parentController(),
		std::move(ids),
		std::move(done));
	return true;
}

void ShowSaveSelectedInInfoMenu(
		not_null<QWidget*> button,
		not_null<Window::SessionNavigation*> navigation,
		const std::vector<Info::SelectedItem> &items,
		Fn<void()> done) {
	if (!InfoSectionSaves(navigation)) {
		return;
	}
	ShowSaveSelectedMenu(
		button,
		navigation->parentController(),
		InfoIds(&navigation->session(), items),
		std::move(done));
}

rpl::producer<Ui::DownloadBarContent> WithSaveSelectedBarContent(
		rpl::producer<Ui::DownloadBarContent> upstream) {
	return rpl::combine(
		std::move(upstream),
		Bar().value()
	) | rpl::map([](Ui::DownloadBarContent content, const BarState &bar) {
		BarVisible = !content.count && bar.shown;
		if (!BarVisible) {
			return content;
		}
		return Ui::DownloadBarContent{
			.singleName = bar.name,
			.singleThumbnail = bar.thumbnail,
			.count = 1,
			.done = bar.finished ? 1 : 0,
		};
	});
}

rpl::producer<Ui::DownloadBarProgress> WithSaveSelectedBarProgress(
		rpl::producer<Ui::DownloadBarProgress> upstream) {
	return rpl::combine(
		std::move(upstream),
		Bar().value()
	) | rpl::map([](Ui::DownloadBarProgress progress, const BarState &bar) {
		return (progress.total > 0 || !bar.shown)
			? progress
			: Ui::DownloadBarProgress{
				.ready = bar.ready,
				.total = bar.total,
			};
	});
}

bool SaveSelectedBarClicked(
		not_null<Window::SessionController*> controller) {
	if (!BarVisible) {
		return false;
	}
	const auto bar = Bar().current();
	if (bar.finished) {
		Bar() = BarState();
		if (!bar.path.isEmpty()) {
			File::ShowInFolder(bar.path);
		}
		return true;
	}
	const auto cancel = bar.cancel;
	controller->show(Ui::MakeConfirmBox({
		.text = Lower(u"Stop saving the files?"_q),
		.confirmed = [=](Fn<void()> close) {
			if (cancel) {
				cancel();
			}
			close();
		},
		.confirmText = Lower(u"Stop"_q),
	}));
	return true;
}

} // namespace Tele
