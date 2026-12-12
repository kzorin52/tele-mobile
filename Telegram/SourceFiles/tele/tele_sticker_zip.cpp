#include "tele/tele_sticker_zip.h"


#include "base/flat_map.h"
#include "base/timer.h"
#include "base/weak_ptr.h"
#include "base/zlib_help.h"
#include "chat_helpers/compose/compose_show.h"
#include "core/application.h"
#include "core/file_utilities.h"
#include "data/data_document.h"
#include "data/data_document_media.h"
#include "data/data_file_origin.h"
#include "ffmpeg/ffmpeg_frame_generator.h"
#include "lang/lang_keys.h"
#include "lottie/details/lottie_instance.h"
#include "lottie/lottie_common.h"
#include "data/data_session.h"
#include "main/main_session.h"
#include "main/session/session_show.h"
#include "settings/settings_common.h"
#include "window/window_session_controller.h"
#include "tele/tele_file_names.h"
#include "tele/tele_gift_studio_export.h"
#include "tele/tele_gift_studio_widgets.h"
#include "tele/tele_lowercase.h"
#include "tele/tele_options.h"
#include "tele/tele_title_box.h"
#include "tele/tele_title_template.h"
#include "tele/tele_translations.h"
#include "ui/boxes/confirm_box.h"
#include "ui/image/image_prepare.h"
#include "ui/layers/generic_box.h"
#include "ui/text/text_utilities.h"
#include "ui/toast/toast.h"
#include "ui/vertical_list.h"
#include "ui/widgets/checkbox.h"
#include "ui/widgets/fields/input_field.h"
#include "ui/widgets/labels.h"
#include "ui/widgets/popup_menu.h"
#include "ui/wrap/slide_wrap.h"
#include "ui/wrap/vertical_layout.h"
#include "styles/style_layers.h"
#include "styles/style_menu_icons.h"
#include "styles/style_settings.h"
#include "styles/style_widgets.h"

#include <QtCore/QBuffer>
#include <QtCore/QDateTime>
#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QJsonArray>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <QtCore/QSaveFile>
#include <QtGui/QPainter>

#include <atomic>
#include <mutex>
#include <set>

namespace Tele {
namespace {

constexpr auto kParallel = 6;
constexpr auto kWorkers = 2;
constexpr auto kMaxEntries = 60000;
constexpr auto kTickInterval = crl::time(100);
constexpr auto kIdleTicks = 30;
constexpr auto kStallTimeout = 8 * crl::time(1000);
constexpr auto kStallRetries = 3;
constexpr auto kWritingStall = 120 * crl::time(1000);
constexpr auto kMaxNameLength = 80;
constexpr auto kMaxGifFrames = 300;
constexpr auto kLottieCacheBytes = int64(48) * 1024 * 1024;
constexpr auto kVideoCacheBytes = int64(128) * 1024 * 1024;
const auto kDefaultName = u"{number} {emoji}"_q;

enum class Format {
	Original,
	Png,
	Gif,
	Json,
};

struct Settings {
	bool original = true;
	bool png = false;
	bool gif = false;
	bool json = false;
	bool emojiJson = true;
	int side = 256;
	bool transparent = true;
	QColor color = QColor(255, 255, 255);
	QString name = kDefaultName;
};

[[nodiscard]] QString FormatName(Format format) {
	switch (format) {
	case Format::Original: return u"original"_q;
	case Format::Png: return u"png"_q;
	case Format::Gif: return u"gif"_q;
	case Format::Json: return u"json"_q;
	}
	Unexpected("Format in FormatName.");
}

[[nodiscard]] bool GoodSide(int side) {
	return (side == 512) || (side == 256) || (side == 128);
}

[[nodiscard]] bool GoodName(const QString &name) {
	return !name.trimmed().isEmpty()
		&& Titles::Parse(name, Titles::Mode::Stickers).errors.isEmpty();
}

[[nodiscard]] Settings ParseSettings(const QString &text) {
	auto result = Settings();
	if (text.isEmpty()) {
		return result;
	}
	const auto flags = text.section('|', 0, 0);
	result.original = flags.contains('o');
	result.png = flags.contains('p');
	result.gif = flags.contains('g');
	result.json = flags.contains('j');
	result.emojiJson = flags.contains('e');
	const auto side = text.section('|', 1, 1).toInt();
	result.side = GoodSide(side) ? side : 256;
	const auto color = text.section('|', 2, 2);
	const auto parsed = QColor(color);
	result.transparent = !parsed.isValid();
	if (parsed.isValid()) {
		result.color = parsed;
	}
	const auto name = text.section('|', 3);
	result.name = GoodName(name) ? name : kDefaultName;
	if (!result.original && !result.png && !result.gif && !result.json) {
		result.original = true;
	}
	return result;
}

[[nodiscard]] QString SerializeSettings(const Settings &settings) {
	auto flags = QString();
	if (settings.original) {
		flags += 'o';
	}
	if (settings.png) {
		flags += 'p';
	}
	if (settings.gif) {
		flags += 'g';
	}
	if (settings.json) {
		flags += 'j';
	}
	if (settings.emojiJson) {
		flags += 'e';
	}
	return flags
		+ '|' + QString::number(settings.side)
		+ '|' + (settings.transparent
			? u"none"_q
			: settings.color.name())
		+ '|' + settings.name;
}

struct ZipEntry {
	QString name;
	QByteArray data;
};

enum class ItemState {
	Idle,
	Loading,
	Done,
	Failed,
};

struct Item {
	not_null<DocumentData*> document;
	QStringList emoji;
	std::shared_ptr<Data::DocumentMedia> media;
	QByteArray bytes;
	ItemState state = ItemState::Idle;
	int idleTicks = 0;
	float64 progress = -1.;
	crl::time changedAt = 0;
	int retries = 0;
};

class ZipWriter final {
public:
	explicit ZipWriter(QString path) : _path(std::move(path)) {
		const auto now = QDateTime::currentDateTime();
		_time = quint16(
			(now.time().hour() << 11)
			| (now.time().minute() << 5)
			| (now.time().second() / 2));
		_date = quint16(
			(std::max(now.date().year() - 1980, 0) << 9)
			| (now.date().month() << 5)
			| now.date().day());
	}

