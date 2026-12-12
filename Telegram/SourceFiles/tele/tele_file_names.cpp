#include "tele/tele_file_names.h"

#include "base/unixtime.h"
#include "data/data_document.h"
#include "data/data_file_origin.h"
#include "data/data_peer.h"
#include "data/data_photo.h"
#include "data/data_session.h"
#include "history/history.h"
#include "history/history_item.h"
#include "lang/lang_keys.h"
#include "main/main_session.h"
#include "platform/platform_file_utilities.h"
#include "settings.h"
#include "tele/tele_download_paths.h"
#include "tele/tele_options.h"
#include "tele/tele_title_template.h"

#include <QtCore/QDir>
#include <QtCore/QFileInfo>

namespace Tele {
namespace {

constexpr auto kMaxPartLength = 120;
constexpr auto kMaxLeafLength = 180;
constexpr auto kMaxExtensionLength = 16;

FullMsgId CurrentItem;
DocumentData *CurrentDocument = nullptr;

struct Values {
	QString name;
	QString extension;
	QString type;
	QString chat;
	QString sender;
	QString id;
	QDateTime date;
	int64 size = 0;
};

[[nodiscard]] QString Safe(const QString &text) {
	const auto illegal = u"<>:\"/\\|?*"_q;
	auto result = QString();
	result.reserve(text.size());
	for (const auto &ch : text) {
		const auto category = ch.category();
		if (ch.unicode() < 0x20
			|| category == QChar::Other_Control
			|| category == QChar::Other_Format) {
			continue;
		}
		result.append(illegal.contains(ch) ? QChar('_') : ch);
	}
	return result;
}

[[nodiscard]] bool IsReservedName(const QString &name) {
	const auto base = name.section('.', 0, 0).trimmed().toUpper();
	if (base == u"CON"_q
		|| base == u"PRN"_q
		|| base == u"AUX"_q
		|| base == u"NUL"_q
		|| base == u"CONIN$"_q
		|| base == u"CONOUT$"_q) {
		return true;
	}
	const auto digit = (base.size() == 4) ? base[3] : QChar();
	return (base.startsWith(u"COM"_q) || base.startsWith(u"LPT"_q))
		&& ((digit >= QChar('0') && digit <= QChar('9'))
			|| digit == QChar(0x00B9)
			|| digit == QChar(0x00B2)
			|| digit == QChar(0x00B3));
}

[[nodiscard]] QString CleanPart(QString part, int limit) {
	part = Safe(part);
	if (part.size() > limit) {
		part.truncate(limit);
		if (part.at(part.size() - 1).isHighSurrogate()) {
			part.chop(1);
		}
	}
	auto from = 0;
	while (from < part.size() && part[from] == QChar('.')) {
		++from;
	}
	auto till = int(part.size());
	while (till > from
		&& (part[till - 1] == QChar('.') || part[till - 1].isSpace())) {
		--till;
	}
	part = part.mid(from, till - from).trimmed();
	return IsReservedName(part) ? (part + '_') : part;
}

[[nodiscard]] QString TypeOf(not_null<DocumentData*> document) {
	return document->sticker()
		? u"sticker"_q
		: document->isVoiceMessage()
		? u"voice"_q
		: document->isVideoMessage()
		? u"round"_q
		: document->isAnimation()
		? u"gif"_q
		: document->isVideoFile()
		? u"video"_q
		: document->isAudioFile()
		? u"audio"_q
		: u"file"_q;
}

[[nodiscard]] QString Generated(const QString &prefix) {
	return prefix + QDateTime::currentDateTime().toString(
		u"_yyyy-MM-dd_HH-mm-ss"_q);
}

[[nodiscard]] QString FinishPath(
		const QString &rendered,
		const QString &extension) {
	auto text = rendered.trimmed();
	text.replace('\\', '/');
	if (text.isEmpty()
		|| text.startsWith('/')
		|| (text.size() >= 2 && text[0].isLetter() && text[1] == ':')) {
		return QString();
	}
	auto parts = QStringList();
	for (const auto &part : text.split('/')) {
		const auto trimmed = part.trimmed();
		if (trimmed.isEmpty() || trimmed == u"."_q) {
			continue;
		} else if (trimmed == u".."_q) {
			return QString();
		}
		auto clean = CleanPart(trimmed, kMaxPartLength);
		if (!clean.isEmpty()) {
			parts.push_back(std::move(clean));
		}
	}
	if (parts.isEmpty()) {
		return QString();
	}
	auto leaf = CleanPart(parts.takeLast(), kMaxLeafLength);
	const auto suffix = CleanPart(extension, kMaxExtensionLength);
	if (QFileInfo(leaf).suffix().isEmpty()
		&& !suffix.isEmpty()
		&& extension.size() <= kMaxExtensionLength
		&& !suffix.contains('.')) {
		leaf = CleanPart(leaf + '.' + suffix, kMaxLeafLength + 1 + kMaxExtensionLength);
	}
	if (leaf.isEmpty()) {
		return QString();
	}
	parts.push_back(leaf);
	return parts.join('/');
}

[[nodiscard]] QString RenderPath(
		const QString &source,
		const Values &values) {
	const auto parsed = Titles::Parse(source, Titles::Mode::Files);
	if (!parsed.errors.isEmpty()) {
		return QString();
	}
	const auto resolve = [&](const Titles::Token &token)
	-> std::optional<QString> {
		const auto &name = token.name;
		const auto &format = token.format;
		if (name == u"name"_q) {
			return Safe(values.name);
		} else if (name == u"ext"_q) {
			return Safe(values.extension);
		} else if (name == u"date"_q) {
			return Safe(values.date.toString(format.isEmpty()
				? u"yyyy-MM-dd"_q
				: format));
		} else if (name == u"time"_q) {
			return Safe(values.date.toString(format.isEmpty()
				? u"HH-mm-ss"_q
				: format));
		} else if (name == u"chat"_q) {
			return Safe(values.chat);
		} else if (name == u"sender"_q) {
			return Safe(values.sender);
		} else if (name == u"id"_q) {
			return values.id;
		} else if (name == u"type"_q) {
			return values.type;
		} else if (name == u"size"_q) {
			return (values.size > 0)
				? QString::number(values.size)
				: QString();
		}
		return std::nullopt;
	};
	const auto rendered = Titles::Render(parsed.tokens, resolve);
	return rendered ? FinishPath(*rendered, values.extension) : QString();
}

void FillFromItem(
		Values &values,
		not_null<Main::Session*> session,
		FullMsgId id) {
	if (!id) {
		return;
	}
	const auto item = session->data().message(id);
	if (!item) {
		return;
	}
	values.date = base::unixtime::parse(item->date());
	const auto peer = item->history()->peer;
	values.chat = peer->isSelf()
		? tr::lng_saved_messages(tr::now)
		: peer->name();
	if (const auto from = item->from()) {
		values.sender = from->name();
	}
	if (IsServerMsgId(id.msg)) {
		values.id = QString::number(id.msg.bare);
	}
}

[[nodiscard]] QString SaveDirectory(const QString &directory) {
	return directory.endsWith('/') ? directory : (directory + '/');
}

[[nodiscard]] QString PhotoRelative(
		not_null<PhotoData*> photo,
		FullMsgId item,
		const QString &extension) {
	const auto source = FileNameTemplate();
	if (source.isEmpty()) {
		return QString();
	}
	auto values = Values{
		.name = Generated(u"photo"_q),
		.extension = extension.startsWith('.')
			? extension.mid(1)
			: extension,
		.type = u"photo"_q,
		.date = base::unixtime::parse(photo->date()),
		.size = photo->imageByteSize(Data::PhotoSize::Large),
	};
	FillFromItem(values, &photo->session(), item);
	return RenderPath(source, values);
}

} // namespace

FileNameItem::FileNameItem(FullMsgId item)
: _was(std::exchange(CurrentItem, item)) {
}

FileNameItem::FileNameItem(const Data::FileOrigin &origin)
: FileNameItem([&] {
	const auto message = std::get_if<Data::FileOriginMessage>(&origin.data);
	return message ? *message : FullMsgId();
}()) {
}

FileNameItem::~FileNameItem() {
	CurrentItem = _was;
}

FileNameSubject::FileNameSubject(not_null<DocumentData*> document)
: _was(std::exchange(CurrentDocument, document.get())) {
}

FileNameSubject::~FileNameSubject() {
	CurrentDocument = _was;
}

FullMsgId CurrentFileNameItem() {
	return CurrentItem;
}

QString TemplatedFileName(
		not_null<Main::Session*> session,
		const QString &name,
		const QString &prefix) {
	const auto source = FileNameTemplate();
	if (source.isEmpty() || (!CurrentItem && !CurrentDocument)) {
		return QString();
	}
	auto values = Values{ .date = QDateTime::currentDateTime() };
	const auto original = CurrentDocument
		? CurrentDocument->filename()
		: name.startsWith('.')
		? QString()
		: name;
	if (original.isEmpty()) {
		values.name = Generated(prefix);
		values.extension = name.startsWith('.')
			? name.mid(1)
			: QFileInfo(name).suffix();
	} else {
		const auto dot = original.lastIndexOf('.');
		values.name = (dot > 0) ? original.left(dot) : original;
		values.extension = (dot > 0) ? original.mid(dot + 1) : QString();
	}
	if (CurrentDocument) {
		values.type = TypeOf(CurrentDocument);
		values.size = CurrentDocument->size;
	}
	FillFromItem(values, session, CurrentItem);
	return RenderPath(source, values);
}

QString TemplatedPhotoPath(
		not_null<PhotoData*> photo,
		FullMsgId item,
		const QString &extension,
		const QString &directory) {
	const auto relative = PhotoRelative(photo, item, extension);
	if (relative.isEmpty() || directory.isEmpty()) {
		return QString();
	}
	const auto slash = relative.lastIndexOf('/');
	const auto folder = SaveDirectory(directory)
		+ ((slash >= 0) ? relative.left(slash + 1) : QString());
	const auto leaf = relative.mid(slash + 1);
	if (!QDir().exists(folder) && !QDir().mkpath(folder)) {
		return QString();
	}
	const auto dot = leaf.lastIndexOf('.');
	const auto base = folder + ((dot > 0) ? leaf.left(dot) : leaf);
	const auto suffix = (dot > 0) ? leaf.mid(dot) : QString();
	auto result = base + suffix;
	for (auto i = 0; Tele::DownloadPathTaken(result); ++i) {
		result = base + u" (%1)"_q.arg(i + 2) + suffix;
	}
	return result;
}

QString TemplatedPhotoDialogPath(
		not_null<PhotoData*> photo,
		FullMsgId item,
		const QString &extension) {
	const auto relative = PhotoRelative(photo, item, extension);
	if (relative.isEmpty()) {
		return QString();
	}
	return SaveDirectory(FileDialogDirectory())
		+ relative.mid(relative.lastIndexOf('/') + 1);
}

QString FileDialogDirectory() {
	if (cDialogLastPath().isEmpty()) {
		Platform::FileDialog::InitLastPath();
	}
	return QDir(cDialogLastPath()).absolutePath();
}

QString PreviewFileName(const QString &source, bool photo) {
	auto values = Values{
		.name = photo ? Generated(u"photo"_q) : u"report"_q,
		.extension = photo ? u"jpg"_q : u"pdf"_q,
		.type = photo ? u"photo"_q : u"file"_q,
		.chat = u"Friends"_q,
		.sender = u"Alice"_q,
		.id = u"12345"_q,
		.date = QDateTime::currentDateTime(),
		.size = photo ? 128 * 1024 : 482304,
	};
	return RenderPath(source, values);
}

} // namespace Tele
