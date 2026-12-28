#include "tele/tele_updater.h"

#include "base/platform/base_platform_file_utilities.h"
#include "base/timer.h"
#include "base/zlib_help.h"
#include "core/application.h"
#include "core/update_verify.h"
#include "core/version.h"
#include "settings.h"
#include "tele/tele_build.h"
#include "tele/tele_launch_flags.h"
#include "tele/tele_lowercase.h"
#include "tele/tele_options.h"
#include "tele/tele_repo.h"

#include <QtCore/QCoreApplication>
#include <QtCore/QCryptographicHash>
#include <QtCore/QDir>
#include <QtCore/QDirIterator>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <QtCore/QPointer>
#include <QtCore/QThread>
#include <QtNetwork/QNetworkAccessManager>
#include <QtNetwork/QNetworkReply>
#include <QtNetwork/QNetworkRequest>

#if defined Q_OS_MACOS
#define __ASSERT_MACROS_DEFINE_VERSIONS_WITHOUT_UNDERSCORES 0
#include <CoreServices/CoreServices.h>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <sys/stat.h>
#include <sys/xattr.h>
#include <unistd.h>
#elif !defined Q_OS_WIN
#include <ksandbox.h>
#endif

namespace Tele {
namespace {

constexpr auto kFirstCheckDelay = 15 * crl::time(1000);
constexpr auto kCheckInterval = 3 * 60 * 60 * crl::time(1000);
constexpr auto kUpToDateShown = 3 * crl::time(1000);
constexpr crl::time kRetryDelays[] = {
	1 * 60 * crl::time(1000),
	5 * 60 * crl::time(1000),
	15 * 60 * crl::time(1000),
	60 * 60 * crl::time(1000),
};
constexpr auto kTransferTimeout = 60 * 1000;
constexpr auto kMaxFeedSize = qint64(64 * 1024);
constexpr auto kMaxZipSize = qint64(512 * 1024 * 1024);
constexpr auto kMaxExeSize = 1024 * 1024 * 1024;
constexpr auto kPublicKeyHex = "b824f455f8a50732a1f062b7e29029a7"
	"7691cab1e88bc23f84187bba26d82ea7";
constexpr auto kFeedUrlPrefix = "https://github.com/nitreojs/tele/releases/"
	"latest/download/tele-update-";

#if defined Q_OS_MACOS
constexpr auto kPlatform = "macos";
constexpr auto kBundleInZip = "tele.app/";
constexpr auto kExeInBundle = "Contents/MacOS/tele";
#elif defined Q_OS_WIN && defined Q_PROCESSOR_X86_64
constexpr auto kPlatform = "win64";
#elif defined Q_OS_LINUX && defined Q_PROCESSOR_X86_64
constexpr auto kPlatform = "linux64";
#else
constexpr auto kPlatform = "";
#endif

#if defined Q_OS_WIN
constexpr auto kExeInZip = "tele.exe";
constexpr auto kHelperInZip = "modules/x64/TelegramWidgetHelper.exe";
constexpr auto kRenameAttempts = 10;
constexpr auto kRenameRetryDelay = 100;
#elif !defined Q_OS_MACOS
constexpr auto kExeInZip = "tele";
constexpr auto kHelperInZip = "TelegramHelpers/TelegramWidgetHelper";
#endif

struct Release {
	QString tag;
	QString url;
	QByteArray zipSha256;
	QByteArray exeSha256;
	QByteArray helperSha256;
	bool helperOnly = false;
};

[[nodiscard]] quint64 RunningVersion() {
	return Core::Updates::MakeUpdateVersion(
		quint32(AppVersion),
		quint32(BuildNumber()));
}

[[nodiscard]] QByteArray Sha256Hex(const QByteArray &data) {
	return QCryptographicHash::hash(
		data,
		QCryptographicHash::Sha256).toHex();
}

[[nodiscard]] QByteArray FileSha256Hex(const QString &path) {
	auto file = QFile(path);
	if (!file.open(QIODevice::ReadOnly)) {
		return QByteArray();
	}
	auto hash = QCryptographicHash(QCryptographicHash::Sha256);
	if (!hash.addData(&file)) {
		return QByteArray();
	}
	return hash.result().toHex();
}

[[nodiscard]] QString InstallPath() {
	return cExeDir() + cExeName();
}

[[nodiscard]] QString MainExePath() {
#ifdef Q_OS_MACOS
	return InstallPath() + '/' + QString::fromLatin1(kExeInBundle);
#else
	return InstallPath();
#endif
}

[[nodiscard]] QString HelperPath() {
#ifdef Q_OS_MACOS
	return QString();
#else
	return cExeDir() + QString::fromLatin1(kHelperInZip);
#endif
}

[[nodiscard]] QString FeedUrl() {
	return QString::fromLatin1(kFeedUrlPrefix)
		+ QString::fromLatin1(kPlatform)
		+ u".json"_q;
}

[[nodiscard]] QString PartName(const Release &release) {
	return QUrl(release.url).fileName() + u".part"_q;
}

void RemoveParts(const QString &keep) {
	const auto mask = u"*-"_q + QString::fromLatin1(kPlatform) + u".zip.part"_q;
	const auto dir = QDir(cExeDir());
	for (const auto &name : dir.entryList({ mask }, QDir::Files)) {
		if (name != keep) {
			QFile::remove(dir.filePath(name));
		}
	}
}

[[nodiscard]] std::optional<qint64> ContentRangeStart(QNetworkReply *reply) {
	const auto header = reply->rawHeader("Content-Range");
	const auto prefix = QByteArray("bytes ");
	const auto dash = header.indexOf('-');
	if (!header.startsWith(prefix) || dash <= prefix.size()) {
		return std::nullopt;
	}
	auto ok = false;
	const auto result = header.mid(
		prefix.size(),
		dash - prefix.size()).trimmed().toLongLong(&ok);
	return ok ? std::make_optional(result) : std::nullopt;
}

[[nodiscard]] std::optional<QString> DisabledReason() {
	if (BuildNumber() <= 0) {
		return QString();
	} else if (!*kPlatform) {
		return u"There are no tele builds for this platform."_q;
	}
#if !defined Q_OS_WIN && !defined Q_OS_MACOS
	if (KSandbox::isInside()) {
		return u"Sandboxed installs don't update themselves."_q;
	}
#endif
	return std::nullopt;
}

[[nodiscard]] bool CanWriteNextToInstall() {
	const auto probe = InstallPath() + u".probe"_q;
	auto file = QFile(probe);
	if (!file.open(QIODevice::WriteOnly)) {
		return false;
	}
	file.close();
	return QFile::remove(probe);
}

#ifdef Q_OS_WIN
[[nodiscard]] bool RenameWithRetries(const QString &from, const QString &to) {
	for (auto attempt = 0; attempt != kRenameAttempts; ++attempt) {
		if (QFile::rename(from, to)) {
			return true;
		}
		QThread::msleep(kRenameRetryDelay);
	}
	return false;
}
#endif

#ifdef Q_OS_MACOS
[[nodiscard]] QString ErrnoText() {
	return QString::fromLocal8Bit(std::strerror(errno));
}

void RegisterBundle(const QString &path) {
	const auto bytes = QFile::encodeName(path);
	const auto url = CFURLCreateFromFileSystemRepresentation(
		kCFAllocatorDefault,
		reinterpret_cast<const UInt8*>(bytes.constData()),
		bytes.size(),
		true);
	if (url) {
		LSRegisterURL(url, true);
		CFRelease(url);
	}
}

void RemoveQuarantine(const QString &root) {
	const auto strip = [](const QString &path) {
		removexattr(
			QFile::encodeName(path).constData(),
			"com.apple.quarantine",
			XATTR_NOFOLLOW);
	};
	strip(root);
	auto i = QDirIterator(
		root,
		QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot,
		QDirIterator::Subdirectories);
	while (i.hasNext()) {
		strip(i.next());
	}
}

[[nodiscard]] bool SafeRelativePath(const QString &path) {
	if (path.contains('\\')) {
		return false;
	}
	for (const auto &part : path.split('/')) {
		if (part.isEmpty() || part == u"."_q || part == u".."_q) {
			return false;
		}
	}
	return true;
}

[[nodiscard]] QString Unpack(const Release &release, const QByteArray &zip) {
	const auto target = InstallPath() + u".new"_q;
	base::Platform::DeleteDirectory(target);
	const auto fail = [&](const QString &error) {
		base::Platform::DeleteDirectory(target);
		return error;
	};
	if (!QDir().mkpath(target)) {
		return fail(u"can't create %1"_q.arg(target));
	}
	auto archive = zlib::FileToRead(zip);
	auto global = unz_global_info();
	if (archive.getGlobalInfo(&global) != UNZ_OK) {
		return fail(u"can't read the archive"_q);
	}
	const auto prefix = QString::fromLatin1(kBundleInZip);
	const auto exeInBundle = QString::fromLatin1(kExeInBundle);
	auto sawExe = false;
	for (auto i = uLong(0); i != global.number_entry; ++i) {
		const auto moved = (i == 0)
			? archive.goToFirstFile()
			: archive.goToNextFile();
		auto info = unz_file_info();
		char name[1024] = { 0 };
		if (moved != UNZ_OK
			|| archive.getCurrentFileInfo(
				&info,
				name,
				sizeof(name) - 1,
				nullptr,
				0,
				nullptr,
				0) != UNZ_OK
			|| info.size_filename >= sizeof(name)) {
			return fail(u"can't read the archive"_q);
		}
		const auto entry = QString::fromUtf8(name, int(info.size_filename));
		if (!entry.startsWith(prefix)) {
			return fail(u"unexpected %1 in the archive"_q.arg(entry));
		}
		auto relative = entry.mid(prefix.size());
		const auto madeOnUnix = ((info.version >> 8) == 3);
		const auto mode = madeOnUnix
			? mode_t(info.external_fa >> 16)
			: mode_t(0);
		const auto directory = relative.isEmpty()
			|| relative.endsWith('/')
			|| S_ISDIR(mode);
		if (relative.endsWith('/')) {
			relative.chop(1);
		}
		if (!relative.isEmpty() && !SafeRelativePath(relative)) {
			return fail(u"unsafe path %1 in the archive"_q.arg(entry));
		}
		const auto path = relative.isEmpty()
			? target
			: (target + '/' + relative);
		const auto encoded = QFile::encodeName(path);
		const auto permissions = mode & 0777;
		if (directory) {
			if (!QDir().mkpath(path)) {
				return fail(u"can't create %1"_q.arg(path));
			}
			::chmod(encoded.constData(), permissions ? permissions : 0755);
			continue;
		}
		QDir().mkpath(QFileInfo(path).path());
		if (S_ISLNK(mode)) {
			const auto link = archive.readCurrentFileContent(4096);
			const auto resolved = QDir::cleanPath(
				QFileInfo(path).path() + '/' + QString::fromUtf8(link));
			if (archive.error() != UNZ_OK
				|| link.isEmpty()
				|| link.startsWith('/')
				|| link.split('/').contains(QByteArray(".."))
				|| !resolved.startsWith(target + '/')) {
				return fail(u"unsafe link %1 in the archive"_q.arg(entry));
			} else if (::symlink(link.constData(), encoded.constData())) {
				return fail(u"can't create %1: %2"_q.arg(path, ErrnoText()));
			}
			continue;
		}
		const auto content = archive.readCurrentFileContent(kMaxExeSize);
		if (archive.error() != UNZ_OK
			|| (content.isEmpty() && info.uncompressed_size > 0)) {
			return fail(u"can't unpack %1 from the archive"_q.arg(entry));
		} else if (relative == exeInBundle) {
			if (Sha256Hex(content) != release.exeSha256) {
				return fail(u"unpacked app doesn't match the feed"_q);
			}
			sawExe = true;
		}
		auto file = QFile(path);
		if (!file.open(QIODevice::WriteOnly)
			|| file.write(content) != content.size()
			|| !file.flush()) {
			return fail(u"can't write %1"_q.arg(path));
		}
		base::Platform::FlushFileData(file);
		file.close();
		::chmod(encoded.constData(), permissions ? permissions : 0644);
	}
	if (!sawExe) {
		return fail(u"the archive has no %1"_q.arg(prefix + exeInBundle));
	}
	RemoveQuarantine(target);
	return QString();
}
#else
[[nodiscard]] QString WriteStaged(
		const QString &path,
		const QByteArray &data,
		QFileDevice::Permissions permissions) {
	const auto newPath = path + u".new"_q;
	QFile::remove(newPath);
	QDir().mkpath(QFileInfo(path).absolutePath());
	auto file = QFile(newPath);
	if (!file.open(QIODevice::WriteOnly)
		|| file.write(data) != data.size()
		|| !file.flush()) {
		file.close();
		QFile::remove(newPath);
		return u"can't write %1"_q.arg(newPath);
	}
#ifndef Q_OS_WIN
	file.setPermissions(permissions);
	base::Platform::FlushFileData(file);
#endif
	return QString();
}

[[nodiscard]] QString Unpack(const Release &release, const QByteArray &zip) {
	auto archive = zlib::FileToRead(zip);
	if (!release.helperSha256.isEmpty()) {
		const auto helper = archive.readFileContent(
			kHelperInZip,
			0,
			kMaxExeSize);
		if (helper.isEmpty() || archive.error() != UNZ_OK) {
			return u"can't unpack %1 from the archive"_q.arg(kHelperInZip);
		} else if (Sha256Hex(helper) != release.helperSha256) {
			return u"unpacked widget helper doesn't match the feed"_q;
		}
		const auto error = WriteStaged(
			HelperPath(),
			helper,
			QFileDevice::ReadOwner
				| QFileDevice::WriteOwner
				| QFileDevice::ExeOwner
				| QFileDevice::ReadGroup
				| QFileDevice::ExeGroup
				| QFileDevice::ReadOther
				| QFileDevice::ExeOther);
		if (!error.isEmpty() || release.helperOnly) {
			return error;
		}
	}
	const auto exe = archive.readFileContent(kExeInZip, 0, kMaxExeSize);
	if (exe.isEmpty() || archive.error() != UNZ_OK) {
		return u"can't unpack %1 from the archive"_q.arg(kExeInZip);
	} else if (Sha256Hex(exe) != release.exeSha256) {
		return u"unpacked exe doesn't match the feed"_q;
	}
	return WriteStaged(
		InstallPath(),
		exe,
		QFile::permissions(InstallPath())
			| QFileDevice::ReadOwner
			| QFileDevice::WriteOwner
			| QFileDevice::ExeOwner);
}

// Puts a staged <path>.new in place, keeping the replaced file as <path>.old.
[[nodiscard]] bool SwapStaged(const QString &path) {
	const auto newPath = path + u".new"_q;
	const auto oldPath = path + u".old"_q;
	QFile::remove(oldPath);
#ifdef Q_OS_WIN
	const auto rename = RenameWithRetries;
#else
	const auto rename = [](const QString &from, const QString &to) {
		return QFile::rename(from, to);
	};
#endif
	const auto existed = QFile::exists(path);
	if (existed && !rename(path, oldPath)) {
		QFile::remove(newPath);
		return false;
	} else if (!rename(newPath, path)) {
		if (existed) {
			rename(oldPath, path);
		}
		QFile::remove(newPath);
		return false;
	}
	return true;
}

void RestoreSwapped(const QString &path) {
	const auto oldPath = path + u".old"_q;
	if (QFile::exists(oldPath)) {
		QFile::remove(path);
		QFile::rename(oldPath, path);
	}
}
#endif

class Updater final : public QObject, public base::has_weak_ptr {
public:
	Updater();

