#include "tele/scripting/tele_script_fs.h"

#include "base/flat_map.h"
#include "base/platform/base_platform_info.h"
#include "main/main_session.h"
#include "settings.h"
#include "storage/storage_account.h"
#include "tele/scripting/tele_script_hooks.h"
#include "tele/scripting/tele_script_instance.h"
#include "tele/scripting/tele_script_native.h"

#include <crl/crl_async.h>
#include <crl/crl_on_main.h>

#include <QtCore/QDateTime>
#include <QtCore/QDir>
#include <QtCore/QDirListing>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QSaveFile>

#include <array>
#include <atomic>
#include <memory>
#include <mutex>
#include <optional>
#include <vector>

#ifdef Q_OS_WIN
#include <windows.h>
#endif // Q_OS_WIN

namespace Tele::Scripting {
namespace {

constexpr auto kAreaQuota = qint64(256 * 1024 * 1024);
constexpr auto kFileTimeUnixEpochMs = qint64(11644473600000);

enum class Op : int {
	Root,
	ReadText,
	ReadBytes,
	WriteText,
	WriteBytes,
	List,
	Stat,
	Exists,
	Mkdir,
	Remove,
	Rename,
	Copy,
};

enum class Access : uchar {
	Read,
	Write,
	Destroy,
};

struct Areas {
	QString root;
	QString data;
	QString scripts;
	QString install;
	std::vector<QString> tele;
};

class ClientFolders final {
public:
	[[nodiscard]] bool holds(const QString &path);

private:
	[[nodiscard]] bool marked(const QString &folder);