	[[nodiscard]] bool add(const QString &name, const QByteArray &data) {
		const auto utf8 = name.toUtf8();
		const auto lock = std::lock_guard(_mutex);
		if (_failed) {
			return false;
		} else if (!_file) {
			_file = std::make_unique<QSaveFile>(_path);
			if (!_file->open(QIODevice::WriteOnly)) {
				return fail();
			}
		}
		const auto added = qint64(2 * (utf8.size() + 46))
			+ data.size()
			+ qint64(_directory.size());
		if (_entries >= 65000
			|| qint64(_offset) + added >= qint64(0xFFFFFFFF)) {
			return fail();
		}
		const auto crc = quint32(::crc32(
			0,
			reinterpret_cast<const Bytef*>(data.constData()),
			uInt(data.size())));
		const auto size = quint32(data.size());
		const auto nameSize = quint16(utf8.size());
		auto header = QByteArray();
		Put32(header, 0x04034B50);
		Put16(header, 20);
		Put16(header, 0x0800);
		Put16(header, 0);
		Put16(header, _time);
		Put16(header, _date);
		Put32(header, crc);
		Put32(header, size);
		Put32(header, size);
		Put16(header, nameSize);
		Put16(header, 0);
		header.append(utf8);
		if (_file->write(header) != header.size()
			|| _file->write(data) != data.size()) {
			return fail();
		}
		Put32(_directory, 0x02014B50);
		Put16(_directory, 20);
		Put16(_directory, 20);
		Put16(_directory, 0x0800);
		Put16(_directory, 0);
		Put16(_directory, _time);
		Put16(_directory, _date);
		Put32(_directory, crc);
		Put32(_directory, size);
		Put32(_directory, size);
		Put16(_directory, nameSize);
		Put16(_directory, 0);
		Put16(_directory, 0);
		Put16(_directory, 0);
		Put16(_directory, 0);
		Put32(_directory, 0);
		Put32(_directory, _offset);
		_directory.append(utf8);
		_offset += quint32(header.size()) + size;
		++_entries;
		return true;
	}

	[[nodiscard]] bool finish() {
		const auto lock = std::lock_guard(_mutex);
		if (_failed || !_file || !_entries) {
			return false;
		}
		auto end = QByteArray();
		Put32(end, 0x06054B50);
		Put16(end, 0);
		Put16(end, 0);
		Put16(end, quint16(_entries));
		Put16(end, quint16(_entries));
		Put32(end, quint32(_directory.size()));
		Put32(end, _offset);
		Put16(end, 0);
		if (_file->write(_directory) != _directory.size()
			|| _file->write(end) != end.size()) {
			return fail();
		}
		return _file->commit();
	}

private:
	static void Put16(QByteArray &to, quint16 value) {
		to.append(char(value & 0xFF));
		to.append(char((value >> 8) & 0xFF));
	}
	static void Put32(QByteArray &to, quint32 value) {
		Put16(to, quint16(value & 0xFFFF));
		Put16(to, quint16((value >> 16) & 0xFFFF));
	}

	bool fail() {
		_failed = true;
		if (_file) {
			_file->cancelWriting();
		}
		return false;
	}

