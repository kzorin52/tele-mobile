#include "tele/tele_download_cleanup.h"

#include "base/platform/base_platform_info.h"
#include "base/timer.h"
#include "base/unixtime.h"
#include "base/weak_ptr.h"
#include "boxes/download_path_box.h"
#include "core/application.h"
#include "core/core_settings.h"
#include "core/file_utilities.h"
#include "data/data_download_manager.h"
#include "lang/lang_keys.h"
#include "main/main_account.h"
#include "main/main_domain.h"
#include "main/main_session.h"
#include "storage/details/storage_file_utilities.h"
#include "storage/storage_account.h"
#include "tele/tele_download_folders.h"
#include "tele/tele_options.h"
#include "window/window_session_controller.h"

#include <crl/crl_async.h>
#include <crl/crl_on_main.h>

#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>

#include <atomic>
#include <map>
#include <mutex>

#ifdef Q_OS_WIN
#include <windows.h>
#else // Q_OS_WIN
#include <cerrno>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif // Q_OS_WIN

namespace Tele {
namespace {

using namespace Storage::details;

constexpr auto kMagic = quint32(0x7E1ED0C1);
constexpr auto kVersion = qint32(2);
constexpr auto kMaxEntries = 30000;
constexpr auto kTrimSlack = 1000;
constexpr auto kMaxPathLength = 4096;
constexpr auto kSaveDelay = 30 * crl::time(1000);
constexpr auto kFirstRunDelay = 60 * crl::time(1000);
constexpr auto kRunPeriod = 60 * 60 * crl::time(1000);
constexpr auto kSkipLifetime = 24 * 60 * 60 * crl::time(1000);
constexpr auto kMaxSkips = 10000;
constexpr auto kDay = TimeId(86400);
constexpr auto kGigabyte = qint64(1024) * 1024 * 1024;
#ifdef Q_OS_WIN
constexpr auto kPathCase = Qt::CaseInsensitive;
#else // Q_OS_WIN
constexpr auto kPathCase = Qt::CaseSensitive;
#endif // Q_OS_WIN

const auto kFileName = u"tele_downloads"_q;

std::atomic<uint64> Generation = 0;

struct Identity {
	qint64 size = 0;
	qint64 modified = 0;
	qint64 changed = 0;
	quint64 volume = 0;
	quint64 index = 0;

	friend inline bool operator==(
		const Identity &,
		const Identity &) = default;
};

struct Recorded {
	Identity identity;
	TimeId downloaded = 0;