	base::flat_map<QString, bool> _known;

};

struct Target {
	QString path;
	bool own = false;
};

struct Outcome {
	const char *code = nullptr;
	QString message;
	Fn<JSValue(JSContext*)> value;
};

struct Info {
	QString name;
	bool folder = false;
	qint64 size = 0;
	qint64 modified = 0;
	qint64 created = 0;
};

struct Listed {
	QString name;
	QString path;
	QFileInfo info;
	bool shortcut = false;
};

[[nodiscard]] std::mutex &ChangeMutex() {
	static auto result = std::mutex();
	return result;
}

[[nodiscard]] Outcome Fail(const char *code, const QString &message) {
	return Outcome{ .code = code, .message = message };
}

[[nodiscard]] Outcome Done(Fn<JSValue(JSContext*)> value = nullptr) {
	return Outcome{ .value = std::move(value) };
}

[[nodiscard]] QString QuotaMessage(const QString &method) {
	return method
		+ u": the script's file area would go over its 256 MB quota"_q;
}

[[nodiscard]] QString ScriptsRoot() {
	return QDir::cleanPath(QDir(ScriptsFolder()).absolutePath());
}

[[nodiscard]] QString DataRoot() {
	return ScriptsRoot() + u"/.data"_q;
}

[[nodiscard]] QString InstallFolder() {
#ifdef Q_OS_MAC
	return QDir::cleanPath(cExeDir() + cExeName());
#else // Q_OS_MAC
	return QDir::cleanPath(cExeDir());
#endif // Q_OS_MAC
}

[[nodiscard]] QString AreaOf(const QString &data, const QString &id) {
	return data + '/' + (id.isEmpty() ? u"_repl"_q : id);
}

[[nodiscard]] Areas AreasOf(not_null<Instance*> instance) {
	const auto data = DataRoot();
	const auto local = ScriptSession(instance)->local().supportModePath();
	auto result = Areas{
		.root = AreaOf(data, ScriptId(instance)),
		.data = data,
		.scripts = ScriptsRoot(),
		.install = InstallFolder(),
	};
	result.tele.push_back(
		QDir::cleanPath(QDir(cWorkingDir() + u"tdata"_q).absolutePath()));
	result.tele.push_back(QDir::cleanPath(QFileInfo(local).absolutePath()));
	return result;
}

[[nodiscard]] bool Within(const QString &path, const QString &folder) {
	if (path.isEmpty() || folder.isEmpty()) {
		return false;
	} else if (path.compare(folder, Qt::CaseInsensitive) == 0) {
		return true;
	}
	const auto prefix = folder.endsWith('/') ? folder : (folder + '/');
	return path.startsWith(prefix, Qt::CaseInsensitive);
}

[[nodiscard]] QString RealPath(const QString &path) {
#ifdef Q_OS_WIN
	const auto native = QDir::toNativeSeparators(path);
	const auto handle = CreateFileW(
		reinterpret_cast<LPCWSTR>(native.utf16()),
		FILE_READ_ATTRIBUTES,
		FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
		nullptr,
		OPEN_EXISTING,
		FILE_FLAG_BACKUP_SEMANTICS,
		nullptr);
	if (handle != INVALID_HANDLE_VALUE) {
		auto buffer = std::vector<wchar_t>(32768);
		const auto length = GetFinalPathNameByHandleW(
			handle,
			buffer.data(),
			DWORD(buffer.size()),
			FILE_NAME_NORMALIZED | VOLUME_NAME_DOS);
		CloseHandle(handle);
		if (length > 0 && length < buffer.size()) {
			auto result = QString::fromWCharArray(buffer.data(), int(length));
			if (result.startsWith(u"\\\\?\\UNC\\"_q)) {
				result = u"\\\\"_q + result.mid(8);
			} else if (result.startsWith(u"\\\\?\\"_q)) {
				result = result.mid(4);
			}
			return QDir::cleanPath(QDir::fromNativeSeparators(result));
		}
	}
#endif // Q_OS_WIN
	return ShortcutName(path) ? QString() : QFileInfo(path).canonicalFilePath();
}

[[nodiscard]] std::vector<Listed> ListFolder(const QString &folder) {
	using Flag = QDirListing::IteratorFlag;
	auto result = std::vector<Listed>();
	if (ShortcutName(folder)) {
		return result;
	}
	for (const auto &entry : QDirListing(folder, Flag::IncludeHidden)) {
		const auto name = entry.fileName();
		const auto shortcut = ShortcutName(name);
		result.push_back({
			.name = name,
			.path = QDir::cleanPath(entry.absoluteFilePath()),
			.info = shortcut ? QFileInfo() : entry.fileInfo(),
			.shortcut = shortcut,
		});
	}
	return result;
}

[[nodiscard]] Info ShortcutInfo(const Listed &entry) {
	auto result = Info{ .name = entry.name };
#ifdef Q_OS_WIN
	auto data = WIN32_FILE_ATTRIBUTE_DATA();
	const auto native = QDir::toNativeSeparators(entry.path);
	const auto found = GetFileAttributesExW(
		reinterpret_cast<LPCWSTR>(native.utf16()),
		GetFileExInfoStandard,
		&data);
	if (found) {
		const auto time = [](const FILETIME &value) {
			const auto ticks = (qint64(value.dwHighDateTime) << 32)
				| qint64(value.dwLowDateTime);
			return ticks / 10000 - kFileTimeUnixEpochMs;
		};
		result.folder = (data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
		result.size = result.folder
			? qint64()
			: ((qint64(data.nFileSizeHigh) << 32) | data.nFileSizeLow);
		result.modified = time(data.ftLastWriteTime);
		result.created = time(data.ftCreationTime);
	}
#endif // Q_OS_WIN
	return result;
}

[[nodiscard]] bool IsLink(const QFileInfo &info) {
	return info.isSymLink() || info.isJunction();
}

[[nodiscard]] bool NamedTdata(const QString &path) {
	const auto parts = path.split('/', Qt::SkipEmptyParts);
	return ranges::any_of(parts, [](const QString &part) {
		return !part.compare(u"tdata"_q, Qt::CaseInsensitive);
	});
}

[[nodiscard]] QString Canonical(const QString &path) {
	auto head = path;
	auto tail = QString();
	while (true) {
		const auto real = RealPath(head);
		if (!real.isEmpty()) {
			return QDir::cleanPath(real + tail);
		}
		const auto slash = head.lastIndexOf('/');
		if (slash < 0) {
			return path;
		}
		const auto keep = (slash == 0 || head[slash - 1] == ':')
			? (slash + 1)
			: slash;
		if (keep >= head.size()) {
			return path;
		}
		tail = head.mid(slash) + tail;
		head = head.left(keep);
	}
}

[[nodiscard]] Areas CanonicalAreas(const Areas &areas) {
	auto result = Areas{
		.root = Canonical(areas.root),
		.data = Canonical(areas.data),
		.scripts = Canonical(areas.scripts),
		.install = Canonical(areas.install),
	};
	for (const auto &folder : areas.tele) {
		result.tele.push_back(Canonical(folder));
	}
	return result;
}

bool ClientFolders::holds(const QString &path) {
	auto folder = QDir::cleanPath(path);
	while (!folder.isEmpty()) {
		if (marked(folder)) {
			return true;
		}
		const auto parent = QFileInfo(folder).absolutePath();
		if (parent == folder) {
			break;
		}
		folder = parent;
	}
	return false;
}

bool ClientFolders::marked(const QString &folder) {
	const auto i = _known.find(folder);
	if (i != end(_known)) {
		return i->second;
	}
	using Flag = QDirListing::IteratorFlag;
	const auto name = QFileInfo(folder).fileName();
	auto result = !name.compare(u"tdata"_q, Qt::CaseInsensitive);
	if (!result && !ShortcutName(folder)) {
		for (const auto &entry : QDirListing(folder, Flag::IncludeHidden)) {
			const auto file = entry.fileName();
			if (file.startsWith(u"key_data"_q, Qt::CaseInsensitive)) {
				result = true;
				break;
			}
		}
	}
	_known.emplace(folder, result);
	return result;
}

[[nodiscard]] QString Guarded(
		const Areas &areas,
		const QString &path,
		bool destructive,
		ClientFolders *clients) {
	if (PathInside(path, areas.root)) {
		return QString();
	}
	for (const auto &folder : areas.tele) {
		if (Within(path, folder)) {
			return path + u" is tele's own data"_q;
		} else if (destructive && Within(folder, path)) {
			return path + u" contains tele's own data"_q;
		}
	}
	if (path.compare(areas.data, Qt::CaseInsensitive) == 0) {
		return path + u" holds the file areas of all scripts"_q;
	} else if (Within(path, areas.data)) {
		return path + u" is another script's file area"_q;
	} else if (destructive && Within(areas.data, path)) {
		return path + u" contains the file areas of all scripts"_q;
	} else if (Within(path, areas.scripts)) {
		return path + u" is in the scripts folder"_q;
	} else if (destructive && Within(areas.scripts, path)) {
		return path + u" contains the scripts folder"_q;
	} else if (Within(path, areas.install)) {
		return path + u" is in tele's install folder"_q;
	} else if (destructive && Within(areas.install, path)) {
		return path + u" contains tele's install folder"_q;
	} else if (NamedTdata(path) || (clients && clients->holds(path))) {
		return path + u" is another Telegram app's data"_q;
	}
	return QString();
}

[[nodiscard]] QString Refusal(
		const Areas &areas,
		const Areas &canonical,
		const QString &path,
		bool own,
		bool destructive,
		ClientFolders &clients) {
	const auto real = Canonical(path);
	if (own) {
		return PathInside(real, canonical.root)
			? QString()
			: (path + u" leads out of the script's file area"_q);
	}
	const auto reason = Guarded(areas, path, destructive, &clients);
	return reason.isEmpty()
		? Guarded(canonical, real, destructive, &clients)
		: reason;
}

[[nodiscard]] QString RefusalInTree(
		const QString &folder,
		const Fn<QString(const QString&)> &check) {
	for (const auto &entry : ListFolder(folder)) {
		auto reason = check(entry.path);
		if (reason.isEmpty()
			&& !entry.shortcut
			&& !IsLink(entry.info)
			&& entry.info.isDir()) {
			reason = RefusalInTree(entry.path, check);
		}
		if (!reason.isEmpty()) {
			return reason;
		}
	}
	return QString();
}

[[nodiscard]] std::optional<Outcome> Refuse(
		const Areas &areas,
		const Target &target,
		bool destructive,
		bool tree,
		const QString &method) {
	if (target.own && !QDir().mkpath(areas.root)) {
		return Fail(
			"internal",
			method + u": can't create the file area "_q + areas.root);
	}
	const auto canonical = CanonicalAreas(areas);
	auto clients = ClientFolders();
	auto reason = Refusal(
		areas,
		canonical,
		target.path,
		target.own,
		destructive,
		clients);
	const auto info = QFileInfo(target.path);
	if (reason.isEmpty() && tree && info.isDir()) {
		const auto root = IsLink(info) ? Canonical(target.path) : target.path;
		reason = RefusalInTree(root, [&](const QString &path) {
			return Refusal(
				areas,
				canonical,
				path,
				target.own,
				destructive,
				clients);
		});
	}
	if (reason.isEmpty()) {
		return std::nullopt;
	}
	return Fail("forbidden", method + u": "_q + reason);
}

[[nodiscard]] qint64 SizeOf(const QString &path) {
	const auto info = QFileInfo(path);
	if (!info.exists()) {
		return 0;
	} else if (!info.isDir()) {
		return info.size();
	}
	auto result = qint64();
	for (const auto &entry : ListFolder(path)) {
		if (entry.shortcut) {
			result += ShortcutInfo(entry).size;
		} else if (IsLink(entry.info)) {
			continue;
		} else if (entry.info.isDir()) {
			result += SizeOf(entry.path);
		} else {
			result += entry.info.size();
		}
	}
	return result;
}

[[nodiscard]] std::optional<Outcome> OverQuota(
		const Areas &areas,
		qint64 added,
		qint64 freed,
		const QString &method) {
	if (added <= freed
		|| SizeOf(areas.root) - freed + added <= kAreaQuota) {
		return std::nullopt;
	}
	return Fail("quota-exceeded", QuotaMessage(method));
}

[[nodiscard]] Outcome Missing(const QString &method, const QString &path) {
	return Fail(
		"not-found",
		method + u": there's nothing at "_q + path);
}

[[nodiscard]] Info InfoOf(const QFileInfo &info) {
	const auto modified = info.lastModified();
	const auto born = info.birthTime();
	const auto folder = info.isDir();
	return Info{
		.name = info.fileName(),
		.folder = folder,
		.size = folder ? qint64() : info.size(),
		.modified = modified.toMSecsSinceEpoch(),
		.created = (born.isValid() ? born : modified).toMSecsSinceEpoch(),
	};
}

[[nodiscard]] JSValue InfoObject(
		JSContext *ctx,
		const Info &info,
		bool detailed) {
	auto result = JS_NewObject(ctx);
	if (!detailed) {
		JS_SetPropertyStr(ctx, result, "name", NewString(ctx, info.name));
	}
	JS_SetPropertyStr(
		ctx,
		result,
		"kind",
		JS_NewString(ctx, info.folder ? "folder" : "file"));
	JS_SetPropertyStr(ctx, result, "size", JS_NewInt64(ctx, info.size));
	JS_SetPropertyStr(
		ctx,
		result,
		"modified",
		JS_NewInt64(ctx, info.modified));
	if (detailed) {
		JS_SetPropertyStr(
			ctx,
			result,
			"created",
			JS_NewInt64(ctx, info.created));
	}
	return result;
}

[[nodiscard]] bool CopyTree(const QString &from, const QString &to) {
	if (!QDir().mkpath(to)) {
		return false;
	}
	for (const auto &entry : ListFolder(from)) {
		if (entry.shortcut || IsLink(entry.info)) {
			continue;
		}
		const auto destination = to + '/' + entry.name;
		const auto copied = entry.info.isDir()
			? CopyTree(entry.path, destination)
			: QFile::copy(entry.path, destination);
		if (!copied) {
			return false;
		}
	}
	return true;
}

[[nodiscard]] bool RemoveFile(const QString &path) {
	if (QFile::remove(path)) {
		return true;
	}
	QFile::setPermissions(
		path,
		QFile::permissions(path) | QFile::WriteOwner | QFile::WriteUser);
	return QFile::remove(path);
}

[[nodiscard]] bool RemoveTree(const QString &folder) {
	for (const auto &entry : ListFolder(folder)) {
		const auto &path = entry.path;
		const auto removed = (entry.shortcut || IsLink(entry.info))
			? (QFile::remove(path) || QDir().rmdir(path))
			: entry.info.isDir()
			? RemoveTree(path)
			: RemoveFile(path);
		if (!removed) {
			return false;
		}
	}
	return QDir().rmdir(folder);
}

[[nodiscard]] Outcome DoRead(
		const Areas &areas,
		const Target &target,
		bool text,
		const QString &method) {
	if (auto refusal = Refuse(areas, target, false, false, method)) {
		return *refusal;
	}
	const auto info = QFileInfo(target.path);
	if (!info.exists()) {
		return Missing(method, target.path);
	} else if (info.isDir()) {
		return Fail(
			"unsupported",
			method + u": "_q + target.path + u" is a folder"_q);
	} else if (info.size() > kReadLimit) {
		return Fail(
			"quota-exceeded",
			method + u": %1 is over %2 MB"_q.arg(
				target.path,
				QString::number(kReadLimit / (1024 * 1024))));
	}
	auto file = QFile(target.path);
	if (!file.open(QIODevice::ReadOnly)) {
		return Fail(
			"internal",
			method
				+ u": can't read "_q
				+ target.path
				+ u": "_q
				+ file.errorString());
	}
	auto bytes = file.readAll();
	if (!text) {
		return Done([=](JSContext *ctx) { return NewBytes(ctx, bytes); });
	} else if (bytes.startsWith("\xEF\xBB\xBF")) {
		bytes.remove(0, 3);
	}
	return Done([=](JSContext *ctx) {
		return JS_NewStringLen(ctx, bytes.constData(), bytes.size());
	});
}

[[nodiscard]] Outcome DoWrite(
		const Areas &areas,
		const Target &target,
		const QByteArray &bytes,
		bool append,
		const QString &method) {
	const auto lock = std::lock_guard(ChangeMutex());
	if (auto refusal = Refuse(areas, target, false, false, method)) {
		return *refusal;
	}
	const auto info = QFileInfo(target.path);
	if (info.isDir()) {
		return Fail(
			"unsupported",
			method + u": "_q + target.path + u" is a folder"_q);
	} else if (target.own) {
		const auto freed = (info.exists() && !append)
			? info.size()
			: qint64();
		if (auto over = OverQuota(areas, bytes.size(), freed, method)) {
			return *over;
		}
	}
	const auto failed = [&](const QString &reason) {
		return Fail(
			"internal",
			method + u": can't write "_q + target.path + u": "_q + reason);
	};
	if (!QDir().mkpath(info.absolutePath())) {
		return failed(u"can't create its folder"_q);
	} else if (append) {
		auto file = QFile(target.path);
		if (!file.open(QIODevice::WriteOnly | QIODevice::Append)
			|| file.write(bytes) != bytes.size()) {
			return failed(file.errorString());
		}
		return Done();
	}
	auto file = QSaveFile(target.path);
	file.setDirectWriteFallback(true);
	if (!file.open(QIODevice::WriteOnly)
		|| file.write(bytes) != bytes.size()
		|| !file.commit()) {
		return failed(file.errorString());
	}
	return Done();
}

[[nodiscard]] Outcome DoList(
		const Areas &areas,
		const Target &target,
		const QString &method) {
	if (auto refusal = Refuse(areas, target, false, false, method)) {
		return *refusal;
	}
	const auto info = QFileInfo(target.path);
	if (!info.exists()) {
		return Missing(method, target.path);
	} else if (!info.isDir()) {
		return Fail(
			"unsupported",
			method + u": "_q + target.path + u" is a file"_q);
	}
	auto entries = std::vector<Info>();
	for (const auto &entry : ListFolder(target.path)) {
		entries.push_back(entry.shortcut
			? ShortcutInfo(entry)
			: InfoOf(entry.info));
	}
	ranges::sort(entries, std::less<>(), &Info::name);
	return Done([=](JSContext *ctx) {
		auto result = JS_NewArray(ctx);
		auto index = uint32_t();
		for (const auto &entry : entries) {
			JS_SetPropertyUint32(
				ctx,
				result,
				index++,
				InfoObject(ctx, entry, false));
		}
		return result;
	});
}

[[nodiscard]] Outcome DoStat(
		const Areas &areas,
		const Target &target,
		const QString &method) {
	if (auto refusal = Refuse(areas, target, false, false, method)) {
		return *refusal;
	}
	const auto info = QFileInfo(target.path);
	if (!info.exists()) {
		return Done([](JSContext*) { return JS_NULL; });
	}
	const auto result = InfoOf(info);
	return Done([=](JSContext *ctx) {
		return InfoObject(ctx, result, true);
	});
}

[[nodiscard]] Outcome DoExists(
		const Areas &areas,
		const Target &target,
		const QString &method) {
	if (auto refusal = Refuse(areas, target, false, false, method)) {
		return *refusal;
	}
	const auto exists = QFileInfo(target.path).exists();
	return Done([=](JSContext *ctx) { return JS_NewBool(ctx, exists); });
}

[[nodiscard]] Outcome DoMkdir(
		const Areas &areas,
		const Target &target,
		bool recursive,
		const QString &method) {
	const auto lock = std::lock_guard(ChangeMutex());
	if (auto refusal = Refuse(areas, target, false, false, method)) {
		return *refusal;
	}
	const auto info = QFileInfo(target.path);
	if (info.exists()) {
		return info.isDir()
			? Done()
			: Fail(
				"unsupported",
				method + u": "_q + target.path + u" is a file"_q);
	}
	const auto parent = info.absolutePath();
	if (!recursive && !QFileInfo(parent).isDir()) {
		return Fail(
			"not-found",
			method + u": there's no folder "_q + parent);
	}
	const auto made = recursive
		? QDir().mkpath(target.path)
		: QDir().mkdir(target.path);
	return made
		? Done()
		: Fail("internal", method + u": can't create "_q + target.path);
}

[[nodiscard]] Outcome DoRemove(
		const Areas &areas,
		const Target &target,
		bool recursive,
		const QString &method) {
	const auto lock = std::lock_guard(ChangeMutex());
	if (auto refusal = Refuse(areas, target, true, recursive, method)) {
		return *refusal;
	}
	const auto info = QFileInfo(target.path);
	if (!info.exists() && !IsLink(info)) {
		return Missing(method, target.path);
	}
	const auto failed = Fail(
		"internal",
		method + u": can't remove "_q + target.path);
	if (IsLink(info)) {
		return (QFile::remove(target.path) || QDir().rmdir(target.path))
			? Done()
			: failed;
	} else if (!info.isDir()) {
		return QFile::remove(target.path) ? Done() : failed;
	} else if (recursive) {
		return RemoveTree(target.path) ? Done() : failed;
	} else if (!ListFolder(target.path).empty()) {
		return Fail(
			"unsupported",
			method
				+ u": "_q
				+ target.path
				+ u" isn't empty, pass { recursive: true }"_q);
	}
	return QDir().rmdir(target.path) ? Done() : failed;
}

[[nodiscard]] Outcome DoRename(
		const Areas &areas,
		const Target &from,
		const Target &to,
		const QString &method) {
	const auto lock = std::lock_guard(ChangeMutex());
	if (auto refusal = Refuse(areas, from, true, true, method)) {
		return *refusal;
	} else if (auto blocked = Refuse(areas, to, true, false, method)) {
		return *blocked;
	}
	const auto source = QFileInfo(from.path);
	if (!source.exists() && !source.isSymLink()) {
		return Missing(method, from.path);
	} else if (from.path == to.path) {
		return Done();
	} else if (PathInside(to.path, from.path)) {
		return Fail(
			"unsupported",
			method + u": can't move "_q + from.path + u" into itself"_q);
	}
	const auto target = QFileInfo(to.path);
	const auto same = target.exists() && (target == source);
	const auto replace = target.exists() && !same;
	if (replace && (target.isDir() || source.isDir())) {
		return Fail(
			"unsupported",
			method + u": "_q + to.path + u" already exists"_q);
	} else if (to.own && !from.own) {
		const auto freed = replace ? target.size() : qint64();
		if (auto over = OverQuota(areas, SizeOf(from.path), freed, method)) {
			return *over;
		}
	}
	const auto failed = Fail(
		"internal",
		method + u": can't move "_q + from.path + u" to "_q + to.path);
	if (!QDir().mkpath(target.absolutePath())
		|| (replace && !QFile::remove(to.path))) {
		return failed;
	}
	const auto moved = (source.isDir() && !source.isSymLink())
		? QDir().rename(from.path, to.path)
		: QFile::rename(from.path, to.path);
	return moved ? Done() : failed;
}

[[nodiscard]] Outcome DoCopy(
		const Areas &areas,
		const Target &from,
		const Target &to,
		const QString &method) {
	const auto lock = std::lock_guard(ChangeMutex());
	if (auto refusal = Refuse(areas, from, false, true, method)) {
		return *refusal;
	} else if (auto blocked = Refuse(areas, to, true, false, method)) {
		return *blocked;
	}
	const auto source = QFileInfo(from.path);
	if (!source.exists()) {
		return Missing(method, from.path);
	}
	const auto target = QFileInfo(to.path);
	const auto failed = Fail(
		"internal",
		method + u": can't copy "_q + from.path + u" to "_q + to.path);
	if (source.isDir()) {
		if (target.exists()) {
			return Fail(
				"unsupported",
				method + u": "_q + to.path + u" already exists"_q);
		} else if (PathInside(to.path, from.path)) {
			return Fail(
				"unsupported",
				method
					+ u": can't copy "_q
					+ from.path
					+ u" into itself"_q);
		} else if (to.own) {
			const auto added = SizeOf(from.path);
			if (auto over = OverQuota(areas, added, qint64(), method)) {
				return *over;
			}
		}
		return CopyTree(from.path, to.path) ? Done() : failed;
	} else if (target.isDir()) {
		return Fail(
			"unsupported",
			method + u": "_q + to.path + u" is a folder"_q);
	} else if (target.exists() && target == source) {
		return Fail(
			"unsupported",
			method + u": "_q + to.path + u" is the same file"_q);
	} else if (to.own) {
		const auto freed = target.exists() ? target.size() : qint64();
		if (auto over = OverQuota(areas, source.size(), freed, method)) {
			return *over;
		}
	}
	if (!QDir().mkpath(target.absolutePath())
		|| (target.exists() && !QFile::remove(to.path))
		|| !QFile::copy(from.path, to.path)) {
		return failed;
	}
	return Done();
}

void Settle(const Pending &pending, const Outcome &outcome) {
	if (outcome.code) {
		Reject(pending, outcome.code, outcome.message);
	} else if (outcome.value) {
		Resolve(pending, outcome.value);
	} else {
		Resolve(pending, [](JSContext*) { return JS_UNDEFINED; });
	}
}

JSValue Run(JSContext *ctx, int abortId, Fn<Outcome()> work) {
	const auto made = NewPending(ctx);
	if (JS_IsException(made.second)) {
		return made.second;
	}
	const auto pending = made.first;
	const auto skipped = std::make_shared<std::atomic<bool>>(false);
	if (const auto instance = pending.instance.get()) {
		instance->abortable(pending.key, abortId, [=] {
			*skipped = true;
		});
	}
	crl::async([=] {
		auto outcome = skipped->load() ? Outcome() : work();
		crl::on_main([=, outcome = std::move(outcome)] {
			Settle(pending, outcome);
		});
	});
	return made.second;
}

[[nodiscard]] QString MethodName(Op op) {
	switch (op) {
	case Op::ReadText: return u"tg.fs.readText"_q;
	case Op::ReadBytes: return u"tg.fs.readBytes"_q;
	case Op::WriteText: return u"tg.fs.writeText"_q;
	case Op::WriteBytes: return u"tg.fs.writeBytes"_q;
	case Op::List: return u"tg.fs.list"_q;
	case Op::Stat: return u"tg.fs.stat"_q;
	case Op::Exists: return u"tg.fs.exists"_q;
	case Op::Mkdir: return u"tg.fs.mkdir"_q;
	case Op::Remove: return u"tg.fs.remove"_q;
	case Op::Rename: return u"tg.fs.rename"_q;
	case Op::Copy: return u"tg.fs.copy"_q;
	case Op::Root: break;
	}
	return u"tg.fs.root"_q;
}

[[nodiscard]] int AbortIndex(Op op) {
	switch (op) {
	case Op::WriteText:
	case Op::WriteBytes: return 3;
	case Op::Mkdir:
	case Op::Remove:
	case Op::Rename:
	case Op::Copy: return 2;
	default: return 1;
	}
}

[[nodiscard]] Access FirstAccess(Op op) {
	switch (op) {
	case Op::WriteText:
	case Op::WriteBytes:
	case Op::Mkdir: return Access::Write;
	case Op::Remove:
	case Op::Rename: return Access::Destroy;
	default: return Access::Read;
	}
}

[[nodiscard]] bool NamedFolder(const QString &head) {
	static const auto names = QStringList{
		u"~"_q,
		u"home"_q,
		u"documents"_q,
		u"downloads"_q,
		u"desktop"_q,
		u"pictures"_q,
		u"music"_q,
		u"videos"_q,
		u"temp"_q,
	};
	return names.contains(head);
}

[[nodiscard]] bool ValidPath(const QString &path) {
	if (path.isEmpty() || path.contains(QChar(0))) {
		return false;
	}
#ifdef Q_OS_WIN
	if (path.startsWith(u"//./"_q) || path.startsWith(u"//?/"_q)) {
		return false;
	}
	const auto parts = path.split('/', Qt::SkipEmptyParts);
	for (auto i = 0; i != int(parts.size()); ++i) {
		const auto &part = parts[i];
		if (part == u"."_q || part == u".."_q) {
			continue;
		} else if (part.endsWith('.')
			|| part.endsWith(' ')
			|| ShortcutName(part)) {
			return false;
		}
		for (const auto ch : part) {
			if (ch.unicode() < 32 || u"<>\"|?*"_q.contains(ch)) {
				return false;
			}
		}
		const auto colon = part.indexOf(':');
		if (colon >= 0
			&& !(i == 0 && colon == 1 && part.size() == 2)) {
			return false;
		}
	}
#endif
	return true;
}

[[nodiscard]] bool AreaOnly(JSContext *ctx, const QString &method) {
	if constexpr (::Platform::IsMobile()) {
		ThrowTeleError(
			ctx,
			"unsupported",
			method + u": on phones scripts only use their file area"_q);
		return true;
	}
	return false;
}

[[nodiscard]] bool NetworkPath(const QString &path) {
	return path.startsWith(u"//"_q);
}

[[nodiscard]] QString NetworkRefusal(
		not_null<Instance*> instance,
		const QString &raw,
		const QString &path,
		Capability capability) {
	if (!NetworkPath(raw) && !NetworkPath(path)) {
		return QString();
	}
	const auto &grants = instance->permissions().grants();
	const auto granted = ranges::any_of(grants, [&](const Grant &grant) {
		const auto folder = (grant.capability == capability)
			? ResolveScopeFolder(grant.scope)
			: QString();
		return NetworkPath(folder) && PathInside(path, folder);
	});
	return granted
		? QString()
		: (path
			+ u" is a network path, only a grant that names its share "
			"covers it"_q);
}

[[nodiscard]] std::optional<Target> ResolveTarget(
		JSContext *ctx,
		const Areas &areas,
		JSValueConst value,
		Access access,
		const QString &method) {
	if (!JS_IsString(value)) {
		const auto text = (method + u": a path is a string"_q).toUtf8();
		JS_ThrowTypeError(ctx, "%s", text.constData());
		return std::nullopt;
	}
	auto raw = FromStd(ToStd(ctx, value));
	raw.replace('\\', '/');
	if (!ValidPath(raw)) {
		const auto text = (method
			+ u": '"_q
			+ QString(raw).replace(QChar(0), u"\\0"_q)
			+ u"' isn't a valid path"_q).toUtf8();
		JS_ThrowTypeError(ctx, "%s", text.constData());
		return std::nullopt;
	}
	const auto slash = raw.indexOf('/');
	const auto head = (slash < 0) ? raw : raw.left(slash);
	auto path = QString();
	if (NamedFolder(head)) {
		path = ResolveScopeFolder(raw.toStdString());
		if (path.isEmpty()) {
			ThrowTeleError(
				ctx,
				"not-found",
				method + u": this system has no '"_q + head + u"' folder"_q);
			return std::nullopt;
		}
	} else if (QDir::isAbsolutePath(raw)) {
		path = QDir::cleanPath(QFileInfo(raw).absoluteFilePath());
	} else {
		path = QDir::cleanPath(areas.root + '/' + raw);
		if (!PathInside(path, areas.root)) {
			ThrowTeleError(
				ctx,
				"forbidden",
				method
					+ u": '"_q
					+ raw
					+ u"' leads out of the script's file area"_q);
			return std::nullopt;
		}
		return Target{ .path = path, .own = true };
	}
	if (PathInside(path, areas.root)) {
		return Target{ .path = path, .own = true };
	}
	const auto instance = Instance::From(ctx);
	if (!instance) {
		JS_ThrowInternalError(ctx, "the script was stopped");
		return std::nullopt;
	}
	if (AreaOnly(ctx, method)) {
		return std::nullopt;
	}
	const auto read = (access == Access::Read);
	const auto capability = read ? Capability::FsRead : Capability::FsWrite;
	auto reason = NetworkRefusal(instance, raw, path, capability);
	if (reason.isEmpty()) {
		reason = Guarded(areas, path, access == Access::Destroy, nullptr);
	}
	if (!reason.isEmpty()) {
		ThrowTeleError(ctx, "forbidden", method + u": "_q + reason);
		return std::nullopt;
	}
	const auto scope = path.toStdString();
	if (!Permitted(
			ctx,
			capability,
			scope,
			read ? "tg.fs.read" : "tg.fs.write")) {
		return std::nullopt;
	}
	return Target{ .path = path };
}

[[nodiscard]] std::optional<QByteArray> WriteData(
		JSContext *ctx,
		Op op,
		JSValueConst value,
		const Target &target,
		const QString &method) {
	if (op == Op::WriteText) {
		if (!JS_IsString(value)) {
			const auto text = (method + u": text is a string"_q).toUtf8();
			JS_ThrowTypeError(ctx, "%s", text.constData());
			return std::nullopt;
		}
		auto length = int64_t();
		if (JS_GetLength(ctx, value, &length) < 0) {
			return std::nullopt;
		} else if (target.own && length > kAreaQuota) {
			ThrowTeleError(ctx, "quota-exceeded", QuotaMessage(method));
			return std::nullopt;
		}
		auto size = size_t();
		const auto data = JS_ToCStringLen(ctx, &size, value);
		if (!data) {
			return std::nullopt;
		}
		auto result = QByteArray(data, int(size));
		JS_FreeCString(ctx, data);
		return result;
	}
	auto result = BytesFrom(ctx, value);
	if (!result) {
		const auto text = (method
			+ u": bytes are a Uint8Array or an ArrayBuffer"_q).toUtf8();
		JS_ThrowTypeError(ctx, "%s", text.constData());
	}
	return result;
}

JSValue NativeFs(
		JSContext *ctx,
		JSValueConst self,
		int argc,
		JSValueConst *argv,
		int magic) {
	const auto instance = Instance::From(ctx);
	if (!instance) {
		return JS_ThrowInternalError(ctx, "the script was stopped");
	}
	const auto areas = AreasOf(instance);
	const auto op = Op(magic);
	if (op == Op::Root) {
		return NewString(ctx, areas.root);
	}
	const auto method = MethodName(op);
	const auto arg = [&](int index) -> JSValueConst {
		return (index < argc) ? argv[index] : JS_UNDEFINED;
	};
	const auto flag = [&](int index) {
		return (index < argc) && (JS_ToBool(ctx, argv[index]) > 0);
	};
	const auto first = ResolveTarget(
		ctx,
		areas,
		arg(0),
		FirstAccess(op),
		method);
	if (!first) {
		return JS_EXCEPTION;
	}
	const auto target = *first;
	auto abortId = int32_t();
	if (AbortIndex(op) < argc && JS_IsNumber(argv[AbortIndex(op)])) {
		JS_ToInt32(ctx, &abortId, argv[AbortIndex(op)]);
	}
	switch (op) {
	case Op::ReadText:
	case Op::ReadBytes: {
		const auto text = (op == Op::ReadText);
		return Run(ctx, abortId, [=] { return DoRead(areas, target, text, method); });
	}
	case Op::WriteText:
	case Op::WriteBytes: {
		const auto bytes = WriteData(ctx, op, arg(1), target, method);
		if (!bytes) {
			return JS_EXCEPTION;
		} else if (target.own && bytes->size() > kAreaQuota) {
			return ThrowTeleError(ctx, "quota-exceeded", QuotaMessage(method));
		}
		const auto data = *bytes;
		const auto append = flag(2);
		return Run(ctx, abortId, [=] {
			return DoWrite(areas, target, data, append, method);
		});
	}
	case Op::List:
		return Run(ctx, abortId, [=] { return DoList(areas, target, method); });
	case Op::Stat:
		return Run(ctx, abortId, [=] { return DoStat(areas, target, method); });
	case Op::Exists:
		return Run(ctx, abortId, [=] { return DoExists(areas, target, method); });
	case Op::Mkdir: {
		const auto recursive = flag(1);
		return Run(ctx, abortId, [=] {
			return DoMkdir(areas, target, recursive, method);
		});
	}
	case Op::Remove: {
		const auto recursive = flag(1);
		return Run(ctx, abortId, [=] {
			return DoRemove(areas, target, recursive, method);
		});
	}
	case Op::Rename:
	case Op::Copy: {
		const auto second = ResolveTarget(
			ctx,
			areas,
			arg(1),
			Access::Destroy,
			method);
		if (!second) {
			return JS_EXCEPTION;
		}
		const auto to = *second;
		if (op == Op::Rename) {
			return Run(ctx, abortId, [=] {
				return DoRename(areas, target, to, method);
			});
		}
		return Run(ctx, abortId, [=] { return DoCopy(areas, target, to, method); });
	}
	case Op::Root: break;
	}
	return JS_UNDEFINED;
}

} // namespace

void AddFsNatives(JSContext *ctx, JSValueConst natives) {
	AddNatives(ctx, natives, {
		{ "fsRoot", NativeFs, 0, int(Op::Root) },
		{ "fsReadText", NativeFs, 1, int(Op::ReadText) },
		{ "fsReadBytes", NativeFs, 1, int(Op::ReadBytes) },
		{ "fsWriteText", NativeFs, 3, int(Op::WriteText) },
		{ "fsWriteBytes", NativeFs, 3, int(Op::WriteBytes) },
		{ "fsList", NativeFs, 1, int(Op::List) },
		{ "fsStat", NativeFs, 1, int(Op::Stat) },
		{ "fsExists", NativeFs, 1, int(Op::Exists) },
		{ "fsMkdir", NativeFs, 2, int(Op::Mkdir) },
		{ "fsRemove", NativeFs, 2, int(Op::Remove) },
		{ "fsRename", NativeFs, 2, int(Op::Rename) },
		{ "fsCopy", NativeFs, 2, int(Op::Copy) },
	});
}

bool ShortcutName(const QString &path) {
#ifdef Q_OS_WIN
	static const auto extensions = std::array{
		u".lnk"_q,
		u".scf"_q,
		u".url"_q,
	};
	return ranges::any_of(extensions, [&](const QString &extension) {
		return path.endsWith(extension, Qt::CaseInsensitive);
	});
#else // Q_OS_WIN
	return false;
#endif // Q_OS_WIN
}

QString FsAreaFolder(const QString &scriptId) {
	return AreaOf(DataRoot(), scriptId);
}

Fn<SaveTarget()> PrepareSaveTarget(
		JSContext *ctx,
		const QString &path,
		qint64 size,
		const QString &method) {
	const auto instance = Instance::From(ctx);
	if (!instance) {
		JS_ThrowInternalError(ctx, "the script was stopped");
		return nullptr;
	}
	auto raw = path;
	raw.replace('\\', '/');
	if (!ValidPath(raw) || !QDir::isAbsolutePath(raw)) {
		const auto text = (method
			+ u": '"_q
			+ QString(raw).replace(QChar(0), u"\\0"_q)
			+ u"' isn't a valid path"_q).toUtf8();
		JS_ThrowTypeError(ctx, "%s", text.constData());
		return nullptr;
	}
	const auto areas = AreasOf(instance);
	const auto clean = QDir::cleanPath(QFileInfo(raw).absoluteFilePath());
	const auto own = PathInside(clean, areas.root);
	if (!own) {
		if (AreaOnly(ctx, method)) {
			return nullptr;
		}
		auto reason = NetworkRefusal(
			instance,
			raw,
			clean,
			Capability::FsWrite);
		if (reason.isEmpty()) {
			reason = Guarded(areas, clean, false, nullptr);
		}
		if (!reason.isEmpty()) {
			ThrowTeleError(ctx, "forbidden", method + u": "_q + reason);
			return nullptr;
		} else if (!Permitted(
				ctx,
				Capability::FsWrite,
				clean.toStdString(),
				"tg.downloadMedia({ saveTo })")) {
			return nullptr;
		}
	}
	return [=] {
		auto clients = ClientFolders();
		const auto reason = Refusal(
			areas,
			CanonicalAreas(areas),
			clean,
			own,
			false,
			clients);
		if (!reason.isEmpty()) {
			return SaveTarget{
				.code = "forbidden",
				.error = method + u": "_q + reason,
			};
		}
		const auto info = QFileInfo(clean);
		if (own) {
			const auto freed = info.isFile() ? info.size() : qint64();
			if (OverQuota(areas, size, freed, method)) {
				return SaveTarget{
					.code = "quota-exceeded",
					.error = QuotaMessage(method),
				};
			}
		}
		const auto folder = info.isDir();
		if (!folder && !QDir().mkpath(info.absolutePath())) {
			return SaveTarget{
				.code = "internal",
				.error = method
					+ u": can't write "_q
					+ clean
					+ u": "_q
					+ u"can't create its folder"_q,
			};
		}
		return SaveTarget{ .path = clean, .folder = folder };
	};
}

std::string_view FsTypings() {
	return R"TS(
declare module 'tele' {
  export interface Tg {
    readonly fs: Fs
  }

  export interface FsEntry {
    name: string
    kind: 'file' | 'folder'
    size: number
    modified: number
  }

  export interface FsStat {
    kind: 'file' | 'folder'
    size: number
    modified: number
    created: number
  }

  export interface FsOptions {
    signal?: AbortSignal | null
  }

  export interface Fs {
    readonly root: string
    readText(path: string, options?: FsOptions): Promise<string>
    readBytes(path: string, options?: FsOptions): Promise<Uint8Array>
    writeText(
      path: string,
      text: string,
      options?: FsOptions & { append?: boolean },
    ): Promise<void>
    writeBytes(
      path: string,
      bytes: Uint8Array | ArrayBuffer | ArrayBufferView,
      options?: FsOptions & { append?: boolean },
    ): Promise<void>
    list(path?: string, options?: FsOptions): Promise<FsEntry[]>
    stat(path: string, options?: FsOptions): Promise<FsStat | null>
    exists(path: string, options?: FsOptions): Promise<boolean>
    mkdir(path: string, options?: FsOptions & { recursive?: boolean }): Promise<void>
    remove(path: string, options?: FsOptions & { recursive?: boolean }): Promise<void>
    rename(from: string, to: string, options?: FsOptions): Promise<void>
    copy(from: string, to: string, options?: FsOptions): Promise<void>
  }
}
)TS";
}

} // namespace Tele::Scripting