	const QString _path;
	std::mutex _mutex;
	std::unique_ptr<QSaveFile> _file;
	QByteArray _directory;
	quint32 _offset = 0;
	int _entries = 0;
	quint16 _time = 0;
	quint16 _date = 0;
	bool _failed = false;

};

[[nodiscard]] QString ExtensionOf(not_null<DocumentData*> document) {
	const auto mime = document->mimeString();
	if (mime == u"application/x-tgsticker"_q) {
		return u"tgs"_q;
	} else if (mime == u"video/webm"_q) {
		return u"webm"_q;
	} else if (mime == u"image/webp"_q) {
		return u"webp"_q;
	}
	const auto suffix = QFileInfo(document->filename()).suffix();
	const auto plain = !suffix.isEmpty()
		&& suffix.size() <= 8
		&& ranges::all_of(suffix, [](QChar ch) {
			return (ch.unicode() < 0x80) && ch.isLetterOrNumber();
		});
	return plain ? suffix.toLower() : u"bin"_q;
}

[[nodiscard]] QString EntryEmoji(const QString &emoji) {
	const auto illegal = u"<>:\"/\\|?*."_q;
	auto result = QString();
	for (const auto &ch : emoji) {
		const auto category = ch.category();
		if (ch.unicode() < 0x20
			|| category == QChar::Other_Control
			|| category == QChar::Other_Format
			|| ch.isSpace()
			|| illegal.contains(ch)) {
			continue;
		}
		result.append(ch);
	}
	if (result.size() > 16) {
		result.truncate(16);
		if (result.back().isHighSurrogate()) {
			result.chop(1);
		}
	}
	return result;
}

[[nodiscard]] bool IsReservedName(const QString &name) {
	const auto base = name.section('.', 0, 0).trimmed().toUpper();
	if (base == u"CON"_q
		|| base == u"PRN"_q
		|| base == u"AUX"_q
		|| base == u"NUL"_q) {
		return true;
	}
	return (base.size() == 4)
		&& (base.startsWith(u"COM"_q) || base.startsWith(u"LPT"_q))
		&& (base[3] >= QChar('1') && base[3] <= QChar('9'));
}

[[nodiscard]] QString CleanName(const QString &name) {
	const auto illegal = u"<>:\"/\\|?*"_q;
	auto result = QString();
	for (const auto &ch : name) {
		const auto category = ch.category();
		if (ch.unicode() < 0x20
			|| category == QChar::Other_Control
			|| category == QChar::Other_Format
			|| illegal.contains(ch)) {
			continue;
		}
		result.append(ch);
	}
	if (result.size() > kMaxNameLength) {
		result.truncate(kMaxNameLength);
		if (result.back().isHighSurrogate()) {
			result.chop(1);
		}
	}
	auto from = 0;
	while (from < result.size()
		&& (result[from] == QChar('.') || result[from].isSpace())) {
		++from;
	}
	auto till = int(result.size());
	while (till > from
		&& (result[till - 1] == QChar('.') || result[till - 1].isSpace())) {
		--till;
	}
	result = result.mid(from, till - from);
	return IsReservedName(result) ? (result + '_') : result;
}

[[nodiscard]] QString ArchiveName(
		const QString &title,
		const QString &shortName) {
	const auto illegal = u"<>:\"/\\|?*"_q;
	auto result = QString();
	for (const auto &ch : title) {
		if (ch.unicode() >= 0x20 && !illegal.contains(ch)) {
			result.append(ch);
		}
	}
	result = result.trimmed();
	while (result.endsWith('.')) {
		result.chop(1);
	}
	if (result.isEmpty()) {
		result = shortName.isEmpty() ? u"stickers"_q : shortName;
	}
	return result;
}

struct NameInput {
	int index = 0;
	int count = 0;
	QStringList emoji;
	QString id;
	QString set;
	QString title;
	Format format = Format::Original;
};

[[nodiscard]] QString NumberOf(const NameInput &input) {
	return QString::number(input.index).rightJustified(
		QString::number(input.count).size(),
		'0');
}

[[nodiscard]] QString RenderName(
		const QString &source,
		const NameInput &input) {
	const auto number = NumberOf(input);
	auto name = QString();
	const auto parsed = Titles::Parse(source, Titles::Mode::Stickers);
	if (parsed.errors.isEmpty()) {
		const auto emojis = [&] {
			auto result = QString();
			for (const auto &value : input.emoji) {
				result += EntryEmoji(value);
			}
			return result;
		};
		const auto resolve = [&](const Titles::Token &token)
		-> std::optional<QString> {
			const auto &key = token.name;
			if (key == u"number"_q) {
				return number;
			} else if (key == u"index"_q) {
				return QString::number(input.index);
			} else if (key == u"emoji"_q) {
				return input.emoji.isEmpty()
					? QString()
					: EntryEmoji(input.emoji.front());
			} else if (key == u"emojis"_q) {
				return emojis();
			} else if (key == u"id"_q) {
				return input.id;
			} else if (key == u"set"_q) {
				return CleanName(input.set);
			} else if (key == u"title"_q) {
				return CleanName(input.title);
			} else if (key == u"format"_q) {
				return FormatName(input.format);
			}
			return std::nullopt;
		};
		name = Titles::Render(parsed.tokens, resolve).value_or(QString());
	}
	name = CleanName(name);
	return name.isEmpty() ? CleanName(number) : name;
}

[[nodiscard]] QByteArray ReadBytes(Item &item) {
	if (item.media) {
		if (const auto bytes = item.media->bytes(); !bytes.isEmpty()) {
			return bytes;
		}
	}
	const auto path = item.document->filepath(true);
	if (!path.isEmpty()) {
		auto file = QFile(path);
		if (file.open(QIODevice::ReadOnly)) {
			return file.readAll();
		}
	}
	return QByteArray();
}

[[nodiscard]] QImage Fitted(QImage image, int side) {
	if (image.isNull()) {
		return QImage();
	}
	image = image.convertToFormat(QImage::Format_ARGB32_Premultiplied);
	const auto scaled = image.scaled(
		QSize(side, side),
		Qt::KeepAspectRatio,
		Qt::SmoothTransformation);
	auto result = QImage(side, side, QImage::Format_ARGB32_Premultiplied);
	result.fill(Qt::transparent);
	auto p = QPainter(&result);
	p.drawImage(
		(side - scaled.width()) / 2,
		(side - scaled.height()) / 2,
		scaled);
	p.end();
	return result;
}

[[nodiscard]] std::unique_ptr<Lottie::Instance> MakeLottie(
		const QByteArray &bytes) {
	const auto json = Images::UnpackGzip(bytes);
	if (json.isEmpty()) {
		return nullptr;
	}
	auto result = Lottie::Instance::Create(Lottie::ReadUtf8(json), nullptr);
	return (result && result->framesCount() > 0 && !result->size().isEmpty())
		? std::move(result)
		: nullptr;
}

[[nodiscard]] QImage WithBackground(QImage frame, const Settings &settings) {
	if (frame.isNull() || settings.transparent) {
		return frame;
	}
	auto result = QImage(frame.size(), QImage::Format_ARGB32_Premultiplied);
	result.fill(settings.color);
	auto p = QPainter(&result);
	p.drawImage(0, 0, frame);
	p.end();
	return result;
}

[[nodiscard]] QImage FirstFrame(
		const QString &kind,
		const QByteArray &bytes,
		int side) {
	if (kind == u"tgs"_q) {
		const auto lottie = MakeLottie(bytes);
		if (!lottie) {
			return QImage();
		}
		auto result = QImage(side, side, QImage::Format_ARGB32_Premultiplied);
		result.fill(Qt::transparent);
		lottie->renderToPrepared(result, 0);
		return result;
	} else if (kind == u"webm"_q) {
		auto generator = FFmpeg::FrameGenerator(bytes);
		return Fitted(
			generator.renderNext(
				QImage(),
				QSize(side, side),
				Qt::KeepAspectRatio).image,
			side);
	}
	return Fitted(Images::Read({ .content = bytes }).image, side);
}

struct Frames {
	int count = 0;
	double fps = 0.;
	std::function<QImage(int)> frame;
};

[[nodiscard]] std::optional<Frames> LottieFrames(
		const QByteArray &bytes,
		int side) {
	auto lottie = MakeLottie(bytes);
	if (!lottie) {
		return std::nullopt;
	}
	const auto count = std::min(lottie->framesCount(), kMaxGifFrames);
	const auto fps = lottie->frameRate();
	if (count <= 0 || fps <= 0.) {
		return std::nullopt;
	}
	const auto render = [](Lottie::Instance &instance, int side, int index) {
		auto result = QImage(side, side, QImage::Format_ARGB32_Premultiplied);
		result.fill(Qt::transparent);
		instance.renderToPrepared(result, index);
		return result;
	};
	if (int64(count) * side * side * 4 <= kLottieCacheBytes) {
		auto cache = std::make_shared<std::vector<QImage>>();
		cache->reserve(count);
		for (auto i = 0; i != count; ++i) {
			cache->push_back(render(*lottie, side, i));
		}
		return Frames{
			.count = count,
			.fps = fps,
			.frame = [=](int index) { return (*cache)[index]; },
		};
	}
	const auto shared = std::shared_ptr<Lottie::Instance>(std::move(lottie));
	return Frames{
		.count = count,
		.fps = fps,
		.frame = [=](int index) {
			return render(*shared, side, index);
		},
	};
}

[[nodiscard]] std::optional<Frames> VideoFrames(
		const QByteArray &bytes,
		int side) {
	auto generator = FFmpeg::FrameGenerator(bytes);
	const auto limit = int(std::min<int64>(
		kMaxGifFrames,
		kVideoCacheBytes / (int64(side) * side * 4)));
	auto cache = std::make_shared<std::vector<QImage>>();
	auto total = crl::time(0);
	while (int(cache->size()) < limit) {
		auto frame = generator.renderNext(
			QImage(),
			QSize(side, side),
			Qt::KeepAspectRatio);
		if (frame.image.isNull()) {
			break;
		}
		cache->push_back(Fitted(std::move(frame.image), side));
		total += std::max(frame.duration, crl::time(1));
		if (frame.last) {
			break;
		}
	}
	if (cache->empty() || total <= 0) {
		return std::nullopt;
	}
	return Frames{
		.count = int(cache->size()),
		.fps = cache->size() * 1000. / total,
		.frame = [=](int index) { return (*cache)[index]; },
	};
}

[[nodiscard]] QByteArray EncodeGif(
		const Frames &frames,
		const Settings &settings,
		Fn<bool()> alive) {
	const auto size = QSize(settings.side, settings.side);
	const auto matte = settings.transparent
		? QColor(255, 255, 255)
		: settings.color;
	auto base = QImage(size, QImage::Format_ARGB32_Premultiplied);
	if (settings.transparent) {
		auto visible = std::vector<bool>(size.width() * size.height());
		for (auto i = 0; i != frames.count; ++i) {
			const auto image = frames.frame(i);
			for (auto y = 0; y != size.height(); ++y) {
				const auto line = reinterpret_cast<const uint32*>(
					image.constScanLine(y));
				for (auto x = 0; x != size.width(); ++x) {
					if ((line[x] >> 24) >= 0x80) {
						visible[y * size.width() + x] = true;
					}
				}
			}
			if (alive && !alive()) {
				return QByteArray();
			}
		}
		for (auto y = 0; y != size.height(); ++y) {
			const auto line = reinterpret_cast<uint32*>(base.scanLine(y));
			for (auto x = 0; x != size.width(); ++x) {
				line[x] = visible[y * size.width() + x]
					? 0xFF000000U
						| (uint32(matte.red()) << 16)
						| (uint32(matte.green()) << 8)
						| uint32(matte.blue())
					: 0U;
			}
		}
	} else {
		base.fill(matte);
	}
	const auto composed = [&](int index) {
		auto result = QImage(size, QImage::Format_ARGB32_Premultiplied);
		result.fill(matte);
		auto p = QPainter(&result);
		p.drawImage(0, 0, frames.frame(index));
		p.end();
		return result;
	};
	return GiftStudio::EncodeGifSequence(
		base,
		QRect(QPoint(), size),
		frames.count,
		frames.fps,
		composed,
		std::move(alive)).bytes;
}

struct Output {
	Format format = Format::Original;
	QString path;
};

struct WorkItem {
	QByteArray bytes;
	QString kind;
	std::vector<Output> outputs;
};

struct Shared {
	explicit Shared(QString path) : zip(std::move(path)) {
	}

