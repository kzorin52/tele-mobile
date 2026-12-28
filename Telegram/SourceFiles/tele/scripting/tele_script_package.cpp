#include "tele/scripting/tele_script_package.h"

#include "base/platform/base_platform_info.h"
#include "base/random.h"
#include "base/zlib_help.h"
#include "tele/scripting/tele_script_hooks.h"
#include "tele/tele_lowercase.h"

#include <QtCore/QDateTime>
#include <QtCore/QDir>
#include <QtCore/QDirIterator>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>

namespace Tele::Scripting {
namespace {

constexpr auto kMaxFiles = 1000;
constexpr auto kMaxSize = quint64(20 * 1024 * 1024);
constexpr auto kMaxRatio = quint64(100);
constexpr auto kRatioFloor = quint64(1024 * 1024);
constexpr auto kMaxPath = 200;
constexpr auto kMaxFolderName = 64;
constexpr auto kNameBuffer = 1024;
constexpr auto kUnixFileType = 0170000U;
constexpr auto kUnixRegular = 0100000U;
constexpr auto kUnixFolder = 0040000U;
constexpr auto kDosFolder = 0x10U;
constexpr auto kDosReparsePoint = 0x400U;

[[nodiscard]] QString Unreadable() {
	return Lower(u"Can't read the .zip."_q);
}

[[nodiscard]] QString TooBig() {
	return Lower(u"The .zip is too big: at most %1 files and %2 MB "
		"unpacked."_q).arg(kMaxFiles).arg(kMaxSize / (1024 * 1024));
}

[[nodiscard]] QString Unsafe(const QString &entry) {
	return Lower(u"The .zip has an unsafe entry: %1"_q).arg(entry);
}

[[nodiscard]] bool ReservedDevice(const QString &part) {
	const auto base = part.section('.', 0, 0).trimmed().toLower();
	static const auto names = QStringList{
		u"con"_q,
		u"prn"_q,
		u"aux"_q,
		u"nul"_q,
		u"conin$"_q,
		u"conout$"_q,
	};
	if (names.contains(base)) {
		return true;
	} else if (base.size() != 4
		|| !(base.startsWith(u"com"_q) || base.startsWith(u"lpt"_q))) {
		return false;
	}
	const auto digit = base[3];
	return (digit >= '1' && digit <= '9')
		|| digit == QChar(0x00B9)
		|| digit == QChar(0x00B2)
		|| digit == QChar(0x00B3);
}

[[nodiscard]] bool SafeComponent(const QString &part) {
	if (part.isEmpty()
		|| part == u"."_q
		|| part == u".."_q
		|| part.size() > 255
		|| part.endsWith('.')
		|| part.endsWith(' ')
		|| ReservedDevice(part)) {
		return false;
	}
	for (const auto ch : part) {
		if (ch.unicode() < 32
			|| ch.unicode() == 127
			|| u"<>:\"/\\|?*"_q.contains(ch)) {
			return false;
		}
	}
	const auto lower = part.toLower();
	return !lower.endsWith(u".lnk"_q)
		&& !lower.endsWith(u".scf"_q)
		&& !lower.endsWith(u".url"_q);
}

[[nodiscard]] bool SafePath(const QString &path) {
	if (path.isEmpty() || path.size() > kMaxPath) {
		return false;
	}
	const auto parts = path.split('/');
	return ranges::all_of(parts, SafeComponent);
}

[[nodiscard]] bool SafeFolderName(const QString &name) {
	const auto lower = name.toLower();
	return SafeComponent(name)
		&& name.size() <= kMaxFolderName
		&& !name.startsWith('.')
		&& !name.startsWith('_')
		&& lower != u"node_modules"_q
		&& !lower.endsWith(u".ts"_q)
		&& !lower.endsWith(u".mts"_q)
		&& !lower.endsWith(u".js"_q)
		&& !lower.endsWith(u".mjs"_q)
		&& !lower.endsWith(u".zip"_q);
}

[[nodiscard]] bool Junk(const QString &path) {
	return path.startsWith(u"__MACOSX/"_q)
		|| path == u"__MACOSX"_q
		|| path == u".DS_Store"_q
		|| path.endsWith(u"/.DS_Store"_q);
}

[[nodiscard]] bool TooCompressed(quint64 size, quint64 compressed) {
	return (size > kRatioFloor) && (size > compressed * kMaxRatio);
}

[[nodiscard]] QString Conflict(const std::vector<ScriptPackageFile> &files) {
	auto seen = base::flat_set<QString>();
	for (const auto &file : files) {
		if (!seen.emplace(file.path.toLower()).second) {
			return file.path;
		}
	}
	for (const auto &file : files) {
		const auto lower = file.path.toLower();
		for (auto slash = lower.indexOf('/');
			slash > 0;
			slash = lower.indexOf('/', slash + 1)) {
			if (seen.contains(lower.left(slash))) {
				return file.path;
			}
		}
	}
	return QString();
}

} // namespace

bool IsScriptPackage(const QByteArray &content) {
	return content.startsWith("PK\x03\x04") || content.startsWith("PK\x05\x06");
}

ScriptPackage ReadScriptPackage(const QByteArray &zip) {
	auto result = ScriptPackage();
	const auto fail = [&](QString error) {
		result.files.clear();
		result.error = std::move(error);
		return result;
	};
	if (!IsScriptPackage(zip)) {
		return fail(Unreadable());
	}
	auto archive = zlib::FileToRead(zip);
	auto global = unz_global_info();
	if (archive.getGlobalInfo(&global) != UNZ_OK) {
		return fail(Unreadable());
	} else if (global.number_entry > uLong(kMaxFiles)) {
		return fail(TooBig());
	}
	auto total = quint64();
	auto compressedTotal = quint64();
	for (auto i = uLong(0); i != global.number_entry; ++i) {
		const auto moved = (i == 0)
			? archive.goToFirstFile()
			: archive.goToNextFile();
		auto info = unz_file_info();
		char name[kNameBuffer] = { 0 };
		if (moved != UNZ_OK
			|| archive.getCurrentFileInfo(
				&info,
				name,
				sizeof(name) - 1,
				nullptr,
				0,
				nullptr,
				0) != UNZ_OK) {
			return fail(Unreadable());
		}
		const auto raw = QByteArray(
			name,
			int(std::min(info.size_filename, uLong(sizeof(name) - 1))));
		auto path = QString::fromUtf8(raw);
		if (info.size_filename >= sizeof(name) - 1
			|| path.toUtf8() != raw) {
			return fail(Unsafe(path));
		} else if (info.flag & 1) {
			return fail(Unreadable());
		}
		const auto madeOnUnix = ((info.version >> 8) == 3);
		const auto type = madeOnUnix
			? ((info.external_fa >> 16) & kUnixFileType)
			: 0U;
		if ((type && type != kUnixRegular && type != kUnixFolder)
			|| (!madeOnUnix && (info.external_fa & kDosReparsePoint))) {
			return fail(Unsafe(path));
		}
		const auto folder = path.endsWith('/')
			|| (type == kUnixFolder)
			|| (!madeOnUnix && (info.external_fa & kDosFolder));
		if (path.endsWith('/')) {
			path.chop(1);
		}
		if (Junk(path)) {
			continue;
		} else if (!SafePath(path)) {
			return fail(Unsafe(path));
		} else if (folder) {
			continue;
		} else if (info.compression_method != 0
			&& info.compression_method != Z_DEFLATED) {
			return fail(Unreadable());
		}
		const auto size = quint64(info.uncompressed_size);
		total += size;
		compressedTotal += info.compressed_size;
		if (int(result.files.size()) >= kMaxFiles
			|| total > kMaxSize
			|| TooCompressed(size, info.compressed_size)) {
			return fail(TooBig());
		} else if (archive.openCurrentFile() != UNZ_OK) {
			return fail(Unreadable());
		}
		auto content = QByteArray(qsizetype(size), Qt::Uninitialized);
		const auto read = size
			? archive.readCurrentFile(content.data(), unsigned(size))
			: 0;
		auto extra = char();
		const auto more = archive.readCurrentFile(&extra, 1);
		if (read != int(size)
			|| more != 0
			|| archive.closeCurrentFile() != UNZ_OK) {
			return fail(Unreadable());
		}
		result.files.push_back({ std::move(path), std::move(content) });
	}
	if (TooCompressed(total, compressedTotal)) {
		return fail(TooBig());
	} else if (const auto conflict = Conflict(result.files)
		; !conflict.isEmpty()) {
		return fail(Unsafe(conflict));
	}
	const auto top = result.files.empty()
		? QString()
		: result.files.front().path.section('/', 0, 0);
	const auto nested = !top.isEmpty()
		&& ranges::all_of(result.files, [&](const ScriptPackageFile &file) {
			return file.path.startsWith(top + '/');
		});
	if (nested) {
		if (!SafeFolderName(top)) {
			return fail(Unsafe(top));
		}
		result.folder = top;
		for (auto &file : result.files) {
			file.path = file.path.mid(top.size() + 1);
		}
	}
	for (const auto &entry : { u"index.ts"_q, u"index.js"_q }) {
		const auto found = ranges::find(
			result.files,
			entry,
			&ScriptPackageFile::path);
		if (found != end(result.files)) {
			result.entry = entry;
			break;
		}
	}
	if (result.entry.isEmpty()) {
		return fail(Lower(u"The .zip has no index.ts or index.js."_q));
	}
	return result;
}

QString ScriptPackageId(
		const ScriptPackage &package,
		const QString &fileName) {
	auto id = package.folder;
	if (id.isEmpty()) {
		id = QFileInfo(fileName).fileName();
		if (id.endsWith(u".zip"_q, Qt::CaseInsensitive)) {
			id.chop(4);
		}
	}
	return SafeFolderName(id) ? id : QString();
}

QByteArray ScriptPackageEntry(const ScriptPackage &package) {
	const auto i = ranges::find(
		package.files,
		package.entry,
		&ScriptPackageFile::path);
	return (i != end(package.files)) ? i->content : QByteArray();
}

bool SameScriptPackage(const QString &root, const ScriptPackage &package) {
	const auto expected = int(package.files.size());
	auto count = 0;
	auto iterator = QDirIterator(
		root,
		QDir::Files | QDir::Hidden | QDir::NoDotAndDotDot,
		QDirIterator::Subdirectories);
	while (iterator.hasNext()) {
		iterator.next();
		if (++count > expected) {
			return false;
		}
	}
	if (count != expected) {
		return false;
	}
	return ranges::all_of(package.files, [&](const ScriptPackageFile &file) {
		auto existing = QFile(root + '/' + file.path);
		return existing.open(QIODevice::ReadOnly)
			&& existing.size() == file.content.size()
			&& existing.readAll() == file.content;
	});
}

QString InstallScriptPackage(
		const QString &id,
		const ScriptPackage &package) {
	PrepareScriptsFolder();
	const auto folder = QDir(ScriptsFolder());
	const auto target = folder.absoluteFilePath(id);
	const auto failed = Lower(u"Can't write %1."_q).arg(
		QDir::toNativeSeparators(target));
	const auto replacing = QFileInfo(target).isDir();
	if (!SafeFolderName(id) || (QFileInfo::exists(target) && !replacing)) {
		return failed;
	}
	const auto token = QString::number(base::RandomValue<uint32>(), 16);
	const auto staging = folder.absoluteFilePath(u".tele-package-"_q + token);
	const auto backup = folder.absoluteFilePath(u".%1.old-%2"_q.arg(
		id,
		QDateTime::currentDateTime().toString(u"yyyyMMdd-HHmmss"_q)));
	const auto abort = [&] {
		QDir(staging).removeRecursively();
		return failed;
	};
	for (const auto &file : package.files) {
		const auto path = staging + '/' + file.path;
		auto output = QFile(path);
		const auto written = QDir().mkpath(QFileInfo(path).absolutePath())
			&& output.open(QIODevice::WriteOnly | QIODevice::Truncate)
			&& (output.write(file.content) == file.content.size());
		output.close();
		if (!written) {
			return abort();
		}
	}
	auto trashed = QString();
	if (replacing
		&& !QFile::moveToTrash(target, &trashed)
		&& !QDir().rename(target, backup)) {
		return abort();
	} else if (!QDir().rename(staging, target)) {
		if (replacing) {
			QDir().rename(trashed.isEmpty() ? backup : trashed, target);
		}
		return abort();
	}
	if constexpr (::Platform::IsMobile()) {
		QDir(backup).removeRecursively();
	}
	return QString();
}

} // namespace Tele::Scripting