	void check();

	[[nodiscard]] UpdateStatus status() const;
	[[nodiscard]] rpl::producer<UpdateStatus> statusValue() const;
	[[nodiscard]] bool upToDate() const;
	[[nodiscard]] rpl::producer<bool> upToDateValue() const;

private:
	using Done = Fn<void(QByteArray)>;

	void scheduleCheck(crl::time delay);
	void get(const QString &url, qint64 limit, Done done);
	void verifyFeed(const QByteArray &envelope);
	void download(const Release &release);
	void unpack(const Release &release, const QString &path);
	void install(const Release &release);
	void checkHelper(Release release);
	void fail(const QString &error, bool network = false);
	void finish(UpdateStatus status, crl::time delay = kCheckInterval);

	QNetworkAccessManager _manager;
	base::Timer _timer;
	base::Timer _upToDateTimer;
	bool _busy = false;
	int _networkFailures = 0;
	rpl::variable<UpdateStatus> _status;
	rpl::variable<bool> _upToDate;
	rpl::lifetime _lifetime;

};

QPointer<Updater> Instance;

Updater::Updater()
: QObject(QCoreApplication::instance())
, _timer([=] { check(); })
, _upToDateTimer([=] { _upToDate = false; }) {
	if (const auto reason = DisabledReason()) {
		_status = UpdateStatus{
			.state = UpdateState::Disabled,
			.error = *reason,
		};
		return;
	}
	_status = UpdateStatus{ .state = UpdateState::Idle };
#ifdef Q_OS_MACOS
	crl::async([path = InstallPath()] {
		base::Platform::DeleteDirectory(path + u".old"_q);
		base::Platform::DeleteDirectory(path + u".new"_q);
	});
#else
	QFile::remove(InstallPath() + u".old"_q);
	QFile::remove(InstallPath() + u".new"_q);
	QFile::remove(HelperPath() + u".old"_q);
	QFile::remove(HelperPath() + u".new"_q);
#endif
	if (UpdatesOffForLaunch()) {
		_status = UpdateStatus{
			.state = UpdateState::Disabled,
			.error = u"Updates are off for this launch."_q,
		};
		return;
	}
	AutoUpdateValue() | rpl::on_next([=](bool enabled) {
		if (!enabled) {
			_timer.cancel();
		} else if (!_busy
			&& _status.current().state != UpdateState::Ready) {
			scheduleCheck(kFirstCheckDelay);
		}
	}, _lifetime);
}

void Updater::scheduleCheck(crl::time delay) {
	if (AutoUpdate() && _status.current().state != UpdateState::Ready) {
		_timer.callOnce(delay);
	}
}

UpdateStatus Updater::status() const {
	return _status.current();
}

rpl::producer<UpdateStatus> Updater::statusValue() const {
	return _status.value();
}

bool Updater::upToDate() const {
	return _upToDate.current();
}

rpl::producer<bool> Updater::upToDateValue() const {
	return _upToDate.value();
}

void Updater::check() {
	const auto state = _status.current().state;
	if (state == UpdateState::Disabled
		|| state == UpdateState::Ready
		|| _busy) {
		return;
	}
	_busy = true;
	_timer.cancel();
	_status = UpdateStatus{ .state = UpdateState::Checking };
	get(FeedUrl(), kMaxFeedSize, [=](QByteArray envelope) {
		verifyFeed(envelope);
	});
}

void Updater::get(const QString &url, qint64 limit, Done done) {
	auto request = QNetworkRequest(QUrl(url));
	request.setAttribute(
		QNetworkRequest::RedirectPolicyAttribute,
		QNetworkRequest::NoLessSafeRedirectPolicy);
	request.setTransferTimeout(std::chrono::milliseconds(kTransferTimeout));
	const auto reply = _manager.get(request);
	const auto tooLarge = std::make_shared<bool>(false);
	connect(reply, &QNetworkReply::downloadProgress, this, [=](
			qint64 ready,
			qint64 total) {
		if (ready > limit || total > limit) {
			*tooLarge = true;
			reply->abort();
		}
	});
	connect(reply, &QNetworkReply::finished, this, [=] {
		reply->deleteLater();
		const auto code = reply->attribute(
			QNetworkRequest::HttpStatusCodeAttribute).toInt();
		if (*tooLarge) {
			fail(u"response is too large"_q);
		} else if (reply->error() != QNetworkReply::NoError) {
			fail(u"network error: %1"_q.arg(reply->errorString()), true);
		} else if (code != 200) {
			fail(u"unexpected http status %1"_q.arg(code), true);
		} else {
			done(reply->readAll());
		}
	});
}

void Updater::verifyFeed(const QByteArray &envelope) {
	const auto outer = QJsonDocument::fromJson(envelope).object();
	const auto feed = QByteArray::fromBase64(
		outer.value(u"feed"_q).toString().toLatin1());
	const auto signature = QByteArray::fromBase64(
		outer.value(u"signature"_q).toString().toLatin1());
	auto error = QString();
	const auto key = Core::Updates::ManifestKey{
		.ed25519 = true,
		.x = QByteArray::fromHex(kPublicKeyHex),
	};
	if (!Core::Updates::VerifySignature(key, feed, signature, &error)) {
		fail(u"bad feed signature: %1"_q.arg(error));
		return;
	}
	const auto object = QJsonDocument::fromJson(feed).object();
	const auto base = object.value(u"base"_q).toVariant().toULongLong();
	const auto counter = object.value(u"counter"_q).toVariant().toULongLong();
	const auto release = Release{
		.tag = object.value(u"tag"_q).toString(),
		.url = object.value(u"url"_q).toString(),
		.zipSha256 = object.value(u"zip_sha256"_q).toString().toLatin1(),
		.exeSha256 = object.value(u"exe_sha256"_q).toString().toLatin1(),
#ifndef Q_OS_MACOS
		.helperSha256 = object.value(
			u"helper_sha256"_q).toString().toLatin1(),
#endif
	};
	if (!base
		|| !counter
		|| base > 0xFFFFFFFFULL
		|| counter > 0xFFFFFFFFULL
		|| release.tag.isEmpty()
		|| !IsRepoUrl(release.url, u"releases/download/")
		|| !release.url.endsWith(
			u"-"_q + QString::fromLatin1(kPlatform) + u".zip"_q)
		|| release.zipSha256.size() != 64
		|| release.exeSha256.size() != 64
		|| (!release.helperSha256.isEmpty()
			&& release.helperSha256.size() != 64)) {
		fail(u"malformed feed"_q);
		return;
	}
	const auto version = Core::Updates::MakeUpdateVersion(
		quint32(base),
		quint32(counter));
	if (version == RunningVersion() && !release.helperSha256.isEmpty()) {
		checkHelper(release);
		return;
	} else if (version <= RunningVersion()) {
		RemoveParts(QString());
		finish({ .state = UpdateState::Latest });
		return;
	} else if (!CanWriteNextToInstall()) {
		fail(Lower(u"can't write to the tele folder, "
			"download %1 from GitHub by hand"_q).arg(release.tag));
		return;
	}
	_status = UpdateStatus{
		.state = UpdateState::Downloading,
		.tag = release.tag,
	};
	crl::async([=, weak = base::make_weak(this), path = MainExePath()] {
		const auto installed = (FileSha256Hex(path) == release.exeSha256);
		crl::on_main(weak, [=] {
			if (installed) {
				finish({ .state = UpdateState::Ready, .tag = release.tag });
			} else {
				download(release);
			}
		});
	});
}

// Updaters older than tele 29 install only the exe, so a release build can
// run without the widget helper its exe was built with: fetch it once.
void Updater::checkHelper(Release release) {
	release.helperOnly = true;
	crl::async([=, weak = base::make_weak(this), path = HelperPath()] {
		const auto matches = (FileSha256Hex(path) == release.helperSha256);
		crl::on_main(weak, [=] {
			if (matches) {
				RemoveParts(QString());
				finish({ .state = UpdateState::Latest });
			} else if (!CanWriteNextToInstall()) {
				fail(u"can't write the widget helper next to tele"_q);
			} else {
				LOG(("Tele Updater: widget helper missing or outdated, "
					"getting it from %1.").arg(release.tag));
				_status = UpdateStatus{
					.state = UpdateState::Downloading,
					.tag = release.tag,
				};
				download(release);
			}
		});
	});
}

void Updater::download(const Release &release) {
	const auto name = PartName(release);
	const auto path = cExeDir() + name;
	RemoveParts(name);
	struct Transfer {
		QFile file;
		qint64 offset = 0;
		bool started = false;
		bool network = false;
		QString error;
	};
	const auto state = std::make_shared<Transfer>();
	state->file.setFileName(path);
	if (!state->file.open(QIODevice::ReadWrite)) {
		fail(u"can't write %1"_q.arg(path));
		return;
	}
	state->offset = state->file.size();
	if (state->offset >= kMaxZipSize) {
		state->file.resize(0);
		state->offset = 0;
	}
	state->file.seek(state->offset);
	auto request = QNetworkRequest(QUrl(release.url));
	request.setAttribute(
		QNetworkRequest::RedirectPolicyAttribute,
		QNetworkRequest::NoLessSafeRedirectPolicy);
	request.setTransferTimeout(std::chrono::milliseconds(kTransferTimeout));
	if (state->offset > 0) {
		request.setRawHeader(
			"Range",
			"bytes=" + QByteArray::number(state->offset) + '-');
	}
	const auto reply = _manager.get(request);
	const auto stop = [=](const QString &error, bool network) {
		if (state->error.isEmpty()) {
			state->error = error;
			state->network = network;
		}
		reply->abort();
	};
	const auto restart = [=] {
		state->file.resize(0);
		state->file.seek(0);
		state->offset = 0;
	};
	const auto write = [=] {
		if (!state->error.isEmpty()) {
			reply->readAll();
			return;
		}
		if (!state->started) {
			const auto code = reply->attribute(
				QNetworkRequest::HttpStatusCodeAttribute).toInt();
			if (code == 200) {
				restart();
			} else if (code != 206) {
				reply->readAll();
				return;
			} else if (ContentRangeStart(reply) != state->offset) {
				restart();
				stop(u"server resumed the download at a wrong offset"_q, true);
				return;
			}
			state->started = true;
		}
		const auto data = reply->readAll();
		if (state->file.pos() + data.size() > kMaxZipSize) {
			restart();
			stop(u"response is too large"_q, false);
		} else if (state->file.write(data) != data.size()) {
			stop(u"can't write %1"_q.arg(path), false);
		}
	};
	connect(reply, &QNetworkReply::readyRead, this, write);
	connect(reply, &QNetworkReply::downloadProgress, this, [=](
			qint64 ready,
			qint64 total) {
		if (!state->started || !state->error.isEmpty()) {
			return;
		}
		auto status = _status.current();
		status.ready = state->offset + ready;
		status.total = (total > 0) ? (state->offset + total) : 0;
		_status = std::move(status);
	});
	connect(reply, &QNetworkReply::finished, this, [=] {
		reply->deleteLater();
		const auto code = reply->attribute(
			QNetworkRequest::HttpStatusCodeAttribute).toInt();
		if (reply->error() == QNetworkReply::NoError) {
			write();
		}
		const auto flushed = state->file.flush();
		state->file.close();
		if (!state->error.isEmpty()) {
			fail(state->error, state->network);
		} else if (code == 416 && state->offset > 0) {
			unpack(release, path);
		} else if (reply->error() != QNetworkReply::NoError) {
			fail(u"network error: %1"_q.arg(reply->errorString()), true);
		} else if (code != 200 && code != 206) {
			fail(u"unexpected http status %1"_q.arg(code), true);
		} else if (!flushed) {
			fail(u"can't write %1"_q.arg(path));
		} else {
			unpack(release, path);
		}
	});
}

void Updater::unpack(const Release &release, const QString &path) {
	crl::async([=, weak = base::make_weak(this)] {
		auto zip = QByteArray();
		auto file = QFile(path);
		if (file.open(QIODevice::ReadOnly)) {
			zip = file.readAll();
			file.close();
		}
		auto error = QString();
		if (Sha256Hex(zip) != release.zipSha256) {
			QFile::remove(path);
			error = u"downloaded archive doesn't match the feed"_q;
		} else {
			error = Unpack(release, zip);
			if (error.isEmpty()) {
				QFile::remove(path);
			}
		}
		crl::on_main(weak, [=] {
			if (!error.isEmpty()) {
				fail(error);
			} else {
				install(release);
			}
		});
	});
}

void Updater::install(const Release &release) {
	const auto path = InstallPath();
	const auto newPath = path + u".new"_q;
	const auto oldPath = path + u".old"_q;
#if defined Q_OS_MACOS
	const auto contents = u"/Contents"_q;
	const auto asidePath = newPath + u"/Contents.old"_q;
	const auto staged = QFile::encodeName(newPath + contents);
	const auto current = QFile::encodeName(path + contents);
	const auto aside = QFile::encodeName(asidePath);
	base::Platform::DeleteDirectory(oldPath);
	if (renamex_np(staged.constData(), current.constData(), RENAME_SWAP)) {
		if (::rename(current.constData(), aside.constData())) {
			const auto error = ErrnoText();
			base::Platform::DeleteDirectory(newPath);
			fail(u"can't move the running app aside: %1"_q.arg(error));
			return;
		} else if (::rename(staged.constData(), current.constData())) {
			const auto error = ErrnoText();
			if (::rename(aside.constData(), current.constData())) {
				fail(u"%1 is missing, rename %2 back to it"_q.arg(
					path + contents,
					asidePath));
				return;
			}
			base::Platform::DeleteDirectory(newPath);
			fail(u"can't put the new app in place: %1"_q.arg(error));
			return;
		}
	}
	::rename(
		QFile::encodeName(newPath).constData(),
		QFile::encodeName(oldPath).constData());
	RegisterBundle(path);
#else
	if (!release.helperSha256.isEmpty()) {
		if (!SwapStaged(HelperPath())) {
			QFile::remove(newPath);
			fail(u"can't put the new widget helper in place"_q);
			return;
		} else if (release.helperOnly) {
			LOG(("Tele Updater: widget helper installed."));
			finish({ .state = UpdateState::Latest });
			return;
		}
	}
#endif
#if defined Q_OS_WIN
	QFile::remove(oldPath);
	if (!RenameWithRetries(path, oldPath)) {
		QFile::remove(newPath);
		RestoreSwapped(HelperPath());
		fail(u"can't move the running exe aside"_q);
		return;
	} else if (!RenameWithRetries(newPath, path)) {
		if (!RenameWithRetries(oldPath, path)) {
			fail(u"%1 is missing, rename %2 back to it"_q.arg(path, oldPath));
			return;
		}
		QFile::remove(newPath);
		RestoreSwapped(HelperPath());
		fail(u"can't put the new exe in place"_q);
		return;
	}
#elif !defined Q_OS_MACOS
	if (!base::Platform::RenameWithOverwrite(newPath, path)) {
		QFile::remove(newPath);
		RestoreSwapped(HelperPath());
		fail(u"can't put the new binary in place"_q);
		return;
	}
#endif
	finish({ .state = UpdateState::Ready, .tag = release.tag });
}

void Updater::fail(const QString &error, bool network) {
	LOG(("Tele Updater Error: %1").arg(error));
	auto delay = kCheckInterval;
	if (!network) {
		_networkFailures = 0;
	} else if (_networkFailures < int(std::size(kRetryDelays))) {
		delay = kRetryDelays[_networkFailures++];
	}
	finish({ .state = UpdateState::Failed, .error = error }, delay);
}

void Updater::finish(UpdateStatus status, crl::time delay) {
	if (status.state != UpdateState::Failed) {
		_networkFailures = 0;
	}
	_busy = false;
	_upToDate = (status.state == UpdateState::Latest);
	if (_upToDate.current()) {
		_upToDateTimer.callOnce(kUpToDateShown);
	} else {
		_upToDateTimer.cancel();
	}
	_status = std::move(status);
	scheduleCheck(delay);
}

enum class ButtonKind {
	Check,
	Checking,
	Downloading,
	Restart,
	UpToDate,
};

[[nodiscard]] ButtonKind ButtonKindOf(
		const UpdateStatus &status,
		bool upToDate) {
	switch (status.state) {
	case UpdateState::Checking: return ButtonKind::Checking;
	case UpdateState::Downloading: return ButtonKind::Downloading;
	case UpdateState::Ready: return ButtonKind::Restart;
	case UpdateState::Latest:
		return upToDate ? ButtonKind::UpToDate : ButtonKind::Check;
	case UpdateState::Disabled:
	case UpdateState::Idle:
	case UpdateState::Failed: break;
	}
	return ButtonKind::Check;
}

[[nodiscard]] QString ButtonText(const UpdateStatus &status, bool upToDate) {
	switch (ButtonKindOf(status, upToDate)) {
	case ButtonKind::Checking:
		return Lower(u"Checking for updates..."_q);
	case ButtonKind::Downloading:
		return (status.total > 0)
			? Lower(u"Downloading... %1%"_q).arg(
				std::clamp(status.ready * 100 / status.total, 0LL, 100LL))
			: Lower(u"Downloading..."_q);
	case ButtonKind::Restart:
		return Lower(u"Restart to update"_q);
	case ButtonKind::UpToDate:
		return Lower(u"tele is up to date"_q);
	case ButtonKind::Check: break;
	}
	return Lower(u"Check for updates"_q);
}

} // namespace

void StartUpdater() {
	if (!Instance) {
		Instance = new Updater();
	}
}

void CheckForUpdates() {
	if (Instance) {
		Instance->check();
	}
}

void RestartToUpdate() {
	if (UpdateReady()) {
		cSetRestarting(true);
		Core::Quit();
	}
}

UpdateStatus CurrentUpdateStatus() {
	return Instance
		? Instance->status()
		: UpdateStatus{ .state = UpdateState::Disabled };
}

rpl::producer<UpdateStatus> UpdateStatusValue() {
	return Instance
		? Instance->statusValue()
		: rpl::single(UpdateStatus{ .state = UpdateState::Disabled });
}

bool UpdateReady() {
	return CurrentUpdateStatus().state == UpdateState::Ready;
}

rpl::producer<bool> UpdateReadyValue() {
	return UpdateStatusValue(
	) | rpl::map([](const UpdateStatus &status) {
		return status.state == UpdateState::Ready;
	}) | rpl::distinct_until_changed();
}

QString UpdateButtonText() {
	return Instance
		? ButtonText(Instance->status(), Instance->upToDate())
		: ButtonText({ .state = UpdateState::Disabled }, false);
}

rpl::producer<QString> UpdateButtonTextValue() {
	if (!Instance) {
		return rpl::single(UpdateButtonText());
	}
	return rpl::combine(
		Instance->statusValue(),
		Instance->upToDateValue()
	) | rpl::map(ButtonText) | rpl::distinct_until_changed();
}

void PressUpdateButton() {
	if (!Instance) {
		return;
	}
	switch (ButtonKindOf(Instance->status(), Instance->upToDate())) {
	case ButtonKind::Check: CheckForUpdates(); break;
	case ButtonKind::Restart: RestartToUpdate(); break;
	case ButtonKind::Checking:
	case ButtonKind::Downloading:
	case ButtonKind::UpToDate: break;
	}
}

} // namespace Tele