	ZipWriter zip;
	std::vector<WorkItem> items;
	QByteArray listing;
	Settings settings;
	std::atomic<int> next = 0;
	std::atomic<int> done = 0;
	std::atomic<int> failed = 0;
	std::atomic<int> running = 0;
	std::atomic<bool> cancelled = false;
	std::atomic<bool> finished = false;
	std::atomic<bool> saved = false;
};

void ProcessOutput(
		Shared &shared,
		const WorkItem &item,
		const Output &output) {
	const auto &settings = shared.settings;
	const auto alive = [&] { return !shared.cancelled.load(); };
	auto data = QByteArray();
	switch (output.format) {
	case Format::Original:
		data = item.bytes;
		break;
	case Format::Json:
		data = Images::UnpackGzip(item.bytes);
		break;
	case Format::Png: {
		const auto frame = WithBackground(
			FirstFrame(item.kind, item.bytes, settings.side),
			settings);
		if (!frame.isNull()) {
			auto buffer = QBuffer(&data);
			buffer.open(QIODevice::WriteOnly);
			if (!frame.save(&buffer, "PNG")) {
				data = QByteArray();
			}
		}
	} break;
	case Format::Gif: {
		const auto frames = (item.kind == u"tgs"_q)
			? LottieFrames(item.bytes, settings.side)
			: VideoFrames(item.bytes, settings.side);
		if (frames) {
			data = EncodeGif(*frames, settings, alive);
		}
	} break;
	}
	if (shared.cancelled) {
		return;
	} else if (data.isEmpty() || !shared.zip.add(output.path, data)) {
		++shared.failed;
	}
}

void RunWorker(const std::shared_ptr<Shared> &shared) {
	const auto count = int(shared->items.size());
	while (!shared->cancelled) {
		const auto index = shared->next++;
		if (index >= count) {
			break;
		}
		const auto &item = shared->items[index];
		for (const auto &output : item.outputs) {
			if (shared->cancelled) {
				break;
			}
			ProcessOutput(*shared, item, output);
		}
		++shared->done;
	}
	if (--shared->running == 0) {
		auto ok = !shared->cancelled;
		if (ok && !shared->listing.isEmpty()) {
			ok = shared->zip.add(u"emoji.json"_q, shared->listing);
		}
		shared->saved = ok && shared->zip.finish();
		shared->finished = true;
	}
}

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
		StickerZipSet set,
		Settings settings,
		QString path);

	void start();
	void cancel();

private:
	void tick();
	void tickItems();
	void beginWriting();
	void complete();
	void release();
	void updateBar(bool finished = false);
	void hideBar();
	[[nodiscard]] int downloaded() const;

	const std::shared_ptr<ChatHelpers::Show> _show;
	const base::weak_ptr<Main::Session> _session;
	const StickerZipSet _set;
	const Settings _settings;
	const QString _path;
	std::vector<Item> _items;
	std::shared_ptr<Shared> _shared;
	base::Timer _timer;
	std::shared_ptr<Job> _self;
	rpl::lifetime _lifetime;
	crl::time _writingProgressAt = 0;
	int _writingProgress = -1;
	bool _writing = false;
	bool _ended = false;
	bool _ticking = false;

};

Job::Job(
	std::shared_ptr<ChatHelpers::Show> show,
	StickerZipSet set,
	Settings settings,
	QString path)
: _show(std::move(show))
, _session(base::make_weak(&_show->session()))
, _set(std::move(set))
, _settings(std::move(settings))
, _path(std::move(path))
, _timer([=] { tick(); }) {
	_items.reserve(_set.items.size());
	for (const auto &entry : _set.items) {
		_items.push_back({
			.document = entry.document,
			.emoji = entry.emoji,
			.media = entry.document->createMediaView(),
		});
	}
}

void Job::start() {
	_self = shared_from_this();
	_show->session().data().documentLoadProgress(
	) | rpl::on_next([=](not_null<DocumentData*> document) {
		if (!_writing && !_ended) {
			tick();
		}
	}, _lifetime);
	updateBar();
	_timer.callEach(kTickInterval);
}

int Job::downloaded() const {
	auto result = 0;
	for (const auto &item : _items) {
		if (item.state == ItemState::Done
			|| item.state == ItemState::Failed) {
			++result;
		}
	}
	return result;
}

void Job::updateBar(bool finished) {
	auto bytes = int64(0);
	auto loaded = int64(0);
	for (const auto &item : _items) {
		const auto size = std::max(int64(item.document->size), int64(1));
		bytes += size;
		if (item.state == ItemState::Done
			|| item.state == ItemState::Failed) {
			loaded += size;
		} else if (item.state == ItemState::Loading) {
			loaded += int64(size * std::clamp(
				item.document->progress(),
				0.,
				1.));
		}
	}
	auto state = Bar().current();
	state.shown = true;
	state.finished = finished;
	state.path = _path;
	state.total = 2 * bytes;
	auto written = int64(0);
	if (_writing && !_items.empty()) {
		const auto count = int64(_shared->items.size());
		const auto done = std::min(int64(_shared->done.load()), count);
		written = count ? int64(bytes * 0.98 * done / count) : 0;
	}
	state.ready = finished
		? state.total
		: (loaded + written);
	if (state.name.text.isEmpty() || !state.cancel) {
		state.name = TextWithEntities{
			QFileInfo(_path).fileName(),
		};
		state.cancel = [weak = std::weak_ptr<Job>(shared_from_this())] {
			if (const auto strong = weak.lock()) {
				strong->cancel();
			}
		};
		state.thumbnail = QImage();
		if (!_items.empty()) {
			if (const auto media = _items.front().media) {
				if (const auto inlined = media->thumbnailInline()) {
					state.thumbnail = inlined->original();
				}
			}
		}
	}
	Bar() = std::move(state);
}