	friend inline bool operator==(
		const Recorded &,
		const Recorded &) = default;
};

struct Entry {
	QString path;
	Recorded recorded;
};

struct Job {
	uint64 sessionId = 0;
	QString folder;
	std::vector<Entry> entries;
};

struct Limits {
	TimeId maxAge = 0;
	qint64 maxSize = 0;
	TimeId now = 0;
	uint64 generation = 0;
};

struct Outcome {
	uint64 sessionId = 0;
	std::vector<Entry> forget;
	std::vector<QString> deleted;
};

struct Result {
	std::vector<Outcome> outcomes;
	int deleted = 0;
	qint64 freed = 0;
};

struct Inspection {
	std::optional<Identity> identity;
	QString real;
};

enum class Removal {
	Removed,
	Changed,
	Busy,
};

struct Skips {
	std::mutex mutex;
	base::flat_map<QString, crl::time> paths;
};

[[nodiscard]] TimeId MaxAge() {
	const auto value = DownloadsMaxAge();
	for (const auto days : { 1, 7, 14, 30, 90 }) {
		if (value == QString::number(days)) {
			return days * kDay;
		}
	}
	return 0;
}

[[nodiscard]] qint64 MaxSize() {
	const auto value = DownloadsMaxSize();
	for (const auto gigabytes : { 1, 2, 5, 10, 20, 50 }) {
		if (value == QString::number(gigabytes)) {
			return gigabytes * kGigabyte;
		}
	}
	return 0;
}

[[nodiscard]] bool Enabled() {
	return !::Platform::IsMobile() && ((MaxAge() > 0) || (MaxSize() > 0));
}

[[nodiscard]] bool Inside(const QString &path, const QString &folder) {
	if (path.isEmpty() || folder.isEmpty()) {
		return false;
	}
	const auto prefix = folder.endsWith('/') ? folder : (folder + '/');
	return (path.size() > prefix.size())
		&& path.startsWith(prefix, kPathCase);
}

[[nodiscard]] QString PathKey(const QString &path) {
	const auto clean = QDir::cleanPath(path);
	return (kPathCase == Qt::CaseInsensitive) ? clean.toCaseFolded() : clean;
}

[[nodiscard]] bool ShortcutName(const QString &path) {
#ifdef Q_OS_WIN
	return path.endsWith(u".lnk"_q, Qt::CaseInsensitive)
		|| path.endsWith(u".url"_q, Qt::CaseInsensitive)
		|| path.endsWith(u".scf"_q, Qt::CaseInsensitive);
#else // Q_OS_WIN
	return false;
#endif // Q_OS_WIN
}

[[nodiscard]] Skips &SkipList() {
	static auto result = Skips();
	return result;
}

[[nodiscard]] bool Skipped(const QString &path) {
	auto &skips = SkipList();
	const auto lock = std::lock_guard(skips.mutex);
	const auto i = skips.paths.find(PathKey(path));
	return (i != end(skips.paths)) && (i->second > crl::now());
}

#ifdef Q_OS_WIN

[[nodiscard]] QString CleanFinalPath(QString result) {
	if (result.startsWith(u"\\\\?\\UNC\\"_q)) {
		result = u"\\\\"_q + result.mid(8);
	} else if (result.startsWith(u"\\\\?\\"_q)) {
		result = result.mid(4);
	}
	return QDir::cleanPath(QDir::fromNativeSeparators(result));
}

[[nodiscard]] QString FinalPath(HANDLE handle) {
	auto buffer = std::vector<wchar_t>(32768);
	const auto length = GetFinalPathNameByHandleW(
		handle,
		buffer.data(),
		DWORD(buffer.size()),
		FILE_NAME_NORMALIZED | VOLUME_NAME_DOS);
	return (length > 0 && length < buffer.size())
		? CleanFinalPath(QString::fromWCharArray(buffer.data(), int(length)))
		: QString();
}

[[nodiscard]] HANDLE OpenPath(const QString &path, DWORD access, DWORD flags) {
	const auto native = QDir::toNativeSeparators(path);
	return CreateFileW(
		reinterpret_cast<LPCWSTR>(native.utf16()),
		access | FILE_READ_ATTRIBUTES,
		FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
		nullptr,
		OPEN_EXISTING,
		flags,
		nullptr);
}

[[nodiscard]] std::optional<Identity> IdentityOf(HANDLE handle) {
	auto info = BY_HANDLE_FILE_INFORMATION();
	auto basic = FILE_BASIC_INFO();
	if (!GetFileInformationByHandle(handle, &info)
		|| !GetFileInformationByHandleEx(
			handle,
			FileBasicInfo,
			&basic,
			sizeof(basic))
		|| (info.dwFileAttributes
			& (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT))) {
		return std::nullopt;
	}
	return Identity{
		.size = (qint64(info.nFileSizeHigh) << 32) | info.nFileSizeLow,
		.modified = basic.LastWriteTime.QuadPart,
		.changed = basic.ChangeTime.QuadPart,
		.volume = quint64(info.dwVolumeSerialNumber),
		.index = (quint64(info.nFileIndexHigh) << 32) | info.nFileIndexLow,
	};
}

[[nodiscard]] QString RealPath(const QString &path) {
	const auto handle = OpenPath(path, 0, FILE_FLAG_BACKUP_SEMANTICS);
	if (handle == INVALID_HANDLE_VALUE) {
		return QString();
	}
	const auto result = FinalPath(handle);
	CloseHandle(handle);
	return result;
}

[[nodiscard]] Inspection Inspect(const QString &path, bool withReal) {
	const auto handle = OpenPath(path, 0, FILE_FLAG_OPEN_REPARSE_POINT);
	if (handle == INVALID_HANDLE_VALUE) {
		return {};
	}
	auto result = Inspection{ .identity = IdentityOf(handle) };
	if (withReal && result.identity) {
		result.real = FinalPath(handle);
	}
	CloseHandle(handle);
	return result;
}

[[nodiscard]] Removal Remove(
		const QString &path,
		const Identity &expected,
		const QString &realFolder) {
	const auto handle = OpenPath(path, DELETE, FILE_FLAG_OPEN_REPARSE_POINT);
	if (handle == INVALID_HANDLE_VALUE) {
		const auto error = GetLastError();
		return (error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND)
			? Removal::Changed
			: Removal::Busy;
	}
	const auto guard = gsl::finally([&] { CloseHandle(handle); });
	const auto identity = IdentityOf(handle);
	if (!identity
		|| *identity != expected
		|| !Inside(FinalPath(handle), realFolder)) {
		return Removal::Changed;
	}
	auto disposition = FILE_DISPOSITION_INFO{ TRUE };
	return SetFileInformationByHandle(
		handle,
		FileDispositionInfo,
		&disposition,
		sizeof(disposition))
		? Removal::Removed
		: Removal::Busy;
}

#else // Q_OS_WIN

[[nodiscard]] qint64 Nanoseconds(const struct timespec &value) {
	return qint64(value.tv_sec) * 1000000000 + qint64(value.tv_nsec);
}

[[nodiscard]] std::optional<Identity> IdentityOf(const struct stat &info) {
	if (!S_ISREG(info.st_mode)) {
		return std::nullopt;
	}
#ifdef Q_OS_DARWIN
	const auto modified = Nanoseconds(info.st_mtimespec);
	const auto changed = Nanoseconds(info.st_ctimespec);
#else // Q_OS_DARWIN
	const auto modified = Nanoseconds(info.st_mtim);
	const auto changed = Nanoseconds(info.st_ctim);
#endif // Q_OS_DARWIN
	return Identity{
		.size = qint64(info.st_size),
		.modified = modified,
		.changed = changed,
		.volume = quint64(info.st_dev),
		.index = quint64(info.st_ino),
	};
}

[[nodiscard]] QString RealPath(const QString &path) {
	return QFileInfo(path).canonicalFilePath();
}

[[nodiscard]] Inspection Inspect(const QString &path, bool withReal) {
	const auto encoded = QFile::encodeName(path);
	const auto fd = ::open(
		encoded.constData(),
		O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC);
	if (fd < 0) {
		return {};
	}
	struct stat info = {};
	const auto read = (::fstat(fd, &info) == 0);
	::close(fd);
	auto result = Inspection{
		.identity = read ? IdentityOf(info) : std::nullopt,
	};
	if (withReal && result.identity) {
		result.real = RealPath(path);
	}
	return result;
}

[[nodiscard]] Removal Remove(
		const QString &path,
		const Identity &expected,
		const QString &realFolder) {
	const auto real = RealPath(path);
	if (real.isEmpty() || !Inside(real, realFolder)) {
		return Removal::Changed;
	}
	const auto slash = real.lastIndexOf('/');
	const auto folder = QFile::encodeName((slash > 0)
		? real.left(slash)
		: u"/"_q);
	const auto name = QFile::encodeName(real.mid(slash + 1));
	const auto directory = ::open(
		folder.constData(),
		O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
	if (directory < 0) {
		return Removal::Busy;
	}
	const auto guard = gsl::finally([&] { ::close(directory); });
	const auto fd = ::openat(
		directory,
		name.constData(),
		O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC);
	if (fd < 0) {
		return (errno == ENOENT) ? Removal::Changed : Removal::Busy;
	}
	struct stat opened = {};
	struct stat named = {};
	const auto same = (::fstat(fd, &opened) == 0)
		&& (::fstatat(
			directory,
			name.constData(),
			&named,
			AT_SYMLINK_NOFOLLOW) == 0)
		&& (opened.st_dev == named.st_dev)
		&& (opened.st_ino == named.st_ino);
	::close(fd);
	const auto identity = same ? IdentityOf(opened) : std::nullopt;
	if (!identity || *identity != expected) {
		return Removal::Changed;
	}
	return (::unlinkat(directory, name.constData(), 0) == 0)
		? Removal::Removed
		: Removal::Busy;
}

#endif // Q_OS_WIN

struct Owner {
	int job = 0;
	Entry entry;
};

struct Found {
	QString real;
	Identity identity;
	TimeId downloaded = 0;
	std::vector<Owner> owners;
};

void Forget(Result &result, const Found &found) {
	for (const auto &owner : found.owners) {
		result.outcomes[owner.job].forget.push_back(owner.entry);
	}
}

void Delete(Result &result, const Found &found, const QString &realFolder) {
	switch (Remove(found.real, found.identity, realFolder)) {
	case Removal::Removed:
		++result.deleted;
		result.freed += found.identity.size;
		Forget(result, found);
		for (const auto &owner : found.owners) {
			result.outcomes[owner.job].deleted.push_back(owner.entry.path);
		}
		break;
	case Removal::Changed:
		Forget(result, found);
		break;
	case Removal::Busy:
		break;
	}
}

struct Group {
	QString realFolder;
	std::map<QString, Found> files;
};

void Collect(
		Result &result,
		int index,
		const Job &job,
		std::map<QString, Group> &groups) {
	auto &outcome = result.outcomes[index];
	outcome.sessionId = job.sessionId;
	const auto folder = QDir::cleanPath(job.folder);
	const auto realFolder = folder.isEmpty() ? QString() : RealPath(folder);
	if (realFolder.isEmpty()) {
		return;
	}
	auto &group = groups[PathKey(realFolder)];
	group.realFolder = realFolder;
	for (const auto &entry : job.entries) {
		const auto path = QDir::cleanPath(entry.path);
		if (!Inside(path, folder)) {
			continue;
		} else if (ShortcutName(path)) {
			outcome.forget.push_back(entry);
			continue;
		}
		const auto inspection = Inspect(path, true);
		if (!inspection.identity
			|| *inspection.identity != entry.recorded.identity) {
			outcome.forget.push_back(entry);
			continue;
		} else if (inspection.real.isEmpty()) {
			continue;
		} else if (!Inside(inspection.real, realFolder)) {
			outcome.forget.push_back(entry);
			continue;
		}
		auto &found = group.files[PathKey(inspection.real)];
		if (found.owners.empty()) {
			found.real = inspection.real;
			found.identity = entry.recorded.identity;
		}
		found.downloaded = std::max(
			found.downloaded,
			entry.recorded.downloaded);
		found.owners.push_back({ index, entry });
	}
}

void Sweep(Result &result, const Group &group, Limits limits) {
	auto list = std::vector<const Found*>();
	list.reserve(group.files.size());
	for (const auto &[key, found] : group.files) {
		list.push_back(&found);
	}
	ranges::stable_sort(list, ranges::less(), &Found::downloaded);
	auto doomed = std::vector<bool>(list.size());
	if (limits.maxAge > 0) {
		const auto before = limits.now - limits.maxAge;
		for (auto i = 0; i != int(list.size()); ++i) {
			doomed[i] = (list[i]->downloaded <= before);
		}
	}
	if (limits.maxSize > 0) {
		auto total = qint64();
		for (auto i = 0; i != int(list.size()); ++i) {
			if (!doomed[i]) {
				total += list[i]->identity.size;
			}
		}
		for (auto i = 0; i != int(list.size()) && total > limits.maxSize; ++i) {
			if (!doomed[i]) {
				doomed[i] = true;
				total -= list[i]->identity.size;
			}
		}
	}
	for (auto i = 0; i != int(list.size()); ++i) {
		if (Generation.load() != limits.generation) {
			return;
		} else if (doomed[i]) {
			Delete(result, *list[i], group.realFolder);
		}
	}
}

[[nodiscard]] Result Clean(const std::vector<Job> &jobs, Limits limits) {
	auto result = Result();
	result.outcomes.resize(jobs.size());
	auto groups = std::map<QString, Group>();
	for (auto i = 0; i != int(jobs.size()); ++i) {
		Collect(result, i, jobs[i], groups);
	}
	for (const auto &[key, group] : groups) {
		Sweep(result, group, limits);
	}
	return result;
}

class Store final {
public:
	explicit Store(not_null<Main::Session*> session);
	~Store();

	[[nodiscard]] static Store &Get(not_null<Main::Session*> session);

	void note(const QString &path, Recorded recorded);
	[[nodiscard]] std::vector<Entry> entries();
	void forget(const std::vector<Entry> &entries);

private:
	[[nodiscard]] static base::flat_map<
		not_null<Main::Session*>,
		not_null<Store*>> &Registry();

	[[nodiscard]] QString directory() const;
	void ensureLoaded();
	void read();
	void write(bool sync);
	void changed();
	void trim();

	const not_null<Main::Session*> _session;
	std::map<QString, Recorded> _entries;
	base::Timer _saveTimer;
	bool _loaded = false;
	bool _dirty = false;

};

Store::Store(not_null<Main::Session*> session)
: _session(session)
, _saveTimer([=] { write(false); }) {
	Registry().emplace(session, this);
}

Store::~Store() {
	++Generation;
	write(true);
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

Store &Store::Get(not_null<Main::Session*> session) {
	const auto &registry = Registry();
	const auto i = registry.find(session);
	return (i != end(registry))
		? *i->second
		: *session->lifetime().make_state<Store>(session);
}

QString Store::directory() const {
	const auto support = _session->local().supportModePath();
	return QFileInfo(support).absolutePath() + '/';
}

void Store::ensureLoaded() {
	if (!_loaded) {
		_loaded = true;
		read();
	}
}

void Store::read() {
	auto file = FileReadDescriptor();
	const auto key = _session->local().peekLegacyLocalKey();
	if (!key || !ReadEncryptedFile(file, kFileName, directory(), key)) {
		return;
	}
	auto magic = quint32();
	auto version = qint32();
	auto owner = quint64();
	auto count = quint32();
	file.stream >> magic >> version >> owner >> count;
	if (file.stream.status() != QDataStream::Ok
		|| magic != kMagic
		|| version != kVersion
		|| owner != _session->uniqueId()
		|| count > quint32(kMaxEntries + kTrimSlack)) {
		return;
	}
	auto entries = std::map<QString, Recorded>();
	for (auto i = quint32(); i != count; ++i) {
		auto path = QString();
		auto size = qint64();
		auto modified = qint64();
		auto changed = qint64();
		auto volume = quint64();
		auto index = quint64();
		auto downloaded = qint32();
		file.stream
			>> path
			>> size
			>> modified
			>> changed
			>> volume
			>> index
			>> downloaded;
		if (file.stream.status() != QDataStream::Ok) {
			return;
		} else if (!path.isEmpty()
			&& path.size() <= kMaxPathLength
			&& size >= 0
			&& downloaded > 0) {
			entries[path] = Recorded{
				.identity = {
					.size = size,
					.modified = modified,
					.changed = changed,
					.volume = volume,
					.index = index,
				},
				.downloaded = TimeId(downloaded),
			};
		}
	}
	for (const auto &[path, recorded] : _entries) {
		entries[path] = recorded;
	}
	_entries = std::move(entries);
}

void Store::write(bool sync) {
	_saveTimer.cancel();
	if (!_dirty) {
		return;
	}
	const auto key = _session->local().peekLegacyLocalKey();
	if (!key) {
		return;
	}
	auto size = sizeof(quint32)
		+ sizeof(qint32)
		+ sizeof(quint64)
		+ sizeof(quint32);
	for (const auto &[path, recorded] : _entries) {
		size += sizeof(quint32)
			+ path.size() * sizeof(ushort)
			+ sizeof(qint64) * 5
			+ sizeof(qint32);
	}
	auto data = EncryptedDescriptor(size);
	data.stream
		<< kMagic
		<< kVersion
		<< quint64(_session->uniqueId())
		<< quint32(_entries.size());
	for (const auto &[path, recorded] : _entries) {
		const auto &identity = recorded.identity;
		data.stream
			<< path
			<< qint64(identity.size)
			<< qint64(identity.modified)
			<< qint64(identity.changed)
			<< quint64(identity.volume)
			<< quint64(identity.index)
			<< qint32(recorded.downloaded);
	}
	auto file = FileWriteDescriptor(kFileName, directory(), sync);
	file.writeEncrypted(data, key);
	_dirty = false;
}

void Store::changed() {
	_dirty = true;
	if (!_saveTimer.isActive()) {
		_saveTimer.callOnce(kSaveDelay);
	}
}

void Store::trim() {
	if (int(_entries.size()) <= kMaxEntries + kTrimSlack) {
		return;
	}
	auto times = std::vector<TimeId>();
	times.reserve(_entries.size());
	for (const auto &[path, recorded] : _entries) {
		times.push_back(recorded.downloaded);
	}
	const auto extra = int(_entries.size()) - kMaxEntries;
	ranges::nth_element(times, begin(times) + extra - 1);
	const auto threshold = times[extra - 1];
	auto removed = 0;
	for (auto i = begin(_entries); i != end(_entries) && removed < extra;) {
		if (i->second.downloaded <= threshold) {
			i = _entries.erase(i);
			++removed;
		} else {
			++i;
		}
	}
}

void Store::note(const QString &path, Recorded recorded) {
	ensureLoaded();
	_entries[path] = recorded;
	trim();
	changed();
}

std::vector<Entry> Store::entries() {
	ensureLoaded();
	auto result = std::vector<Entry>();
	result.reserve(_entries.size());
	for (const auto &[path, recorded] : _entries) {
		result.push_back({ path, recorded });
	}
	return result;
}

void Store::forget(const std::vector<Entry> &entries) {
	ensureLoaded();
	auto removed = false;
	for (const auto &entry : entries) {
		const auto i = _entries.find(entry.path);
		if (i != end(_entries) && i->second == entry.recorded) {
			_entries.erase(i);
			removed = true;
		}
	}
	if (removed) {
		changed();
	}
}

[[nodiscard]] Main::Session *FindSession(uint64 sessionId) {
	for (const auto &[index, account] : Core::App().domain().accounts()) {
		if (account->sessionExists()
			&& account->session().uniqueId() == sessionId) {
			return &account->session();
		}
	}
	return nullptr;
}

[[nodiscard]] std::vector<Job> CollectJobs() {
	auto result = std::vector<Job>();
	for (const auto &[index, account] : Core::App().domain().accounts()) {
		if (!account->sessionExists()) {
			continue;
		}
		const auto session = &account->session();
		auto entries = Store::Get(session).entries();
		if (!entries.empty()) {
			result.push_back({
				.sessionId = session->uniqueId(),
				.folder = BaseDownloadPath(session),
				.entries = std::move(entries),
			});
		}
	}
	return result;
}

class Scheduler final : public base::has_weak_ptr {
public:
	Scheduler();

private:
	void refresh();
	void run();
	void finish(Result result);
	void scheduleNext();

	base::Timer _timer;
	bool _enabled = false;
	bool _running = false;
	rpl::lifetime _lifetime;

};

Scheduler::Scheduler()
: _timer([=] { run(); }) {
	rpl::merge(
		DownloadsMaxAgeValue() | rpl::to_empty,
		DownloadsMaxSizeValue() | rpl::to_empty
	) | rpl::on_next([=] {
		refresh();
	}, _lifetime);
}

void Scheduler::refresh() {
	++Generation;
	const auto enabled = Enabled();
	if (_enabled == enabled) {
		return;
	}
	_enabled = enabled;
	if (!enabled) {
		_timer.cancel();
	} else if (!_running && !_timer.isActive()) {
		_timer.callOnce(kFirstRunDelay);
	}
}

void Scheduler::scheduleNext() {
	if (Enabled()) {
		_timer.callOnce(kRunPeriod);
	}
}

void Scheduler::run() {
	if (_running || !Enabled()) {
		return;
	}
	auto jobs = CollectJobs();
	if (jobs.empty()) {
		finish(Result());
		return;
	}
	_running = true;
	const auto limits = Limits{
		.maxAge = MaxAge(),
		.maxSize = MaxSize(),
		.now = base::unixtime::now(),
		.generation = Generation.load(),
	};
	const auto weak = base::make_weak(this);
	crl::async([=, jobs = std::move(jobs)] {
		auto result = Clean(jobs, limits);
		crl::on_main(weak, [=, result = std::move(result)]() mutable {
			_running = false;
			finish(std::move(result));
		});
	});
}

void Scheduler::finish(Result result) {
	auto deleted = base::flat_set<QString>();
	for (const auto &outcome : result.outcomes) {
		if (const auto session = FindSession(outcome.sessionId)) {
			Store::Get(session).forget(outcome.forget);
		}
		for (const auto &path : outcome.deleted) {
			deleted.emplace(PathKey(path));
		}
	}
	if (!deleted.empty()) {
		Core::App().downloadManager().forgetDeletedFiles([=](
				const QString &path) {
			return deleted.contains(PathKey(path));
		});
	}
	LOG(("Tele Downloads: deleted %1 files, %2 bytes."
		).arg(result.deleted
		).arg(result.freed));
	scheduleNext();
}

} // namespace

void StartDownloadCleanup(rpl::lifetime &lifetime) {
	lifetime.make_state<Scheduler>();
}

void NoteDownloaded(not_null<Main::Session*> session, const QString &path) {
	if (path.isEmpty()
		|| !Enabled()
		|| Core::App().settings().askDownloadPath()) {
		return;
	}
	const auto clean = QDir::cleanPath(path);
	const auto folder = QDir::cleanPath(BaseDownloadPath(session));
	if (clean.size() > kMaxPathLength
		|| ShortcutName(clean)
		|| !Inside(clean, folder)
		|| Skipped(clean)) {
		return;
	}
	const auto inspection = Inspect(clean, false);
	if (!inspection.identity) {
		return;
	}
	Store::Get(session).note(clean, Recorded{
		.identity = *inspection.identity,
		.downloaded = base::unixtime::now(),
	});
}

void SkipDownloadRecording(const QString &path) {
	if (path.isEmpty()) {
		return;
	}
	const auto now = crl::now();
	auto &skips = SkipList();
	const auto lock = std::lock_guard(skips.mutex);
	if (int(skips.paths.size()) >= kMaxSkips) {
		for (auto i = begin(skips.paths); i != end(skips.paths);) {
			if (i->second <= now) {
				i = skips.paths.erase(i);
			} else {
				++i;
			}
		}
		if (int(skips.paths.size()) >= kMaxSkips) {
			skips.paths.erase(ranges::min_element(
				skips.paths,
				ranges::less(),
				[](const auto &pair) { return pair.second; }));
		}
	}
	skips.paths[PathKey(path)] = now + kSkipLifetime;
}

rpl::producer<QString> DownloadFolderLabel() {
	return Core::App().settings().downloadPathValue(
	) | rpl::map([](const QString &path) {
		if (path.isEmpty()) {
			return Core::App().canReadDefaultDownloadPath()
				? tr::lng_download_path_default(tr::now)
				: tr::lng_download_path_temp(tr::now);
		} else if (path == FileDialog::Tmp()) {
			return tr::lng_download_path_temp(tr::now);
		}
		return QDir::toNativeSeparators(path);
	});
}

void ShowDownloadFolderBox(not_null<Window::SessionController*> controller) {
	controller->show(Box<DownloadPathBox>(controller));
}

} // namespace Tele