void Job::hideBar() {
	Bar() = BarState();
}

void Job::tick() {
	if (_ended || _ticking) {
		return;
	}
	_ticking = true;
	const auto guard = gsl::finally([&] { _ticking = false; });
	tickItems();
}

void Job::tickItems() {
	if (!_session.get()) {
		cancel();
		return;
	} else if (_writing) {
		const auto done = int(_shared->done);
		const auto now = crl::now();
		if (done != _writingProgress) {
			_writingProgress = done;
			_writingProgressAt = now;
		} else if (!_shared->finished
			&& now - _writingProgressAt > kWritingStall) {
			_shared->cancelled = true;
			_ended = true;
			_timer.cancel();
			hideBar();
			_show->showToast(Lower(u"Couldn't save the file."_q));
			release();
			return;
		}
		updateBar();
		if (_shared->finished) {
			complete();
		}
		return;
	}
	const auto now = crl::now();
	auto active = 0;
	auto pending = 0;
	for (auto &item : _items) {
		if (item.state == ItemState::Loading) {
			item.bytes = ReadBytes(item);
			if (!item.bytes.isEmpty()) {
				item.state = ItemState::Done;
				continue;
			}
			const auto document = item.document;
			const auto progress = document->progress();
			if (progress != item.progress) {
				item.progress = progress;
				item.changedAt = now;
			}
			const auto failedStatus = (document->status == FileDownloadFailed);
			const auto cancelled = document->cancelled();
			const auto idle = !document->loading()
				&& (++item.idleTicks > kIdleTicks);
			const auto stalled = document->loading()
				&& (now - item.changedAt > kStallTimeout);
			if (failedStatus || cancelled || idle || stalled) {
				LOG(("Tele ZIP: %1 id=%2 retries=%3").arg(
					stalled
						? u"stalled"_q
						: failedStatus
						? u"failed"_q
						: cancelled
						? u"cancelled"_q
						: u"idle"_q,
					QString::number(item.document->id),
					QString::number(item.retries)));
				if (document->loading()) {
					document->cancel();
				}
				if (stalled && item.retries < kStallRetries) {
					++item.retries;
					item.state = ItemState::Idle;
					++pending;
					continue;
				}
				item.state = ItemState::Failed;
			} else {
				++active;
			}
		} else if (item.state == ItemState::Idle) {
			++pending;
		}
	}
	for (auto &item : _items) {
		if (!pending || active >= kParallel) {
			break;
		} else if (item.state != ItemState::Idle) {
			continue;
		}
		--pending;
		item.bytes = ReadBytes(item);
		if (!item.bytes.isEmpty()) {
			item.state = ItemState::Done;
			continue;
		}
		item.state = ItemState::Loading;
		item.changedAt = now;
		item.progress = -1.;
		item.document->resetCancelled();
		item.document->save(item.document->stickerSetOrigin(), QString());
		++active;
	}
	updateBar();
	if (!active && !pending) {
		beginWriting();
	}
}

void Job::beginWriting() {
	_timer.cancel();
	auto formats = 0;
	for (const auto flag : {
		_settings.original,
		_settings.png,
		_settings.gif,
		_settings.json,
	}) {
		formats += flag ? 1 : 0;
	}
	const auto nested = (formats > 1);
	const auto count = int(_items.size());
	auto shared = std::make_shared<Shared>(_path);
	shared->settings = _settings;
	auto taken = std::set<QString>();
	auto unreadable = 0;
	auto listing = QJsonArray();
	for (auto i = 0; i != count; ++i) {
		const auto &item = _items[i];
		if (item.state != ItemState::Done) {
			++unreadable;
			continue;
		}
		const auto kind = ExtensionOf(item.document);
		auto work = WorkItem{ .bytes = item.bytes, .kind = kind };
		const auto plan = [&](
				Format format,
				const QString &extension,
				const QString &folder) {
			const auto name = RenderName(_settings.name, {
				.index = i + 1,
				.count = count,
				.emoji = item.emoji,
				.id = QString::number(item.document->id),
				.set = _set.shortName,
				.title = _set.title,
				.format = format,
			});
			const auto prefix = nested ? (folder + '/') : QString();
			auto path = prefix + name + '.' + extension;
			for (auto n = 2; !taken.emplace(path.toLower()).second; ++n) {
				path = prefix + name + u" (%1)."_q.arg(n) + extension;
			}
			work.outputs.push_back({ format, std::move(path) });
		};
		if (_settings.original) {
			plan(Format::Original, kind, u"original"_q);
		}
		if (_settings.png) {
			plan(Format::Png, u"png"_q, u"png"_q);
		}
		if (_settings.gif && (kind == u"tgs"_q || kind == u"webm"_q)) {
			plan(Format::Gif, u"gif"_q, u"gif"_q);
		}
		if (_settings.json && kind == u"tgs"_q) {
			plan(Format::Json, u"json"_q, u"json"_q);
		}
		if (work.outputs.empty()) {
			continue;
		}
		auto emoji = QJsonArray();
		for (const auto &value : item.emoji) {
			emoji.push_back(value);
		}
		listing.push_back(QJsonObject{
			{ u"file"_q, work.outputs.front().path },
			{ u"emoji"_q, emoji },
			{ u"id"_q, QString::number(item.document->id) },
		});
		shared->items.push_back(std::move(work));
	}
	if (shared->items.empty() || taken.size() >= kMaxEntries) {
		_ended = true;
		hideBar();
		_show->showToast(Lower(u"Couldn't download the stickers."_q));
		release();
		return;
	}
	if (_settings.emojiJson) {
		shared->listing = QJsonDocument(listing).toJson();
	}
	shared->failed = unreadable;
	_shared = shared;
	_writing = true;
	_writingProgressAt = crl::now();
	const auto workers = std::min(kWorkers, int(shared->items.size()));
	shared->running = workers;
	for (auto i = 0; i != workers; ++i) {
		crl::async([=] {
			RunWorker(shared);
		});
	}
	_timer.callEach(kTickInterval);
}

void Job::complete() {
	_timer.cancel();
	_ended = true;
	const auto failed = int(_shared->failed);
	if (!_shared->saved) {
		hideBar();
		_show->showToast(Lower(u"Couldn't save the file."_q));
	} else {
		updateBar(true);
		const auto path = _path;
		auto text = Lower(u"Saved %1"_q).arg(QFileInfo(path).fileName());
		if (failed) {
			text += u" ("_q
				+ Lower(Plural(
					u"%1 file wasn't downloaded"_q,
					u"%1 files weren't downloaded"_q,
					failed)).arg(failed)
				+ u")"_q;
		}
		_show->showToast({
			.text = Ui::Text::Link(text, u"internal:show_zip"_q),
			.filter = [=](const auto ...) {
				File::ShowInFolder(path);
				return false;
			},
		});
	}
	release();
}

void Job::cancel() {
	if (_ended) {
		return;
	}
	_ended = true;
	_timer.cancel();
	if (_shared) {
		_shared->cancelled = true;
	}
	hideBar();
	release();
}

void Job::release() {
	_lifetime.destroy();
	crl::on_main([keep = std::move(_self)] {});
}

class Preview final {
public:
	explicit Preview(const StickerZipSet &set) {
		if (!set.items.empty()) {
			const auto &first = set.items.front();
			_emoji = first.emoji;
			_id = QString::number(first.document->id);
		}
		_set = set.shortName;
		_title = set.title;
		_count = int(set.items.size());
	}

	[[nodiscard]] QString text(const QString &source) const {
		return RenderName(source, {
			.index = 1,
			.count = std::max(_count, 1),
			.emoji = _emoji,
			.id = _id,
			.set = _set,
			.title = _title,
			.format = Format::Original,
		});
	}

private:
	QStringList _emoji;
	QString _id;
	QString _set;
	QString _title;
	int _count = 0;

};

[[nodiscard]] std::vector<TemplateGroup> NameGroups() {
	return {
		{ u"Sticker"_q, {
			{ u"number"_q, { QString() } },
			{ u"index"_q, { QString() } },
			{ u"emoji"_q, { QString() } },
			{ u"emojis"_q, { QString() } },
			{ u"id"_q, { QString() } },
		} },
		{ u"Set"_q, {
			{ u"set"_q, { QString(), u"|lower"_q } },
			{ u"title"_q, { QString(), u"|lower"_q, u"|max:30"_q } },
			{ u"format"_q, { QString(), u"|upper"_q } },
		} },
	};
}

[[nodiscard]] std::vector<QString> NamePresets() {
	return {
		kDefaultName,
		u"{number}"_q,
		u"{set}_{number}"_q,
		u"{emoji} {number}"_q,
		u"{title} {number}"_q,
		u"{number} {emojis}"_q,
	};
}

enum class Side {
	Large = 512,
	Medium = 256,
	Small = 128,
};

enum class Background {
	Transparent,
	Colour,
};

void SettingsBox(
		not_null<Ui::GenericBox*> box,
		std::shared_ptr<ChatHelpers::Show> show,
		const StickerZipSet &set,
		bool hasGif,
		bool hasJson,
		Settings current,
		Fn<void(Settings)> done) {
	box->setTitle(rpl::single(Lower(u"Download as ZIP"_q)));
	const auto state = box->lifetime().make_state<Settings>(current);
	state->gif = state->gif && hasGif;
	state->json = state->json && hasJson;
	if (!state->original && !state->png && !state->gif && !state->json) {
		state->original = true;
	}
	const auto container = box->verticalLayout();
	const auto optionMargins = QMargins(
		st::boxPadding.left() + st::boxOptionListPadding.left(),
		0,
		st::boxPadding.right(),
		st::boxOptionListSkip);

	Ui::AddSubsectionTitle(container, rpl::single(Lower(u"Include"_q)));
	Ui::AddSkip(container, st::boxOptionListPadding.top());
	const auto locked = box->lifetime().make_state<bool>(false);
	const auto boxes = box->lifetime().make_state<
		std::vector<std::pair<Ui::Checkbox*, bool*>>>();
	const auto addInclude = [&](const QString &text, bool *flag) {
		const auto check = container->add(
			object_ptr<Ui::Checkbox>(
				container,
				text,
				*flag,
				st::defaultBoxCheckbox),
			optionMargins);
		boxes->push_back({ check, flag });
		check->checkedChanges(
		) | rpl::on_next([=](bool checked) {
			if (*locked) {
				return;
			}
			*flag = checked;
			auto any = false;
			for (const auto &entry : *boxes) {
				any = any || *entry.second;
			}
			if (!any) {
				*locked = true;
				*flag = true;
				check->setChecked(true);
				*locked = false;
			}
		}, check->lifetime());
	};
	addInclude(
		Lower(u"Original files (.webp, .tgs, .webm)"_q),
		&state->original);
	addInclude(Lower(u"PNG, first frame"_q), &state->png);
	if (hasGif) {
		addInclude(Lower(u"Animated GIF"_q), &state->gif);
	}
	if (hasJson) {
		addInclude(Lower(u"Lottie JSON (.tgs)"_q), &state->json);
	}

	Ui::AddDivider(container);
	Ui::AddSkip(container);
	Ui::AddSubsectionTitle(container, rpl::single(Lower(u"Size"_q)));
	Ui::AddSkip(container, st::boxOptionListPadding.top());
	const auto size = std::make_shared<Ui::RadioenumGroup<Side>>(
		Side(state->side));
	for (const auto side : { Side::Large, Side::Medium, Side::Small }) {
		container->add(
			object_ptr<Ui::Radioenum<Side>>(
				container,
				size,
				side,
				QString::number(int(side)) + u" px"_q,
				st::defaultBoxCheckbox),
			optionMargins);
	}

	Ui::AddDivider(container);
	Ui::AddSkip(container);
	Ui::AddSubsectionTitle(container, rpl::single(Lower(u"Background"_q)));
	Ui::AddSkip(container, st::boxOptionListPadding.top());
	const auto background = std::make_shared<Ui::RadioenumGroup<Background>>(
		state->transparent ? Background::Transparent : Background::Colour);
	container->add(
		object_ptr<Ui::Radioenum<Background>>(
			container,
			background,
			Background::Transparent,
			Lower(u"Transparent"_q),
			st::defaultBoxCheckbox),
		optionMargins);
	container->add(
		object_ptr<Ui::Radioenum<Background>>(
			container,
			background,
			Background::Colour,
			Lower(u"Colour"_q),
			st::defaultBoxCheckbox),
		QMargins(
			optionMargins.left(),
			0,
			optionMargins.right(),
			0));
	const auto colorWrap = container->add(
		object_ptr<Ui::SlideWrap<Ui::VerticalLayout>>(
			container,
			object_ptr<Ui::VerticalLayout>(container)));
	const auto swatch = colorWrap->entity()->add(
		object_ptr<GiftStudio::ColorSwatch>(
			colorWrap,
			Lower(u"Background"_q)),
		QMargins(
			st::boxPadding.left() + st::boxOptionListPadding.left(),
			st::boxOptionListSkip / 2,
			st::boxPadding.right(),
			0));
	swatch->resize(swatch->width(), st::defaultLightButton.height);
	swatch->setColor(state->color);
	swatch->setClickedCallback([=] {
		show->showBox(Box(
			GiftStudio::ColorPickerBox,
			Lower(u"Background"_q),
			state->color,
			[=](QColor color) {
				state->color = color;
				swatch->setColor(color);
				background->setValue(Background::Colour);
			}));
	});
	colorWrap->toggle(!state->transparent, anim::type::instant);
	background->setChangedCallback([=](Background value) {
		colorWrap->toggle(
			(value == Background::Colour),
			anim::type::normal);
	});
	Ui::AddSkip(container, st::boxOptionListSkip);
	if (hasGif) {
		Ui::AddDividerText(
			container,
			rpl::single(Lower(u"A GIF can only hide or show each pixel."_q)));
	} else {
		Ui::AddDivider(container);
	}

	Ui::AddSkip(container);
	Ui::AddSubsectionTitle(container, rpl::single(Lower(u"File names"_q)));
	const auto name = box->lifetime().make_state<rpl::variable<QString>>(
		state->name);
	const auto formatter = std::make_shared<Preview>(set);
	::Settings::AddButtonWithLabel(
		container,
		rpl::single(Lower(u"Template"_q)),
		name->value(),
		st::settingsButtonNoIcon
	)->setClickedCallback([=] {
		show->showBox(Box(TemplateBox, TemplateBoxArgs{
			.title = Lower(u"File names"_q),
			.initial = state->name,
			.defaultValue = kDefaultName,
			.mode = Titles::Mode::Stickers,
			.groups = NameGroups(),
			.presets = NamePresets(),
			.hint = Lower(u"Click a variable to insert it, right-click it "
				"for other forms. The extension is added automatically. "
				"[ \u2026 ] hides its part when a variable inside is empty, "
				"doubled brackets are literal."_q),
			.preview = [=](const QString &source) {
				return formatter->text(source);
			},
			.value = [=](const QString &token) {
				auto value = formatter->text(token);
				return value;
			},
			.save = [=](QString text) {
				state->name = text;
				*name = text;
			},
		}));
	});
	Ui::AddSkip(container);
	Ui::AddDivider(container);
	Ui::AddSkip(container, st::boxOptionListSkip);
	const auto emojiJson = container->add(
		object_ptr<Ui::Checkbox>(
			container,
			Lower(u"Include emoji.json"_q),
			state->emojiJson,
			st::defaultBoxCheckbox),
		optionMargins);

	const auto submit = [=] {
		auto result = *state;
		result.side = int(size->current());
		result.transparent = (background->current()
			== Background::Transparent);
		result.emojiJson = emojiJson->checked();
		box->closeBox();
		done(result);
	};
	box->addButton(rpl::single(Lower(u"Download"_q)), submit);
	box->addButton(tr::lng_cancel(), [=] {
		box->closeBox();
	});
}

struct SingleSave {
	SingleSave(
		std::weak_ptr<Main::SessionShow> show,
		not_null<DocumentData*> document,
		Format format,
		QString path)
	: show(std::move(show))
	, document(document)
	, media(document->createMediaView())
	, format(format)
	, path(std::move(path)) {
	}

	std::weak_ptr<Main::SessionShow> show;
	not_null<DocumentData*> document;
	std::shared_ptr<Data::DocumentMedia> media;
	Format format = Format::Original;
	QString path;
	base::Timer timer;
	float64 progress = -1.;
	crl::time changedAt = 0;
	int idleTicks = 0;
	int retries = 0;
	bool done = false;
};

using SingleSaves = std::vector<std::shared_ptr<SingleSave>>;

[[nodiscard]] SingleSaves &SavesOf(not_null<Main::Session*> session) {
	static auto map = base::flat_map<not_null<Main::Session*>, SingleSaves*>();
	if (const auto i = map.find(session); i != end(map)) {
		return *i->second;
	}
	const auto list = session->lifetime().make_state<SingleSaves>();
	session->lifetime().add([=] {
		map.remove(session);
	});
	map.emplace(session, list);
	return *list;
}

[[nodiscard]] QByteArray LoadedBytes(const SingleSave &save) {
	if (const auto bytes = save.media->bytes(); !bytes.isEmpty()) {
		return bytes;
	}
	const auto path = save.document->filepath(true);
	if (!path.isEmpty()) {
		auto file = QFile(path);
		if (file.open(QIODevice::ReadOnly)) {
			return file.readAll();
		}
	}
	return QByteArray();
}

void ShowSingleSaved(
		const std::weak_ptr<Main::SessionShow> &weak,
		const QString &path,
		bool ok) {
	const auto show = weak.lock();
	if (!show) {
		return;
	} else if (!ok) {
		show->showToast(Lower(u"Couldn't save the file."_q));
		return;
	}
	show->showToast({
		.text = Ui::Text::Link(
			Lower(u"Saved %1"_q).arg(QFileInfo(path).fileName()),
			u"internal:show_sticker"_q),
		.filter = [=](const auto ...) {
			File::ShowInFolder(path);
			return false;
		},
	});
}

void FinishSingle(not_null<SingleSave*> save, QByteArray bytes) {
	save->done = true;
	save->timer.cancel();
	const auto session = &save->document->session();
	const auto weak = save->show;
	const auto path = save->path;
	const auto format = save->format;
	const auto kind = ExtensionOf(save->document);
	if (!bytes.isEmpty()) {
		crl::async([=] {
			auto settings = Settings();
			settings.side = 512;
			auto data = QByteArray();
			switch (format) {
			case Format::Png: {
				const auto frame = FirstFrame(kind, bytes, settings.side);
				if (!frame.isNull()) {
					auto buffer = QBuffer(&data);
					buffer.open(QIODevice::WriteOnly);
					if (!frame.save(&buffer, "PNG")) {
						data = QByteArray();
					}
				}
			} break;
			case Format::Gif: {
				const auto frames = (kind == u"tgs"_q)
					? LottieFrames(bytes, settings.side)
					: VideoFrames(bytes, settings.side);
				if (frames) {
					data = EncodeGif(*frames, settings, nullptr);
				}
			} break;
			case Format::Json:
				data = Images::UnpackGzip(bytes);
				break;
			default:
				data = bytes;
				break;
			}
			auto ok = !data.isEmpty();
			if (ok) {
				auto file = QSaveFile(path);
				ok = file.open(QIODevice::WriteOnly)
					&& (file.write(data) == data.size())
					&& file.commit();
			}
			crl::on_main(session, [=] {
				ShowSingleSaved(weak, path, ok);
			});
		});
	} else {
		ShowSingleSaved(weak, path, false);
	}
	crl::on_main(session, [=] {
		auto &list = SavesOf(session);
		list.erase(
			ranges::remove(list, save.get(), &std::shared_ptr<SingleSave>::get),
			end(list));
	});
}

void TickSingle(not_null<SingleSave*> save) {
	if (save->done) {
		return;
	}
	if (auto bytes = LoadedBytes(*save); !bytes.isEmpty()) {
		FinishSingle(save, std::move(bytes));
		return;
	}
	const auto document = save->document;
	const auto now = crl::now();
	if (document->progress() != save->progress) {
		save->progress = document->progress();
		save->changedAt = now;
	}
	const auto failed = (document->status == FileDownloadFailed)
		|| document->cancelled()
		|| (!document->loading() && (++save->idleTicks > kIdleTicks));
	const auto stalled = document->loading()
		&& (now - save->changedAt > kStallTimeout);
	if (stalled && save->retries < kStallRetries) {
		++save->retries;
		document->cancel();
		document->resetCancelled();
		save->changedAt = now;
		save->idleTicks = 0;
		document->save(document->stickerSetOrigin(), QString());
	} else if (failed || stalled) {
		if (document->loading()) {
			document->cancel();
		}
		FinishSingle(save, QByteArray());
	}
}

void StartSingle(
		std::shared_ptr<Main::SessionShow> show,
		not_null<DocumentData*> document,
		Format format,
		const QString &path) {
	const auto session = &document->session();
	auto &list = SavesOf(session);
	const auto save = list.emplace_back(std::make_shared<SingleSave>(
		show,
		document,
		format,
		path)).get();
	if (auto bytes = LoadedBytes(*save); !bytes.isEmpty()) {
		FinishSingle(save, std::move(bytes));
		return;
	}
	save->changedAt = crl::now();
	save->timer.setCallback([=] { TickSingle(save); });
	save->timer.callEach(kTickInterval);
	document->resetCancelled();
	document->save(document->stickerSetOrigin(), QString());
}

[[nodiscard]] QString SingleName(
		not_null<DocumentData*> document,
		const QString &extension) {
	auto base = QString();
	{
		const auto subject = FileNameSubject(document);
		const auto templated = TemplatedFileName(
			&document->session(),
			document->filename(),
			u"sticker"_q);
		if (!templated.isEmpty()) {
			base = CleanName(QFileInfo(templated).completeBaseName());
		}
	}
	if (base.isEmpty()) {
		const auto sticker = document->sticker();
		auto parts = QStringList();
		if (sticker && !sticker->set.shortName.isEmpty()) {
			parts.push_back(sticker->set.shortName);
		}
		if (sticker) {
			if (const auto emoji = EntryEmoji(sticker->alt); !emoji.isEmpty()) {
				parts.push_back(emoji);
			}
		}
		base = CleanName(parts.join(' '));
	}
	if (base.isEmpty()) {
		base = u"sticker"_q;
	}
	return base + '.' + extension;
}

[[nodiscard]] QString FilterFor(const QString &extension) {
	return extension.toUpper() + u" (*."_q + extension + ')';
}

void AskSingle(
		std::shared_ptr<Main::SessionShow> show,
		not_null<DocumentData*> document) {
	const auto original = ExtensionOf(document);
	const auto sticker = document->sticker();
	const auto animated = sticker->isLottie() || sticker->isWebm();
	auto formats = std::vector<std::pair<QString, Format>>{
		{ original, Format::Original },
		{ u"png"_q, Format::Png },
	};
	if (animated) {
		formats.emplace_back(u"gif"_q, Format::Gif);
	}
	if (sticker->isLottie()) {
		formats.emplace_back(u"json"_q, Format::Json);
	}
	auto filters = QStringList();
	for (const auto &[extension, format] : formats) {
		filters.push_back(FilterFor(extension));
	}
	const auto initial = QDir(FileDialogDirectory()).filePath(
		SingleName(document, original));
	const auto weak = std::weak_ptr<Main::SessionShow>(show);
	FileDialog::GetWritePath(
		Core::App().getFileDialogParent(),
		Lower(u"Save as"_q),
		filters.join(u";;"_q),
		initial,
		crl::guard(&document->session(), [=](QString path) {
			if (path.isEmpty()) {
				return;
			}
			const auto suffix = QFileInfo(path).suffix().toLower();
			const auto i = ranges::find(
				formats,
				suffix,
				&std::pair<QString, Format>::first);
			if (suffix.isEmpty()) {
				path += '.' + original;
			}
			const auto format = (i != end(formats))
				? i->second
				: Format::Original;
			if (const auto strong = weak.lock()) {
				StartSingle(strong, document, format, path);
			}
		}));
}

} // namespace

rpl::producer<Ui::DownloadBarContent> WithStickerZipBarContent(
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

rpl::producer<Ui::DownloadBarProgress> WithStickerZipBarProgress(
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

bool StickerZipBarClicked(
		not_null<Window::SessionController*> controller) {
	if (!BarVisible) {
		return false;
	}
	const auto bar = Bar().current();
	if (bar.finished) {
		Bar() = BarState();
		File::ShowInFolder(bar.path);
		return true;
	}
	const auto cancel = bar.cancel;
	controller->show(Ui::MakeConfirmBox({
		.text = Lower(u"Stop downloading the stickers?"_q),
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

QString NormalizeStickerZipSettings(const QString &value) {
	return SerializeSettings(ParseSettings(value));
}

void AddStickerZipAction(
		not_null<Ui::PopupMenu*> menu,
		std::shared_ptr<ChatHelpers::Show> show,
		Fn<StickerZipSet()> collect) {
	if (!StickerZip()) {
		return;
	}
	menu->addAction(Lower(u"Download as ZIP…"_q), [=] {
		auto set = collect();
		if (set.items.empty()) {
			show->showToast(Lower(u"This set has no stickers yet."_q));
			return;
		}
		auto hasGif = false;
		auto hasJson = false;
		for (const auto &item : set.items) {
			const auto kind = ExtensionOf(item.document);
			hasJson = hasJson || (kind == u"tgs"_q);
			hasGif = hasGif || (kind == u"tgs"_q) || (kind == u"webm"_q);
		}
		const auto initial = QDir(FileDialogDirectory()).filePath(
			ArchiveName(set.title, set.shortName) + u".zip"_q);
		const auto start = [=](Settings settings) {
			SetStickerZipSettingsText(SerializeSettings(settings));
			FileDialog::GetWritePath(
				Core::App().getFileDialogParent(),
				Lower(u"Download as ZIP"_q),
				u"ZIP archive (*.zip)"_q,
				initial,
				crl::guard(&show->session(), [=](const QString &path) {
					if (path.isEmpty()) {
						return;
					}
					std::make_shared<Job>(show, set, settings, path)->start();
				}));
		};
		show->showBox(Box(
			SettingsBox,
			show,
			set,
			hasGif,
			hasJson,
			ParseSettings(StickerZipSettingsText()),
			start));
	}, &st::menuIconDownload);
}

bool AddStickerSaveActions(
		not_null<Ui::PopupMenu*> menu,
		std::shared_ptr<Main::SessionShow> show,
		DocumentData *document) {
	if (!StickerZip() || !document || !document->sticker()) {
		return false;
	}
	menu->addAction(Lower(u"Save as\u2026"_q), [=] {
		AskSingle(show, document);
	}, &st::menuIconDownload);
	return true;
}

} // namespace Tele
