#include "tele/scripting/tele_script_messages.h"
#include "tele/scripting/tele_script_hooks.h"
#include "tele/scripting/tele_script_ai.h"
#include "tele/tele_launch_flags.h"
#include "tele/tele_notices.h"
#include "tele/tele_options.h"
#include "tele/scripting/tele_script_icons.h"
#include "ui/text/text_utilities.h"
#include "data/data_user.h"
#include "history/history_item.h"
#include "history/history_item_helpers.h"
#include "window/window_controller.h"
#include "window/notifications_manager.h"
#include "data/data_thread.h"
#include "data/data_forum_topic.h"
#include "data/data_saved_sublist.h"
#include "tele/scripting/tele_script_chatui.h"
#include "core/click_handler_types.h"
#include "core/application.h"

#include "base/unixtime.h"

#include "api/api_common.h"
#include "apiwrap.h"
#include <QtCore/QMimeData>
#include "api/api_sending.h"
#include "inline_bots/inline_bot_result.h"
#include "storage/localimageloader.h"
#include "tele/secret/secret_chats.h"
#include "ui/chat/attach/attach_prepare.h"
#include "base/timer.h"
#include "data/data_peer.h"
#include "data/data_session.h"
#include "history/history.h"
#include "tele/tele_menu_apply.h"
#include "tele/tele_menu_layout.h"
#include "ui/widgets/fields/input_field.h"
#include "ui/widgets/popup_menu.h"
#include "styles/style_menu_icons.h"
#include "base/weak_ptr.h"
#include "mtproto/sender.h"
#include "main/main_domain.h"
#include "main/main_session.h"
#include "mtproto/mtp_instance.h"
#include "storage/details/storage_file_utilities.h"
#include "storage/serialize_common.h"
#include "storage/storage_account.h"
#include "tele/scripting/tele_script_instance.h"
#include "tele/scripting/tele_script_package.h"
#include "lang/lang_keys.h"
#include "tele/scripting/tele_script_guard.h"
#include "tele/scripting/tele_script_pause.h"
#include "base/platform/base_platform_info.h"
#include "platform/platform_lifecycle.h"
#include "tele/scripting/tele_script_permissions.h"
#include "tele/scripting/tele_script_storage.h"
#include "tele/scripting/tele_script_tl.h"
#include "tele/scripting/tele_script_typings.h"
#include "tele/tele_lowercase.h"
#include "tele/tele_raw_request.h"
#include "tele/tele_tl_runtime.h"
#include "window/window_session_controller.h"

#include <QtCore/QDir>
#include <QtCore/QRegularExpression>
#include <QtCore/QDirIterator>
#include <QtCore/QFile>
#include <QtCore/QFileSystemWatcher>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <QtCore/QDateTime>
#include <QtCore/QFileInfo>
#include <QtCore/QUrl>
#include <QtNetwork/QNetworkAccessManager>
#include <QtNetwork/QNetworkReply>
#include <QtNetwork/QNetworkRequest>

#include <deque>

namespace Tele::Scripting {
namespace {

using namespace Storage::details;

constexpr auto kMagic = quint32(0x7E1E5C21);
constexpr auto kAppMagic = quint32(0x7E1E5C23);
constexpr auto kVersion = qint32(3);
constexpr auto kMaxGranted = 256;
constexpr auto kMaxEntries = quint32(4096);
constexpr auto kMaxIdLength = 1024;
constexpr auto kRefreshDelay = crl::time(300);
constexpr auto kStartGap = crl::time(20);
const auto kOffReason = u"reason"_q;
constexpr auto kPollInterval = crl::time(2000);
constexpr auto kToastMerge = crl::time(5000);
constexpr auto kMaxPending = 4096;
constexpr auto kRpcErrorId = std::uint32_t(0x2144ca19U);
constexpr auto kMaxWatched = 512;
constexpr auto kMaxPeekSize = qint64(1024 * 1024);
constexpr auto kMaxStampedFiles = 1024;
constexpr auto kMaxLogLines = ::Platform::IsMobile() ? 500 : 2000;
constexpr auto kMaxStructuredLines = ::Platform::IsMobile() ? 50 : 200;
constexpr auto kMaxUpdateSize = qint64(1024 * 1024);
constexpr auto kTransferTimeout = 30 * 1000;
constexpr auto kUpdatesFirstDelay = crl::time(60 * 1000);
constexpr auto kUpdatesInterval = crl::time(6 * 60 * 60 * 1000);
constexpr auto kUpdatesThrottle = crl::time(60 * 1000);

bool AllTurnedOff = false;
int Sending = 0;
int Resending = 0;

[[nodiscard]] QString SettingsPath() {
	return cWorkingDir() + u"tdata/tele_scripts.json"_q;
}

struct SourceSetting {
	QString url;
	QString etag;
	QString latest;
};

struct GlobalSettings {
	QString value;
	base::flat_map<QString, SourceSetting> sources;
	bool loaded = false;
	rpl::event_stream<> changes;
	rpl::event_stream<> sourcesChanged;
};

[[nodiscard]] GlobalSettings &Folder() {
	static auto result = GlobalSettings();
	if (!result.loaded) {
		result.loaded = true;
		auto file = QFile(SettingsPath());
		if (file.open(QIODevice::ReadOnly)) {
			const auto object = QJsonDocument::fromJson(
				file.readAll()).object();
			result.value = object.value(u"folder"_q).toString();
			const auto sources = object.value(u"sources"_q).toObject();
			for (auto i = sources.begin(); i != sources.end(); ++i) {
				const auto entry = i.value().toObject();
				const auto url = entry.value(u"url"_q).toString();
				if (!i.key().isEmpty() && !url.isEmpty()) {
					result.sources.emplace(i.key(), SourceSetting{
						.url = url,
						.etag = entry.value(u"etag"_q).toString(),
						.latest = entry.value(u"latest"_q).toString(),
					});
				}
			}
		}
	}
	return result;
}

void WriteSettings() {
	const auto &settings = Folder();
	QDir().mkpath(cWorkingDir() + u"tdata"_q);
	auto object = QJsonObject();
	if (!settings.value.isEmpty()) {
		object.insert(u"folder"_q, settings.value);
	}
	auto sources = QJsonObject();
	for (const auto &[id, source] : settings.sources) {
		auto entry = QJsonObject();
		entry.insert(u"url"_q, source.url);
		if (!source.etag.isEmpty()) {
			entry.insert(u"etag"_q, source.etag);
		}
		if (!source.latest.isEmpty()) {
			entry.insert(u"latest"_q, source.latest);
		}
		sources.insert(id, entry);
	}
	if (!sources.isEmpty()) {
		object.insert(u"sources"_q, sources);
	}
	auto file = QFile(SettingsPath());
	if (file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
		file.write(QJsonDocument(object).toJson(QJsonDocument::Indented));
	}
}

[[nodiscard]] QString WithSlash(QString path) {
	path = QDir::cleanPath(path);
	return path.endsWith('/') ? path : (path + '/');
}

[[nodiscard]] bool IsScriptFile(const QString &name) {
	const auto lower = name.toLower();
	if (lower.endsWith(u".d.ts"_q) || lower.endsWith(u".d.mts"_q)) {
		return false;
	}
	return lower.endsWith(u".ts"_q)
		|| lower.endsWith(u".mts"_q)
		|| lower.endsWith(u".js"_q)
		|| lower.endsWith(u".mjs"_q);
}

[[nodiscard]] bool Ignored(const QString &name) {
	return name.startsWith('.') || name == u"node_modules"_q;
}

[[nodiscard]] bool Hidden(const QString &name) {
	return Ignored(name) || name.startsWith('_');
}

[[nodiscard]] std::vector<ScriptFile> Scan(const QString &folder) {
	auto result = std::vector<ScriptFile>();
	const auto root = QDir(folder).absolutePath();
	const auto list = QDir(folder).entryInfoList(
		QDir::Files | QDir::Dirs | QDir::NoDotAndDotDot,
		QDir::Name | QDir::IgnoreCase);
	for (const auto &info : list) {
		const auto name = info.fileName();
		if (Hidden(name)) {
			continue;
		} else if (info.isDir()) {
			for (const auto &index : { u"index.ts"_q, u"index.js"_q }) {
				const auto entry = info.absoluteFilePath() + '/' + index;
				if (QFileInfo(entry).isFile()) {
					result.push_back({
						.id = name,
						.entry = entry,
						.root = info.absoluteFilePath(),
						.folder = true,
					});
					break;
				}
			}
		} else if (IsScriptFile(name)) {
			result.push_back({
				.id = name,
				.entry = info.absoluteFilePath(),
				.root = root,
			});
		}
	}
	return result;
}

using Stamps = base::flat_map<QString, QString>;

[[nodiscard]] QString Stamp(const QString &path) {
	const auto info = QFileInfo(path);
	return info.exists()
		? (QString::number(info.size())
			+ ':'
			+ QString::number(info.lastModified().toMSecsSinceEpoch()))
		: QString();
}

[[nodiscard]] Stamps Collect(
		const ScriptFile &file,
		const std::vector<QString> &loaded) {
	auto result = Stamps();
	result.emplace(file.entry, Stamp(file.entry));
	if (file.folder) {
		auto iterator = QDirIterator(
			file.root,
			QDir::Files | QDir::NoDotAndDotDot,
			QDirIterator::Subdirectories);
		while (iterator.hasNext() && result.size() < kMaxStampedFiles) {
			iterator.next();
			const auto path = iterator.fileInfo().absoluteFilePath();
			const auto relative = QDir(file.root).relativeFilePath(path);
			if (IsScriptFile(iterator.fileInfo().fileName())
				&& !ranges::any_of(relative.split('/'), Ignored)) {
				result.emplace(path, Stamp(path));
			}
		}
	}
	for (const auto &path : loaded) {
		result.emplace(path, Stamp(path));
	}
	return result;
}

struct PeekedScript {
	QString name;
	ScriptMeta meta;
	QStringList grants;
};

[[nodiscard]] QString ReadLiteral(const QString &text, int &i) {
	const auto quote = text[i];
	const auto size = int(text.size());
	auto result = QString();
	for (++i; i < size && text[i] != quote; ++i) {
		if (text[i] != '\\' || i + 1 >= size) {
			if (quote == '`' && text[i] == '$' && i + 1 < size
				&& text[i + 1] == '{') {
				return QString();
			}
			result += text[i];
			continue;
		}
		const auto escaped = text[++i];
		if (escaped == 'n') {
			result += '\n';
		} else if (escaped == 't') {
			result += '\t';
		} else if (escaped == 'u') {
			const auto braced = (i + 1 < size) && (text[i + 1] == '{');
			const auto from = i + (braced ? 2 : 1);
			const auto till = braced ? int(text.indexOf('}', from)) : (from + 4);
			auto ok = false;
			const auto code = (till > from && till <= size)
				? text.mid(from, till - from).toUInt(&ok, 16)
				: 0U;
			if (ok) {
				const auto point = char32_t(code);
				result += QString::fromUcs4(&point, 1);
				i = braced ? till : (till - 1);
			}
		} else if (escaped != 'r') {
			result += escaped;
		}
	}
	return result;
}

[[nodiscard]] PeekedScript PeekText(const QByteArray &bytes) {
	const auto text = QString::fromUtf8(bytes.left(kMaxPeekSize));
	const auto start = text.indexOf(u"defineScript("_q);
	const auto open = (start < 0) ? -1 : int(text.indexOf('{', start));
	if (open < 0) {
		return {};
	}
	auto result = PeekedScript();
	const auto assign = [&](const QString &key, const QString &value) {
		if (key == u"name"_q) {
			result.name = value;
		} else if (key == u"version"_q) {
			result.meta.version = value;
		} else if (key == u"description"_q) {
			result.meta.description = value;
		} else if (key == u"author"_q) {
			result.meta.author = value;
		} else if (key == u"icon"_q) {
			result.meta.icon = value;
		} else if (key == u"homepage"_q) {
			result.meta.homepage = value;
		} else if (key == u"scope"_q) {
			result.meta.app = (value == u"app"_q);
		}
	};
	auto object = QString();
	auto innerKey = QString();
	auto innerExpect = false;
	const auto assignInner = [&](const QString &value) {
		if (object == u"name"_q) {
			result.meta.names.emplace_back(innerKey, value);
		} else if (object == u"description"_q) {
			result.meta.descriptions.emplace_back(innerKey, value);
		}
	};
	const auto size = int(text.size());
	const auto nextSolid = [&](int from) {
		while (from < size && text[from].isSpace()) {
			++from;
		}
		return from;
	};
	auto depth = 0;
	auto key = QString();
	auto expectValue = false;
	auto inGrants = false;
	auto previous = QChar('(');
	for (auto i = open; i < size; ++i) {
		const auto c = text[i];
		if (c.isSpace()) {
			continue;
		} else if (c == '/' && i + 1 < size && text[i + 1] == '/') {
			i = int(text.indexOf('\n', i));
			if (i < 0) {
				break;
			}
			continue;
		} else if (c == '/' && i + 1 < size && text[i + 1] == '*') {
			i = int(text.indexOf(u"*/"_q, i + 2));
			if (i < 0) {
				break;
			}
			++i;
			continue;
		} else if (c == '/' && QString(u"(,=:[!&|?{};"_q).contains(previous)) {
			auto inClass = false;
			for (++i; i < size; ++i) {
				if (text[i] == '\\') {
					++i;
				} else if (text[i] == '[') {
					inClass = true;
				} else if (text[i] == ']') {
					inClass = false;
				} else if (text[i] == '/' && !inClass) {
					break;
				}
			}
			previous = 'x';
			continue;
		} else if (c == '\'' || c == '"' || c == '`') {
			const auto value = ReadLiteral(text, i);
			previous = 'x';
			if (depth == 1 && !expectValue) {
				const auto colon = nextSolid(i + 1);
				if (colon < size && text[colon] == ':') {
					key = value;
					expectValue = true;
					previous = ':';
					i = colon;
				}
			} else if (depth == 1 && expectValue) {
				assign(key, value);
				expectValue = false;
			} else if (depth == 2 && inGrants && !value.isEmpty()) {
				result.grants.push_back(value);
			} else if (depth == 2 && !object.isEmpty() && !innerExpect) {
				const auto colon = nextSolid(i + 1);
				if (colon < size && text[colon] == ':') {
					innerKey = value;
					innerExpect = true;
					previous = ':';
					i = colon;
				}
			} else if (depth == 2 && !object.isEmpty()) {
				assignInner(value);
				innerExpect = false;
			}
			continue;
		} else if (depth == 2
			&& !object.isEmpty()
			&& (c.isLetterOrNumber() || c == '_' || c == '$')) {
			auto end = i;
			while (end < size
				&& (text[end].isLetterOrNumber()
					|| text[end] == '_'
					|| text[end] == '$')) {
				++end;
			}
			const auto word = text.mid(i, end - i);
			const auto colon = nextSolid(end);
			if (!innerExpect && c.isLetter() && colon < size
				&& text[colon] == ':') {
				innerKey = word;
				innerExpect = true;
				previous = ':';
				i = colon;
			} else {
				if (innerExpect
					&& object == u"requires"_q
					&& innerKey == u"tele"_q) {
					result.meta.tele = word.toInt();
				}
				innerExpect = false;
				previous = 'x';
				i = end - 1;
			}
			continue;
		} else if (depth == 1 && (c.isLetter() || c == '_' || c == '$')) {
			auto end = i;
			while (end < size
				&& (text[end].isLetterOrNumber()
					|| text[end] == '_'
					|| text[end] == '$')) {
				++end;
			}
			const auto word = text.mid(i, end - i);
			const auto colon = nextSolid(end);
			if (!expectValue && colon < size && text[colon] == ':') {
				key = word;
				expectValue = true;
				previous = ':';
				i = colon;
			} else {
				expectValue = false;
				previous = 'x';
				i = end - 1;
			}
			continue;
		} else if (c == '{' || c == '[' || c == '(') {
			if (depth == 1 && c == '[' && expectValue && key == u"grants"_q) {
				inGrants = true;
			} else if (depth == 1
				&& c == '{'
				&& expectValue
				&& (key == u"name"_q
					|| key == u"description"_q
					|| key == u"requires"_q)) {
				object = key;
				innerExpect = false;
			}
			++depth;
			expectValue = false;
		} else if (c == '}' || c == ']' || c == ')') {
			if (--depth <= 0) {
				break;
			} else if (depth == 1) {
				inGrants = false;
				object = QString();
			}
		} else if (c == ',' && depth == 1) {
			expectValue = false;
		} else if (c == ',' && depth == 2) {
			innerExpect = false;
		}
		previous = c;
	}
	if (result.name.isEmpty()) {
		result.name = PickLocalized(result.meta.names, QString());
	}
	if (result.meta.description.isEmpty()) {
		result.meta.description = PickLocalized(
			result.meta.descriptions,
			QString());
	}
	return result;
}

[[nodiscard]] QString SourceVersion(const QByteArray &content, bool package) {
	if (IsScriptPackage(content) != package) {
		return QString();
	} else if (!package) {
		return PeekText(content).meta.version;
	}
	const auto read = ReadScriptPackage(content);
	return read.error.isEmpty()
		? PeekText(ScriptPackageEntry(read)).meta.version
		: QString();
}

[[nodiscard]] PeekedScript PeekScript(const QString &path) {
	auto file = QFile(path);
	return file.open(QIODevice::ReadOnly)
		? PeekText(file.read(kMaxPeekSize))
		: PeekedScript();
}

[[nodiscard]] bool IsAppScript(const ScriptFile &file) {
	struct Cached {
		QString stamp;
		bool app = false;
	};
	static auto cache = base::flat_map<QString, Cached>();
	const auto stamp = Stamp(file.entry);
	auto &cached = cache[file.entry];
	if (cached.stamp.isEmpty() || cached.stamp != stamp) {
		cached = Cached{
			.stamp = stamp,
			.app = PeekScript(file.entry).meta.app,
		};
	}
	return cached.app;
}

[[nodiscard]] std::vector<ScriptFile> ScanScope(
		const QString &folder,
		bool app) {
	auto result = Scan(folder);
	result.erase(ranges::remove_if(result, [&](const ScriptFile &file) {
		return IsAppScript(file) != app;
	}), end(result));
	return result;
}

struct ParsedVersion {
	std::vector<qint64> numbers;
	QStringList prerelease;
};

[[nodiscard]] std::optional<ParsedVersion> ParseVersion(QString text) {
	text = text.trimmed();
	if (text.startsWith('v') || text.startsWith('V')) {
		text = text.mid(1);
	}
	if (const auto plus = text.indexOf('+'); plus >= 0) {
		text = text.left(plus);
	}
	const auto dash = text.indexOf('-');
	auto result = ParsedVersion();
	for (const auto &part : (dash >= 0 ? text.left(dash) : text).split('.')) {
		auto ok = false;
		const auto number = part.toLongLong(&ok);
		if (!ok || number < 0) {
			return std::nullopt;
		}
		result.numbers.push_back(number);
	}
	if (dash >= 0) {
		result.prerelease = text.mid(dash + 1).split('.');
	}
	return result;
}

[[nodiscard]] int ComparePrerelease(const QString &a, const QString &b) {
	auto aNumeric = false;
	auto bNumeric = false;
	const auto x = a.toLongLong(&aNumeric);
	const auto y = b.toLongLong(&bNumeric);
	if (aNumeric && bNumeric) {
		return (x < y) ? -1 : (x > y) ? 1 : 0;
	} else if (aNumeric != bNumeric) {
		return aNumeric ? -1 : 1;
	}
	const auto compared = a.compare(b);
	return (compared < 0) ? -1 : (compared > 0) ? 1 : 0;
}

[[nodiscard]] int CompareVersions(
		const ParsedVersion &a,
		const ParsedVersion &b) {
	const auto count = std::max(a.numbers.size(), b.numbers.size());
	for (auto i = std::size_t(); i != count; ++i) {
		const auto x = (i < a.numbers.size()) ? a.numbers[i] : qint64();
		const auto y = (i < b.numbers.size()) ? b.numbers[i] : qint64();
		if (x != y) {
			return (x < y) ? -1 : 1;
		}
	}
	if (a.prerelease.isEmpty() || b.prerelease.isEmpty()) {
		return a.prerelease.isEmpty()
			? (b.prerelease.isEmpty() ? 0 : 1)
			: -1;
	}
	const auto common = std::min(a.prerelease.size(), b.prerelease.size());
	for (auto i = 0; i != int(common); ++i) {
		if (const auto result = ComparePrerelease(
				a.prerelease[i],
				b.prerelease[i])) {
			return result;
		}
	}
	return (a.prerelease.size() < b.prerelease.size())
		? -1
		: (a.prerelease.size() > b.prerelease.size())
		? 1
		: 0;
}

void Fetch(
		not_null<QNetworkAccessManager*> network,
		const QUrl &url,
		const QString &etag,
		qint64 limit,
		Fn<void(ScriptDownload)> done) {
	if (!AllowedScriptLink(url)) {
		done({ .error = Lower(u"The link must use https."_q) });
		return;
	}
	auto request = QNetworkRequest(url);
	request.setAttribute(
		QNetworkRequest::RedirectPolicyAttribute,
		(url.scheme().toLower() == u"https"_q)
			? QNetworkRequest::NoLessSafeRedirectPolicy
			: QNetworkRequest::SameOriginRedirectPolicy);
	request.setTransferTimeout(std::chrono::milliseconds(kTransferTimeout));
	if (!etag.isEmpty()) {
		request.setRawHeader("If-None-Match", etag.toUtf8());
	}
	const auto reply = network->get(request);
	const auto large = std::make_shared<bool>(false);
	const auto tooLarge = [=] {
		return Lower(u"It's bigger than %1 MB."_q).arg(
			limit / (1024 * 1024));
	};
	QObject::connect(reply, &QNetworkReply::downloadProgress, reply, [=](
			qint64 received,
			qint64 total) {
		if (received > limit || total > limit) {
			*large = true;
			reply->abort();
		}
	});
	QObject::connect(reply, &QNetworkReply::finished, reply, [=] {
		reply->deleteLater();
		if (*large) {
			done({ .error = tooLarge() });
			return;
		} else if (reply->error() != QNetworkReply::NoError) {
			done({ .error = reply->errorString() });
			return;
		}
		const auto status = reply->attribute(
			QNetworkRequest::HttpStatusCodeAttribute).toInt();
		if (status == 304) {
			done({ .notModified = true });
			return;
		}
		auto content = reply->readAll();
		if (content.size() > limit) {
			done({ .error = tooLarge() });
			return;
		}
		done({
			.content = std::move(content),
			.name = reply->url().fileName(),
			.etag = QString::fromLatin1(reply->rawHeader("ETag")),
		});
	});
}

class Updates final : public base::has_weak_ptr {
public:
	Updates();

	[[nodiscard]] not_null<QNetworkAccessManager*> network();
	void check(const QString &only, Fn<void(QString)> done);

private:
	void scheduled();

	QNetworkAccessManager _network;
	base::Timer _timer;
	base::flat_map<QString, crl::time> _checked;
	base::flat_set<QString> _checking;

};

Updates::Updates()
: _timer([=] { scheduled(); }) {
	_timer.callOnce(kUpdatesFirstDelay);
}

not_null<QNetworkAccessManager*> Updates::network() {
	return &_network;
}

void Updates::scheduled() {
	check(QString(), nullptr);
	_timer.callOnce(kUpdatesInterval);
}

void Updates::check(const QString &only, Fn<void(QString)> done) {
	if (OfflineForLaunch()) {
		if (done) {
			done(Lower(u"Updates are off for this launch."_q));
		}
		return;
	}
	const auto folder = QDir(ScriptsFolder());
	const auto now = crl::now();
	auto started = false;
	for (const auto &pair : Folder().sources) {
		const auto id = pair.first;
		const auto &source = pair.second;
		const auto installed = QFileInfo(folder.absoluteFilePath(id));
		if ((!only.isEmpty() && id != only) || !installed.exists()) {
			continue;
		} else if (!done) {
			const auto i = _checked.find(id);
			if (_checking.contains(id)
				|| (i != end(_checked) && now - i->second < kUpdatesThrottle)) {
				continue;
			}
		}
		_checking.emplace(id);
		_checked[id] = now;
		started = true;
		const auto url = source.url;
		const auto package = installed.isDir();
		const auto limit = package
			? kScriptPackageDownloadLimit
			: kMaxUpdateSize;
		Fetch(&_network, QUrl(url), source.etag, limit, crl::guard(
			this,
			[=](ScriptDownload result) {
				_checking.remove(id);
				if (!result.error.isEmpty()) {
					LOG(("script %1: can't check for updates: %2"
						).arg(id, result.error));
				} else if (!result.notModified) {
					auto &sources = Folder().sources;
					const auto i = sources.find(id);
					if (i != end(sources) && i->second.url == url) {
						i->second.etag = result.etag;
						i->second.latest = SourceVersion(
							result.content,
							package);
						WriteSettings();
						Folder().sourcesChanged.fire({});
					}
				}
				if (done) {
					done(result.error);
				}
			}));
	}
	if (!started && done) {
		done(QString());
	}
}

[[nodiscard]] std::weak_ptr<Updates> &UpdatesInstance() {
	static auto result = std::weak_ptr<Updates>();
	return result;
}

[[nodiscard]] std::shared_ptr<Updates> AcquireUpdates() {
	auto &weak = UpdatesInstance();
	if (auto strong = weak.lock()) {
		return strong;
	}
	auto result = std::make_shared<Updates>();
	weak = result;
	return result;
}

[[nodiscard]] bool Changed(const Stamps &stamps) {
	return ranges::any_of(stamps, [](const auto &pair) {
		return Stamp(pair.first) != pair.second;
	});
}

[[nodiscard]] MsgId ReplyInChat(
		const Api::SendAction &action,
		PeerId peerId) {
	return (action.replyTo.messageId.peer == peerId)
		? action.replyTo.messageId.msg
		: MsgId();
}

[[nodiscard]] bool ForcedSilent(
		not_null<PeerData*> peer,
		Api::SendOptions options) {
	options.silent = false;
	return ShouldSendSilent(peer, options);
}

void ApplySend(Api::SendAction &action, const SendData &data, MsgId was) {
	action.options.silent = data.silentOption;
	action.options.scheduled = data.scheduled;
	if (data.replyTo == was) {
		return;
	}
	const auto peerId = action.history->peer->id;
	action.replyTo = FullReplyTo{
		.messageId = data.replyTo
			? FullMsgId(peerId, data.replyTo)
			: FullMsgId(),
		.topicRootId = action.replyTo.topicRootId,
	};
}

[[nodiscard]] bool CarriesUpdates(const TlRuntime::Combinator &method) {
	return (method.type == "Updates")
		|| (method.name == "updates.getDifference")
		|| (method.name == "updates.getChannelDifference");
}

[[nodiscard]] QString LevelName(LogLevel level) {
	switch (level) {
	case LogLevel::Info: return u"info"_q;
	case LogLevel::Warning: return u"warning"_q;
	case LogLevel::Error: return u"error"_q;
	case LogLevel::Fault: return u"fault"_q;
	}
	return u"info"_q;
}

[[nodiscard]] QStringList MigrateGrants(const QStringList &old) {
	auto result = QStringList();
	for (const auto &entry : old) {
		const auto colon = entry.indexOf(':');
		const auto name = (colon < 0) ? entry : entry.left(colon);
		const auto scope = (colon < 0) ? QString() : entry.mid(colon + 1);
		const auto scoped = [&](const QString &grant) {
			return scope.isEmpty() ? grant : (grant + '(' + scope + ')');
		};
		if (name == u"call"_q) {
			result.push_back(scoped(u"call"_q));
		} else if (name == u"updates"_q) {
			result.push_back(scoped(u"onUpdate"_q));
		} else if (name == u"requests"_q || name == u"results"_q) {
			result.push_back(scoped(u"interceptRpc"_q));
		} else if (name == u"peers"_q) {
			result.push_back(u"account.read(self, peers)"_q);
		} else if (name == u"ui"_q) {
			result.append({ u"openUrl"_q, u"notify"_q });
		} else if (name == u"clipboard"_q) {
			result.append({ u"clipboard.read"_q, u"clipboard.write"_q });
		} else if (name == u"network"_q) {
			result.push_back(scope.isEmpty()
				? u"fetch"_q
				: (u"fetch("_q
					+ (scope.startsWith(u"*."_q) ? scope.mid(2) : scope)
					+ ')'));
		}
	}
	return result;
}

[[nodiscard]] mtpBuffer ToBuffer(std::string_view bytes) {
	auto result = mtpBuffer(int(bytes.size() / sizeof(mtpPrime)));
	memcpy(result.data(), bytes.data(), result.size() * sizeof(mtpPrime));
	return result;
}

[[nodiscard]] std::string_view View(const mtpPrime *data, int size) {
	return std::string_view(
		reinterpret_cast<const char*>(data),
		std::size_t(size) * sizeof(mtpPrime));
}

[[nodiscard]] rpl::event_stream<> &AccountsChanged() {
	static auto result = rpl::event_stream<>();
	return result;
}

class Host final : public base::has_weak_ptr {
public:
	explicit Host(Main::Session *session);
	~Host();

	void rescan();
	[[nodiscard]] static Host *Find(not_null<MTP::Instance*> instance);
	[[nodiscard]] static Host *Find(not_null<Main::Session*> session);
	[[nodiscard]] static Host *App();
	static void RefreshAll();
	static void TurnOffAll();
	static void RefreshShortcut();
	[[nodiscard]] bool has(const QString &id) const;
	[[nodiscard]] std::unique_ptr<Instance> attach(
		not_null<Instance*> app,
		Fn<void()> gone);

	[[nodiscard]] bool beforeSend(
		mtpRequestId requestId,
		const mtpPrime *body,
		int size,
		MTP::ShiftedDcId shiftedDcId,
		mtpRequestId afterRequestId,
		crl::time msCanWait,
		Fn<void(mtpBuffer)> deliver);
	[[nodiscard]] bool held(mtpRequestId requestId) const;
	void beforeResult(const MTP::Response &response);
	[[nodiscard]] bool running() const;
	[[nodiscard]] std::vector<QString> scriptsWithProfileRows() const;
	[[nodiscard]] Instance *instanceFor(const QString &script) const;
	void dispatchMessage(FullMsgId id, const std::string &bytes);
	void feedDeleted(PeerId channel, const QVector<MTPint> &ids);
	[[nodiscard]] bool interceptsLinks() const;
	void interceptLink(QString url, QVariant context);
	[[nodiscard]] bool interceptsNotifications() const;
	void interceptNotification(NotificationData data);
	[[nodiscard]] bool beforeUpdate(
		const MTP::Response &message,
		Fn<void(const MTP::Response&)> deliver);
	[[nodiscard]] bool interceptSendMessage(
		const Api::MessageToSend &message,
		std::optional<MsgId> localMessageId);
	[[nodiscard]] bool interceptSendFiles(
		Ui::PreparedList &list,
		SendMediaType type,
		const std::shared_ptr<SendingAlbum> &album,
		const Api::SendAction &action);
	[[nodiscard]] bool interceptSendExisting(
		const Api::MessageToSend &message,
		DocumentData *document,
		PhotoData *photo,
		std::optional<MsgId> localMessageId);
	[[nodiscard]] bool holding(PeerId peerId) const;
	[[nodiscard]] bool interceptsDrops() const;
	[[nodiscard]] bool rewritesResults(std::string_view method) const;
	void interceptDrop(
		DropData data,
		std::shared_ptr<QMimeData> copy,
		Fn<void(not_null<const QMimeData*>)> replay);
	[[nodiscard]] bool interceptSendInline(
		not_null<UserData*> bot,
		const std::shared_ptr<InlineBots::Result> &result,
		const Api::SendAction &action,
		std::optional<MsgId> localMessageId,
		const Fn<void(bool)> &done);
	[[nodiscard]] bool interceptForward(
		Data::ResolvedForwardDraft &draft,
		const Api::SendAction &action,
		FnMut<void()> &done,
		const Fn<void(const MessageIdsList&)> &sent);
	[[nodiscard]] bool interceptSendRich(
		not_null<HistoryItem*> item,
		const MTPInputRichMessage &richMessage,
		const Api::SendAction &action);
	[[nodiscard]] std::vector<ScriptCommandRow> commands(
			not_null<PeerData*> peer) const {
		auto result = std::vector<ScriptCommandRow>();
		for (const auto &[id, instance] : instances()) {
			for (const auto &command : instance->commands(peer)) {
				result.push_back({
					.name = command.name,
					.description = command.description,
					.args = command.args,
					.script = instance->name(),
				});
			}
		}
		return result;
	}
	[[nodiscard]] bool runCommand(
			not_null<PeerData*> peer,
			Data::Thread *thread,
			const QString &name,
			const QString &args,
			const QString &full,
			Fn<void(TextWithTags)> setText) {
		for (const auto &[id, instance] : instances()) {
			for (const auto &command : instance->commands(peer)) {
				if (command.name != name) {
					continue;
				}
				const auto weak = base::make_weak(this);
				const auto history = peer->owner().history(peer);
				const auto topic = thread ? thread->asTopic() : nullptr;
				const auto sublist = thread ? thread->asSublist() : nullptr;
				const auto target = base::make_weak(thread
					? not_null<Data::Thread*>(thread)
					: not_null<Data::Thread*>(history));
				instance->runCommand(
					command.id,
					args,
					full,
					peer,
					topic ? topic->rootId() : MsgId(),
					sublist ? sublist->sublistPeer()->id : PeerId(),
					setText,
					[=](std::optional<TextWithTags> text, bool failed) {
						crl::on_main(weak, [=] {
							const auto to = target.get();
							if (failed) {
								setText(TextWithTags{ full });
							} else if (to
								&& text
								&& !text->text.trimmed().isEmpty()) {
								auto message = Api::MessageToSend(
									Api::SendAction(not_null(to)));
								message.textWithTags = *text;
								to->session().api().sendMessage(
									std::move(message));
							}
						});
					});
				return true;
			}
		}
		return false;
	}
	[[nodiscard]] std::optional<ScriptPageView> settingsView(
			const QString &id) {
		const auto instance = instanceOf(id);
		return instance ? instance->settingsView() : std::nullopt;
	}
	void revoke(const QString &id, const QString &grant);
	[[nodiscard]] ScriptStorageUsage storageUsage(const QString &id);
	void clearStorage(const QString &id);
	[[nodiscard]] QString remove(const QString &id);
	void appendActions(
		not_null<Ui::PopupMenu*> menu,
		MenuKind kind,
		const ActionContext &context);

	[[nodiscard]] std::vector<ScriptState> scripts() const;
	void setEnabled(const QString &id, bool enabled);
	void whenStarted(const QString &id, Fn<void()> done);
	void approve(const QString &id);
	void reload(const QString &id);
	void evaluate(
		const QString &target,
		const QString &code,
		Fn<void(bool, QString, QByteArray)> done);
	[[nodiscard]] std::vector<ScriptLogLine> log(const QString &id) const;
	void clearLog(const QString &id);
	[[nodiscard]] int emit(
		const QString &from,
		const QString &fromName,
		const QString &event,
		const QByteArray &payload,
		const QString &target);
	[[nodiscard]] rpl::producer<ScriptLogged> logChanges() const;
	[[nodiscard]] rpl::producer<> changes() const;

private:
	struct Link {
		QString script;
		int id = 0;
	};
	struct Held {
		mtpRequestId requestId = 0;
		const TlRuntime::Combinator *method = nullptr;
		std::vector<Link> chain;
		MTP::ShiftedDcId shiftedDcId = 0;
		mtpRequestId afterRequestId = 0;
		crl::time msCanWait = 0;
		Fn<void(mtpBuffer)> deliver;
	};
	struct Step {
		std::optional<std::string> result;
		bool nextCalled = false;
		bool finished = false;
		bool delivered = false;
	};
	struct QueuedUpdate {
		MTP::Response message;
		Fn<void(const MTP::Response&)> deliver;
	};
	using Done = Fn<void(std::string)>;
	struct HeldSend {
		SendData data;
		MsgId initialReplyTo = 0;
		Fn<void(const SendData&)> replay;
		Fn<void()> dropped;
	};
	struct Entry {
		ScriptFile file;
		Stamps stamps;
		QString error;
		QStringList requested;
		std::unique_ptr<Instance> instance;
		std::deque<ScriptLogLine> log;
		QString name;
		ScriptMeta meta;
		QStringList declared;
		Stamps metaStamps;
		bool approval = false;
		bool starting = false;
		crl::time toasted = 0;
	};

	struct Attached {
		not_null<Instance*> instance;
		Fn<void()> gone;
	};

	[[nodiscard]] static base::flat_map<
		not_null<MTP::Instance*>,
		not_null<Host*>> &Registry();
	[[nodiscard]] static Host *&AppHost();
	void detach(not_null<Instance*> instance);
	[[nodiscard]] auto instances() const
		-> std::vector<std::pair<QString, not_null<Instance*>>>;

	void refresh();
	void scheduleRefresh();
	void poll();
	void watch(const std::vector<ScriptFile> &files);
	void start(Entry &entry, bool interactive);
	void startNow(Entry &entry, bool interactive);
	void startLater(Entry &entry, bool interactive);
	void startWaiting();
	void started(const QString &id);
	void reset(Entry &entry);
	void turnOff(const QString &id, const QString &reason);
	[[nodiscard]] ScriptStorage *offStorage(const QString &id);
	void turnOffBlamed();
	void turnOffAll();
	[[nodiscard]] Entry *find(const QString &id);
	void notify(const QString &id, const QString &text);
	void append(
		const QString &id,
		LogLevel level,
		const QString &text,
		QByteArray values = {});
	void output(
		const QString &id,
		LogLevel level,
		const QString &name,
		const QString &text,
		QByteArray values);
	[[nodiscard]] Fn<void(LogLevel, QString, QString, QByteArray)> outputFor(
		const QString &id);
	void failed(const QString &id, TurnedOff why);
	void prune();
	[[nodiscard]] Instance *instanceOf(const QString &script) const;
	void step(
		std::shared_ptr<Held> held,
		int index,
		std::string bytes,
		Done done);
	void forward(std::shared_ptr<Held> held, std::string bytes, Done done);
	void intercept(
		std::string bytes,
		std::vector<QString> scripts,
		int index,
		Done done);
	[[nodiscard]] std::vector<QString> interceptors() const;
	void feed(std::string_view bytes);
	void peek(Entry &entry);
	void remember(Entry &entry, not_null<Instance*> instance);
	void runLinks(
		QString url,
		QVariant context,
		std::vector<QString> scripts,
		int index);
	void runNotifications(
		NotificationData data,
		std::vector<QString> scripts,
		int index);
	void processUpdates();
	[[nodiscard]] std::vector<QString> senders(const QString &kind) const;
	[[nodiscard]] bool holds(
		not_null<PeerData*> peer,
		const QString &kind) const;
	void hold(PeerId peerId, std::shared_ptr<HeldSend> held);
	void processSend(PeerId peerId);
	void runSend(
		std::shared_ptr<HeldSend> held,
		std::vector<QString> scripts,
		int index,
		Fn<void(bool)> done);

	[[nodiscard]] std::vector<not_null<Host*>> storageHosts();
	[[nodiscard]] QString directory() const;
	[[nodiscard]] MTP::AuthKeyPtr key() const;
	[[nodiscard]] QString fileName() const;
	[[nodiscard]] quint32 magic() const;
	[[nodiscard]] quint64 owner() const;
	void read();
	void write() const;
	void shortcutChanged() const;

	Main::Session *const _session = nullptr;
	MTP::Instance *const _mtp = nullptr;
	StorageStore _storage;
	std::vector<Attached> _attached;
	std::vector<Entry> _entries;
	base::flat_map<QString, QStringList> _grants;
	std::deque<std::pair<QString, bool>> _starts;
	base::flat_map<QString, std::vector<Fn<void()>>> _whenStarted;
	base::Timer _startTimer;
	base::flat_set<mtpRequestId> _listened;
	base::flat_set<mtpRequestId> _held;
	std::deque<QueuedUpdate> _updates;
	base::flat_map<PeerId, std::deque<std::shared_ptr<HeldSend>>> _sends;
	std::optional<MTP::Sender> _api;
	std::unique_ptr<QFileSystemWatcher> _watcher;
	base::Timer _refreshTimer;
	base::Timer _pollTimer;
	rpl::event_stream<> _changes;
	rpl::event_stream<ScriptLogged> _logged;
	std::unique_ptr<Instance> _repl;
	std::deque<ScriptLogLine> _replLog;
	rpl::lifetime _lifetime;

};

Host::Host(Main::Session *session)
: _session(session)
, _mtp(session ? &session->mtp() : nullptr)
, _storage(session)
, _startTimer([=] { startWaiting(); })
, _refreshTimer([=] { refresh(); })
, _pollTimer([=] { poll(); }) {
	if (_mtp) {
		_api.emplace(_mtp);
		Registry().emplace(_mtp, this);
		crl::on_main([] { AccountsChanged().fire({}); });
	} else {
		AppHost() = this;
	}
	read();
	if constexpr (::Platform::IsMobile()) {
		turnOffBlamed();
		shortcutChanged();
	}
	Folder().changes.events() | rpl::on_next([=] {
		refresh();
	}, _lifetime);
	refresh();
	if constexpr (::Platform::IsMobile()) {
		ScriptsResumed() | rpl::on_next([=] {
			scheduleRefresh();
		}, _lifetime);
	} else {
		_pollTimer.callEach(kPollInterval);
	}
}

Host::~Host() {
	if constexpr (::Platform::IsMobile()) {
		if (Core::IsAppLaunched() && !Core::Quitting()) {
			crl::on_main(&Core::App(), [] { RefreshShortcut(); });
		}
	}
	if (_mtp) {
		Registry().remove(_mtp);
	} else if (AppHost() == this) {
		AppHost() = nullptr;
	}
	_watcher = nullptr;
	_repl = nullptr;
	for (const auto &attached : base::take(_attached)) {
		attached.gone();
	}
	for (auto &entry : _entries) {
		entry.instance = nullptr;
	}
	if (_session) {
		ForgetMessages(_session);
		crl::on_main([] { AccountsChanged().fire({}); });
	}
}

[[nodiscard]] Window::SessionController *WindowOf(Main::Session *session) {
	if (!session) {
		const auto window = Core::App().activePrimaryWindow();
		return window ? window->sessionController() : nullptr;
	}
	auto result = (Window::SessionController*)nullptr;
	for (const auto &window : session->windows()) {
		if (window->isPrimary()) {
			return window;
		} else if (!result) {
			result = window;
		}
	}
	return result;
}

int ReplayingDrops = 0;
int ReopeningLinks = 0;
int ReschedulingNotifications = 0;

base::flat_map<not_null<MTP::Instance*>, not_null<Host*>> &Host::Registry() {
	static auto result = base::flat_map<
		not_null<MTP::Instance*>,
		not_null<Host*>>();
	return result;
}

Host *Host::Find(not_null<MTP::Instance*> instance) {
	const auto &registry = Registry();
	if (registry.empty()) {
		return nullptr;
	}
	const auto i = registry.find(instance);
	return (i != end(registry)) ? i->second.get() : nullptr;
}

Host *Host::Find(not_null<Main::Session*> session) {
	for (const auto &[mtp, host] : Registry()) {
		if (host->_session == session) {
			return host;
		}
	}
	return nullptr;
}

Host *&Host::AppHost() {
	static auto result = (Host*)nullptr;
	return result;
}

Host *Host::App() {
	return AppHost();
}

bool Host::has(const QString &id) const {
	return ranges::contains(_entries, id, [](const Entry &e) {
		return e.file.id;
	});
}

std::unique_ptr<Instance> Host::attach(
		not_null<Instance*> app,
		Fn<void()> gone) {
	if (!_session) {
		return nullptr;
	}
	const auto id = app->file().id;
	auto result = app->makeAccountView(
		_session,
		_storage.storage(id),
		_storage.storage(id + u"\n#local"_q));
	if (!result) {
		return nullptr;
	}
	const auto raw = result.get();
	_attached.push_back({ .instance = raw, .gone = std::move(gone) });
	raw->setDetach(crl::guard(this, [=] {
		detach(raw);
	}));
	return result;
}

void Host::detach(not_null<Instance*> instance) {
	_attached.erase(
		ranges::remove(_attached, instance, &Attached::instance),
		end(_attached));
}

auto Host::instances() const
-> std::vector<std::pair<QString, not_null<Instance*>>> {
	auto result = std::vector<std::pair<QString, not_null<Instance*>>>();
	for (const auto &entry : _entries) {
		if (const auto instance = entry.instance.get()) {
			result.emplace_back(entry.file.id, instance);
		}
	}
	for (const auto &attached : _attached) {
		result.emplace_back(attached.instance->file().id, attached.instance);
	}
	return result;
}

void Host::RefreshAll() {
	Folder().changes.fire({});
}

void Host::RefreshShortcut() {
	if constexpr (::Platform::IsMobile()) {
		const auto app = AppHost();
		const auto enabled = (app && !app->_grants.empty())
			|| ranges::any_of(Registry(), [](const auto &pair) {
				return !pair.second->_grants.empty();
			});
		::Platform::SetScriptsOffShortcut(enabled
			? Lower(u"Turn off scripts"_q)
			: QString());
	}
}

void Host::shortcutChanged() const {
	if (!_grants.empty()) {
		RefreshShortcut();
	} else {
		crl::on_main([] { RefreshShortcut(); });
	}
}

void Host::TurnOffAll() {
	for (const auto &[mtp, host] : Registry()) {
		host->turnOffAll();
	}
	if (const auto host = AppHost()) {
		host->turnOffAll();
	}
}

QString Host::directory() const {
	if (!_session) {
		return cWorkingDir() + u"tdata/"_q;
	}
	const auto support = _session->local().supportModePath();
	return QFileInfo(support).absolutePath() + '/';
}

MTP::AuthKeyPtr Host::key() const {
	return _session ? _session->local().peekLegacyLocalKey() : AppLocalKey();
}

QString Host::fileName() const {
	return _session ? u"tele_scripts"_q : u"tele_app_scripts"_q;
}

quint32 Host::magic() const {
	return _session ? kMagic : kAppMagic;
}

quint64 Host::owner() const {
	return _session ? _session->uniqueId() : 0;
}

void Host::read() {
	auto file = FileReadDescriptor();
	const auto key = this->key();
	if (!key || !ReadEncryptedFile(file, fileName(), directory(), key)) {
		return;
	}
	auto magic = quint32();
	auto version = qint32();
	auto owner = quint64();
	auto count = quint32();
	file.stream >> magic >> version >> owner >> count;
	if (file.stream.status() != QDataStream::Ok
		|| magic != this->magic()
		|| version < 1
		|| version > kVersion
		|| owner != this->owner()
		|| count > kMaxEntries) {
		return;
	}
	auto grants = base::flat_map<QString, QStringList>();
	for (auto i = quint32(); i != count; ++i) {
		auto id = QString();
		auto granted = QStringList();
		file.stream >> id;
		if (version > 1) {
			file.stream >> granted;
		}
		if (version == 2) {
			granted = MigrateGrants(granted);
		}
		if (file.stream.status() != QDataStream::Ok) {
			return;
		} else if (!id.isEmpty()
			&& id.size() <= kMaxIdLength
			&& granted.size() <= kMaxGranted) {
			grants.emplace(id, granted);
		}
	}
	_grants = std::move(grants);
}

void Host::write() const {
	shortcutChanged();
	const auto key = this->key();
	if (!key) {
		return;
	}
	auto size = sizeof(quint32) * 3 + sizeof(quint64);
	for (const auto &[id, granted] : _grants) {
		size += Serialize::stringSize(id) + sizeof(quint32);
		for (const auto &permission : granted) {
			size += Serialize::stringSize(permission);
		}
	}
	auto data = EncryptedDescriptor(size);
	data.stream
		<< magic()
		<< kVersion
		<< owner()
		<< quint32(_grants.size());
	for (const auto &[id, granted] : _grants) {
		data.stream << id << granted;
	}
	auto file = FileWriteDescriptor(fileName(), directory());
	file.writeEncrypted(data, key);
}

void Host::scheduleRefresh() {
	_refreshTimer.callOnce(kRefreshDelay);
}

void Host::rescan() {
	_refreshTimer.cancel();
	refresh();
}

void Host::poll() {
	if (_refreshTimer.isActive()) {
		return;
	}
	const auto files = ScanScope(ScriptsFolder(), !_session);
	auto same = (files.size() == _entries.size());
	for (auto i = 0; same && i != int(files.size()); ++i) {
		same = (files[i].id == _entries[i].file.id)
			&& (files[i].entry == _entries[i].file.entry);
	}
	if (!same) {
		scheduleRefresh();
		return;
	}
	for (const auto &entry : _entries) {
		if (entry.instance && Changed(entry.stamps)) {
			scheduleRefresh();
			return;
		}
	}
}

void Host::watch(const std::vector<ScriptFile> &files) {
	_watcher = nullptr;
	const auto folder = ScriptsFolder();
	if (!QDir(folder).exists()) {
		return;
	}
	auto paths = QStringList{ QDir(folder).absolutePath() };
	auto iterator = QDirIterator(
		folder,
		QDir::Files | QDir::Dirs | QDir::NoDotAndDotDot,
		QDirIterator::Subdirectories);
	while (iterator.hasNext() && paths.size() < kMaxWatched) {
		iterator.next();
		const auto info = iterator.fileInfo();
		const auto relative = QDir(folder).relativeFilePath(
			info.absoluteFilePath());
		if (ranges::any_of(relative.split('/'), Ignored)) {
			continue;
		} else if (info.isDir() || IsScriptFile(info.fileName())) {
			paths.push_back(info.absoluteFilePath());
		}
	}
	for (const auto &entry : _entries) {
		for (const auto &[path, stamp] : entry.stamps) {
			const auto info = QFileInfo(path);
			const auto watched = info.exists() ? path : info.absolutePath();
			if (paths.size() < kMaxWatched
				&& QFileInfo(watched).exists()
				&& !paths.contains(watched)) {
				paths.push_back(watched);
			}
		}
	}
	_watcher = std::make_unique<QFileSystemWatcher>(paths);
	QObject::connect(
		_watcher.get(),
		&QFileSystemWatcher::directoryChanged,
		[=] { scheduleRefresh(); });
	QObject::connect(
		_watcher.get(),
		&QFileSystemWatcher::fileChanged,
		[=] { scheduleRefresh(); });
}

void Host::refresh() {
	WriteTypings(ScriptsFolder());
	const auto files = ScanScope(ScriptsFolder(), !_session);
	auto entries = std::vector<Entry>();
	entries.reserve(files.size());
	for (const auto &file : files) {
		const auto i = ranges::find(_entries, file.id, [](const Entry &e) {
			return e.file.id;
		});
		if (i != end(_entries) && i->file.entry == file.entry) {
			entries.push_back(std::move(*i));
		} else {
			entries.push_back({ .file = file });
		}
	}
	for (auto &entry : _entries) {
		entry.instance = nullptr;
	}
	_entries = std::move(entries);
	for (auto &entry : _entries) {
		if (!_grants.contains(entry.file.id)) {
			const auto off = offStorage(entry.file.id);
			const auto reason = off ? off->find(kOffReason) : nullptr;
			reset(entry);
			entry.error = reason ? QString::fromUtf8(*reason) : QString();
			entry.stamps = Stamps();
			if (entry.metaStamps.empty() || Changed(entry.metaStamps)) {
				peek(entry);
			}
		} else if (entry.starting) {
			continue;
		} else if (Changed(entry.stamps)
			|| (!entry.instance
				&& entry.error.isEmpty()
				&& !entry.approval)) {
			start(entry, false);
		} else if (entry.instance) {
			for (const auto &path : entry.instance->files()) {
				entry.stamps.emplace(path, Stamp(path));
			}
		}
	}
	if constexpr (!::Platform::IsMobile()) {
		watch(files);
	}
	_changes.fire({});
}

Host::Entry *Host::find(const QString &id) {
	const auto i = ranges::find(_entries, id, [](const Entry &e) {
		return e.file.id;
	});
	return (i != end(_entries)) ? &*i : nullptr;
}

void Host::reset(Entry &entry) {
	entry.instance = nullptr;
	entry.error = QString();
	entry.approval = false;
	entry.starting = false;
	entry.requested = QStringList();
}

void Host::start(Entry &entry, bool interactive) {
	if (!_starts.empty() || ScriptTimeWait() > 0) {
		startLater(entry, interactive);
	} else {
		startNow(entry, interactive);
	}
}

void Host::startLater(Entry &entry, bool interactive) {
	const auto id = entry.file.id;
	reset(entry);
	entry.starting = true;
	if (!ranges::contains(_starts, id, &std::pair<QString, bool>::first)) {
		_starts.emplace_back(id, interactive);
	}
	if (!_startTimer.isActive()) {
		_startTimer.callOnce(ScriptTimeWait());
	}
}

void Host::startWaiting() {
	while (!_starts.empty()) {
		if (const auto wait = ScriptTimeWait()) {
			_startTimer.callOnce(wait);
			return;
		}
		const auto [id, interactive] = _starts.front();
		_starts.pop_front();
		const auto entry = find(id);
		if (!entry || !entry->starting) {
			continue;
		}
		startNow(*entry, interactive);
		_changes.fire({});
		started(id);
		if (!_starts.empty()) {
			_startTimer.callOnce(kStartGap);
		}
		return;
	}
}

void Host::whenStarted(const QString &id, Fn<void()> done) {
	const auto entry = find(id);
	if (entry && entry->starting) {
		_whenStarted[id].push_back(std::move(done));
	} else {
		done();
	}
}

void Host::started(const QString &id) {
	const auto entry = find(id);
	if (entry && entry->starting) {
		return;
	}
	for (const auto &done : _whenStarted.take(id).value_or(
			std::vector<Fn<void()>>())) {
		done();
	}
}

void Host::turnOff(const QString &id, const QString &reason) {
	if (const auto off = offStorage(id)) {
		[[maybe_unused]] const auto set = off->set(
			kOffReason,
			reason.toUtf8());
	}
	_grants.remove(id);
	write();
}

ScriptStorage *Host::offStorage(const QString &id) {
	return ::Platform::IsMobile()
		? _storage.storage(id + u"\n#off"_q).get()
		: nullptr;
}

void Host::turnOffBlamed() {
	auto reasons = std::vector<std::pair<QString, QString>>();
	for (const auto &[id, granted] : base::duplicate(_grants)) {
		const auto blame = TakeScriptBlame(ScriptGuardKey(owner(), id));
		if (AllTurnedOff || blame != ScriptBlame::None) {
			reasons.emplace_back(id, AllTurnedOff
				? Lower(u"Turned off from the home screen."_q)
				: (blame == ScriptBlame::Running)
				? Lower(u"Turned off, tele closed unexpectedly while "
					"this script was running."_q)
				: (blame == ScriptBlame::Starting)
				? Lower(u"Turned off, tele closed unexpectedly soon after "
					"this script started."_q)
				: Lower(u"Turned off, tele closed unexpectedly twice "
					"in a row. Turn your scripts on one by one."_q));
		}
	}
	for (const auto &[id, reason] : reasons) {
		turnOff(id, reason);
		notify(id, Lower(u"Script %1: %2"_q).arg(
			QFileInfo(id).completeBaseName(),
			reason));
	}
}

void Host::turnOffAll() {
	const auto reason = Lower(u"Turned off from the home screen."_q);
	for (const auto &[id, granted] : base::duplicate(_grants)) {
		turnOff(id, reason);
		if (const auto entry = find(id)) {
			reset(*entry);
			entry->error = reason;
		}
	}
	_changes.fire({});
}

void Host::startNow(Entry &entry, bool interactive) {
	reset(entry);
	const auto id = entry.file.id;
	const auto guard = ScriptGuardKey(owner(), id);
	GuardScriptStart(guard);
	const auto outer = EnterGuardedScript(guard);
	const auto left = gsl::finally([&] {
		LeaveGuardedScript(outer);
		if (!entry.instance) {
			ForgetScriptStart(guard);
		}
	});
	const auto unmet = TeleRequirementError(
		PeekScript(entry.file.entry).meta.tele);
	if (!unmet.isEmpty()) {
		peek(entry);
		entry.error = unmet;
		entry.stamps = Collect(entry.file, {});
		append(id, LogLevel::Warning, u"can't start: "_q + unmet);
		return;
	}
	auto instance = std::make_unique<Instance>(
		_session,
		entry.file,
		_storage.storage(id),
		_storage.storage(id + u"\n#local"_q),
		outputFor(id),
		[=](TurnedOff why) { failed(id, why); });
	instance->setGuardKey(guard);
	instance->setChangedCallback(crl::guard(this, [=] {
		_changes.fire({});
	}));
	const auto loaded = instance->load();
	entry.stamps = Collect(entry.file, instance->files());
	if (auto waiting = instance->waiting()) {
		if (entry.name.isEmpty()) {
			peek(entry);
		}
		entry.starting = true;
		StripLater(std::move(*waiting), crl::guard(this, [=] {
			const auto entry = find(id);
			if (entry && entry->starting) {
				start(*entry, interactive);
				_changes.fire({});
				started(id);
			}
		}));
		return;
	}
	remember(entry, instance.get());
	if (loaded) {
		auto ignored = QString();
		const auto i = _grants.find(id);
		const auto granted = Permissions::Parse(
			(i != end(_grants)) ? i->second : QStringList(),
			ignored);
		if (!granted.covers(instance->permissions())) {
			entry.approval = true;
			entry.requested = instance->permissions().strings();
			LOG(("script %1: waiting for approval of %2"
				).arg(id, entry.requested.join(u", "_q)));
			append(id, LogLevel::Warning, u"waiting for approval of %1"_q.arg(
				entry.requested.join(u", "_q)));
			if (!interactive) {
				notify(id, Lower(u"Script %1 asks for more grants, "
					"review them in Settings > tele > Scripts."_q
				).arg(instance->name()));
			}
			return;
		}
	}
	const auto started = loaded && instance->run();
	entry.stamps = Collect(entry.file, instance->files());
	if (started) {
		entry.instance = std::move(instance);
	} else {
		entry.error = instance->error();
		if (::Platform::IsMobile() && instance->overran()) {
			entry.error = Lower(u"Turned off, it took too long to start."_q);
			turnOff(id, entry.error);
		}
		LOG(("script %1: can't start: %2").arg(id, entry.error));
		append(id, LogLevel::Fault, u"can't start: "_q + entry.error);
		notify(id, Lower(u"Script %1: %2"_q).arg(
			instance->name(),
			entry.error));
	}
}

Fn<void(LogLevel, QString, QString, QByteArray)> Host::outputFor(
		const QString &id) {
	return [=](LogLevel level, QString name, QString text, QByteArray values) {
		output(id, level, name, text, std::move(values));
	};
}

void Host::output(
		const QString &id,
		LogLevel level,
		const QString &name,
		const QString &text,
		QByteArray values) {
	append(id, level, text, std::move(values));
	if (level == LogLevel::Fault && !id.isEmpty()) {
		notify(id, Lower(u"Script %1: %2"_q).arg(name, text));
	}
}

void Host::append(
		const QString &id,
		LogLevel level,
		const QString &text,
		QByteArray values) {
	auto line = ScriptLogLine{
		.time = QDateTime::currentMSecsSinceEpoch(),
		.level = LevelName(level),
		.text = text,
		.values = std::move(values),
	};
	auto &log = [&]() -> std::deque<ScriptLogLine>& {
		if (id.isEmpty()) {
			return _replLog;
		}
		const auto i = ranges::find(_entries, id, [](const Entry &e) {
			return e.file.id;
		});
		return (i != end(_entries)) ? i->log : _replLog;
	}();
	if (!id.isEmpty() && &log == &_replLog) {
		return;
	}
	log.push_back(line);
	while (log.size() > kMaxLogLines) {
		log.pop_front();
	}
	if (log.size() > kMaxStructuredLines) {
		log[log.size() - kMaxStructuredLines - 1].values = QByteArray();
	}
	_logged.fire({ .id = id, .line = std::move(line) });
}

int Host::emit(
		const QString &from,
		const QString &fromName,
		const QString &event,
		const QByteArray &payload,
		const QString &target) {
	auto count = 0;
	for (const auto &[id, instance] : instances()) {
		if (id == from
			|| (!target.isEmpty() && id != target)
			|| !instance->listens(event)) {
			continue;
		}
		++count;
		instance->receive(event, payload, from, fromName);
	}
	return count;
}

void Host::clearLog(const QString &id) {
	const auto i = ranges::find(_entries, id, [](const Entry &e) {
		return e.file.id;
	});
	if (i != end(_entries)) {
		i->log.clear();
	}
}

std::vector<ScriptLogLine> Host::log(const QString &id) const {
	if (id.isEmpty()) {
		return { begin(_replLog), end(_replLog) };
	}
	const auto i = ranges::find(_entries, id, [](const Entry &e) {
		return e.file.id;
	});
	return (i != end(_entries))
		? std::vector<ScriptLogLine>(begin(i->log), end(i->log))
		: std::vector<ScriptLogLine>();
}

rpl::producer<ScriptLogged> Host::logChanges() const {
	return _logged.events();
}

void Host::reload(const QString &id) {
	const auto i = ranges::find(_entries, id, [](const Entry &e) {
		return e.file.id;
	});
	if (i != end(_entries) && _grants.contains(id)) {
		i->toasted = 0;
		start(*i, true);
		_changes.fire({});
	}
}

void Host::evaluate(
		const QString &target,
		const QString &code,
		Fn<void(bool, QString, QByteArray)> done) {
	if (target.isEmpty()) {
		if (!_repl) {
			const auto folder = QDir(ScriptsFolder()).absolutePath();
			_repl = std::make_unique<Instance>(
				_session,
				ScriptFile{
					.id = QString(),
					.entry = folder + u"/<repl>.ts"_q,
					.root = folder,
				},
				_storage.storage(u"<repl>"_q),
				_storage.storage(u"<repl>\n#local"_q),
				outputFor(QString()),
				nullptr);
			_repl->startScratch();
		}
		_repl->evaluate(code, std::move(done));
		return;
	}
	const auto i = ranges::find(_entries, target, [](const Entry &e) {
		return e.file.id;
	});
	if (i == end(_entries) || !i->instance) {
		done(false, Lower(u"The script isn't running."_q), {});
		return;
	}
	i->instance->evaluate(code, std::move(done));
}

void Host::notify(const QString &id, const QString &text) {
	const auto i = ranges::find(_entries, id, [](const Entry &e) {
		return e.file.id;
	});
	if (_session) {
		ScriptNotice(
			_session,
			(i != end(_entries) && i->instance)
				? i->instance->name()
				: QFileInfo(id).completeBaseName(),
			NoticeTone::Warning,
			TextWithEntities{ text });
	}
	const auto now = crl::now();
	if (i != end(_entries)) {
		if (i->toasted && now - i->toasted < kToastMerge) {
			return;
		}
		i->toasted = now;
	}
	crl::on_main(this, [=] {
		if (const auto window = WindowOf(_session)) {
			window->showToast(text);
		} else if (const auto primary = _session
				? nullptr
				: Core::App().activePrimaryWindow()) {
			primary->showToast(text);
		}
	});
}

void Host::failed(const QString &id, TurnedOff why) {
	crl::on_main(this, [=] {
		const auto i = ranges::find(_entries, id, [](const Entry &e) {
			return e.file.id;
		});
		if (i == end(_entries) || !i->instance) {
			return;
		}
		const auto name = i->instance->name();
		i->instance = nullptr;
		i->error = (why == TurnedOff::Busy)
			? Lower(u"Turned off, it kept tele busy for too long."_q)
			: (why == TurnedOff::Windows)
			? Lower(u"Turned off, it kept opening windows."_q)
			: Lower(u"Turned off after failing 5 times in a row."_q);
		i->toasted = 0;
		turnOff(id, i->error);
		notify(id, ((why == TurnedOff::Busy)
			? Lower(u"Script %1 kept tele busy and was turned off."_q)
			: (why == TurnedOff::Windows)
			? Lower(u"Script %1 kept opening windows and was turned off."_q)
			: Lower(u"Script %1 kept failing and was turned off."_q)
		).arg(name));
		_changes.fire({});
	});
}

void Host::remember(Entry &entry, not_null<Instance*> instance) {
	entry.name = instance->name();
	entry.meta = instance->meta();
	entry.declared = instance->permissions().strings();
	entry.metaStamps = Collect(entry.file, instance->files());
}

void Host::peek(Entry &entry) {
	auto peeked = PeekScript(entry.file.entry);
	entry.name = std::move(peeked.name);
	entry.meta = std::move(peeked.meta);
	entry.declared = std::move(peeked.grants);
	entry.metaStamps = Stamps{
		{ entry.file.entry, Stamp(entry.file.entry) },
	};
}

void Host::revoke(const QString &id, const QString &grant) {
	const auto i = _grants.find(id);
	if (i == end(_grants) || !i->second.removeAll(grant)) {
		return;
	}
	write();
	const auto j = ranges::find(_entries, id, [](const Entry &e) {
		return e.file.id;
	});
	if (j != end(_entries)) {
		start(*j, true);
	}
	_changes.fire({});
}

ScriptStorageUsage Host::storageUsage(const QString &id) {
	auto result = ScriptStorageUsage();
	for (const auto host : storageHosts()) {
		const auto storage = host->_storage.storage(id);
		const auto locals = host->_storage.storage(id + u"\n#local"_q);
		result.keys += int(storage->keys().size());
		result.bytes += storage->size();
		result.locals += int(locals->keys().size());
		result.localBytes += locals->size();
	}
	return result;
}

std::vector<not_null<Host*>> Host::storageHosts() {
	auto result = std::vector<not_null<Host*>>{ this };
	if (!_session) {
		for (const auto &[mtp, host] : Registry()) {
			result.push_back(host);
		}
	}
	return result;
}

void Host::clearStorage(const QString &id) {
	for (const auto host : storageHosts()) {
		host->_storage.storage(id)->clear();
		host->_storage.storage(id + u"\n#local"_q)->clear();
	}
	const auto i = ranges::find(_entries, id, [](const Entry &e) {
		return e.file.id;
	});
	if (i != end(_entries) && i->instance) {
		start(*i, true);
	}
	_changes.fire({});
}

QString Host::remove(const QString &id) {
	const auto i = ranges::find(_entries, id, [](const Entry &e) {
		return e.file.id;
	});
	if (i == end(_entries)) {
		return Lower(u"This script is already gone."_q);
	}
	const auto path = i->file.folder ? i->file.root : i->file.entry;
	i->instance = nullptr;
	if (!QFile::moveToTrash(path)) {
		const auto removed = i->file.folder
			? QDir(path).removeRecursively()
			: QFile::remove(path);
		if (!removed) {
			return Lower(u"Can't remove %1."_q).arg(
				QDir::toNativeSeparators(path));
		}
	}
	_grants.remove(id);
	SetScriptSource(id, QString());
	write();
	refresh();
	return QString();
}

std::vector<ScriptState> Host::scripts() const {
	auto result = std::vector<ScriptState>();
	result.reserve(_entries.size());
	for (const auto &entry : _entries) {
		const auto &meta = entry.meta;
		const auto icon = [&] {
			const auto lower = meta.icon.toLower();
			const auto image = lower.endsWith(u".png"_q)
				|| lower.endsWith(u".jpg"_q)
				|| lower.endsWith(u".jpeg"_q)
				|| lower.endsWith(u".webp"_q)
				|| lower.endsWith(u".svg"_q);
			return image
				? QDir(entry.file.root).absoluteFilePath(meta.icon)
				: meta.icon;
		}();
		const auto &sources = Folder().sources;
		const auto source = sources.find(entry.file.id);
		const auto sourced = (source != end(sources));
		result.push_back({
			.id = entry.file.id,
			.name = (!meta.names.empty()
				? PickLocalized(meta.names, entry.file.id)
				: entry.instance
				? entry.instance->name()
				: !entry.name.isEmpty()
				? entry.name
				: entry.file.id),
			.version = meta.version,
			.description = PickLocalized(
				meta.descriptions,
				meta.description),
			.author = meta.author,
			.icon = icon,
			.homepage = meta.homepage,
			.path = entry.file.entry,
			.root = entry.file.root,
			.error = (entry.error.isEmpty()
				&& !_grants.contains(entry.file.id))
				? TeleRequirementError(meta.tele)
				: entry.error,
			.source = sourced ? source->second.url : QString(),
			.update = (sourced
				&& NewerScriptVersion(meta.version, source->second.latest))
				? source->second.latest
				: QString(),
			.declared = entry.declared,
			.requested = entry.requested,
			.granted = [&] {
				const auto i = _grants.find(entry.file.id);
				return (i != end(_grants)) ? i->second : QStringList();
			}(),
			.folder = entry.file.folder,
			.enabled = _grants.contains(entry.file.id),
			.running = (entry.instance != nullptr),
			.approval = entry.approval,
			.settings = entry.instance && entry.instance->hasSettings(),
			.app = !_session,
		});
	}
	return result;
}

void Host::setEnabled(const QString &id, bool enabled) {
	if (enabled == _grants.contains(id)) {
		return;
	}
	if (const auto off = offStorage(id)) {
		off->remove(kOffReason);
	}
	if (enabled) {
		_grants.emplace(id, QStringList());
	} else {
		_grants.remove(id);
	}
	write();
	const auto i = ranges::find(_entries, id, [](const Entry &e) {
		return e.file.id;
	});
	if (i != end(_entries)) {
		if (enabled) {
			i->toasted = 0;
			start(*i, true);
		} else {
			reset(*i);
			_whenStarted.remove(id);
		}
	}
	_changes.fire({});
}

void Host::approve(const QString &id) {
	const auto i = ranges::find(_entries, id, [](const Entry &e) {
		return e.file.id;
	});
	if (i == end(_entries) || !i->approval || !_grants.contains(id)) {
		return;
	}
	_grants[id] = i->requested;
	write();
	start(*i, true);
	_changes.fire({});
}

rpl::producer<> Host::changes() const {
	return _changes.events();
}

void Host::prune() {
	while (_listened.size() > kMaxPending) {
		_listened.erase(_listened.begin());
	}
}

Instance *Host::instanceOf(const QString &script) const {
	const auto i = ranges::find(_entries, script, [](const Entry &e) {
		return e.file.id;
	});
	if (i != end(_entries)) {
		return i->instance.get();
	}
	const auto j = ranges::find_if(_attached, [&](const Attached &a) {
		return (a.instance->file().id == script);
	});
	return (j != end(_attached)) ? j->instance.get() : nullptr;
}

std::vector<QString> Host::interceptors() const {
	auto result = std::vector<QString>();
	for (const auto &[id, instance] : instances()) {
		if (instance->interceptsUpdates()) {
			result.push_back(id);
		}
	}
	return result;
}

bool Host::beforeSend(
		mtpRequestId requestId,
		const mtpPrime *body,
		int size,
		MTP::ShiftedDcId shiftedDcId,
		mtpRequestId afterRequestId,
		crl::time msCanWait,
		Fn<void(mtpBuffer)> deliver) {
	if (size <= 0) {
		return false;
	}
	const auto view = View(body, size);
	const auto method = TlRuntime::BundledSchema().method(LeadingId(view));
	if (!method) {
		return false;
	}
	const auto listened = CarriesUpdates(*method)
		&& ranges::any_of(instances(), [](const auto &pair) {
			return pair.second->listens();
		});
	if (listened) {
		_listened.emplace(requestId);
		prune();
	}
	if (Sending > 0) {
		return false;
	} else if (AiAnswerRequest(_session, method->name, view, deliver)) {
		return true;
	}
	auto chain = std::vector<Link>();
	for (const auto &[script, instance] : instances()) {
		for (const auto id : instance->middlewares(method->name)) {
			chain.push_back({ .script = script, .id = id });
		}
	}
	const auto difference = (method->name == "updates.getDifference"
		|| method->name == "updates.getChannelDifference")
		&& !interceptors().empty();
	if (chain.empty() && !difference) {
		return false;
	}
	auto held = std::make_shared<Held>(Held{
		.requestId = requestId,
		.method = method,
		.chain = std::move(chain),
		.shiftedDcId = shiftedDcId,
		.afterRequestId = afterRequestId,
		.msCanWait = msCanWait,
		.deliver = std::move(deliver),
	});
	_held.emplace(requestId);
	crl::on_main(this, [=, bytes = std::string(view)] {
		step(held, 0, bytes, [=](std::string result) {
			crl::on_main(this, [=] {
				_held.remove(held->requestId);
				held->deliver(ToBuffer(result));
			});
		});
	});
	return true;
}

bool Host::held(mtpRequestId requestId) const {
	return _held.contains(requestId);
}

void Host::step(
		std::shared_ptr<Held> held,
		int index,
		std::string bytes,
		Done done) {
	if (index >= int(held->chain.size())) {
		forward(std::move(held), std::move(bytes), std::move(done));
		return;
	}
	const auto &link = held->chain[index];
	const auto instance = instanceOf(link.script);
	if (!instance || !instance->hasRegistration(link.id)) {
		step(std::move(held), index + 1, std::move(bytes), std::move(done));
		return;
	}
	const auto state = std::make_shared<Step>();
	const auto weak = base::make_weak(this);
	const auto finish = [=](std::string result) {
		if (!state->delivered) {
			state->delivered = true;
			done(std::move(result));
		}
	};
	instance->runMiddleware(
		link.id,
		*held->method,
		bytes,
		[=](std::string next, Fn<void(std::string)> resolve) {
			state->nextCalled = true;
			crl::on_main(weak, [=] {
				step(held, index + 1, next, [=](std::string result) {
					state->result = result;
					if (state->finished) {
						finish(result);
					} else {
						resolve(result);
					}
				});
			});
		},
		[=](MiddlewareOutcome outcome) {
			if (state->finished) {
				return;
			}
			state->finished = true;
			crl::on_main(weak, [=] {
				if (outcome.bytes) {
					finish(*outcome.bytes);
				} else if (state->result) {
					finish(*state->result);
				} else if (!state->nextCalled) {
					state->delivered = true;
					step(held, index + 1, bytes, done);
				}
			});
		});
}

void Host::forward(std::shared_ptr<Held> held, std::string bytes, Done done) {
	const auto weak = base::make_weak(this);
	const auto difference = (held->method->name == "updates.getDifference")
		|| (held->method->name == "updates.getChannelDifference");
	const auto scope = SendingFromScript();
	_api->request(RawRequest(
		QByteArray(bytes.data(), int(bytes.size())))
	).toDC(
		held->shiftedDcId
	).afterDelay(
		held->msCanWait
	).afterRequest(
		held->afterRequestId
	).done([=](const RawResult &result) {
		auto reply = std::string(result.bytes.constData(), result.bytes.size());
		if (!difference || !weak) {
			done(std::move(reply));
			return;
		}
		intercept(std::move(reply), interceptors(), 0, done);
	}).fail([=](const MTP::Error &error) {
		done(EncodeRpcError(error.code(), error.type().toStdString()));
	}).send();
}

void Host::intercept(
		std::string bytes,
		std::vector<QString> scripts,
		int index,
		Done done) {
	const auto instance = (index < int(scripts.size()))
		? instanceOf(scripts[index])
		: nullptr;
	if (index >= int(scripts.size())) {
		done(std::move(bytes));
		return;
	} else if (!instance) {
		intercept(std::move(bytes), std::move(scripts), index + 1, done);
		return;
	}
	const auto weak = base::make_weak(this);
	instance->interceptUpdates(bytes, [=](std::optional<std::string> result) {
		crl::on_main(weak, [=] {
			intercept(result.value_or(bytes), scripts, index + 1, done);
		});
	});
}

std::vector<QString> Host::scriptsWithProfileRows() const {
	auto result = std::vector<QString>();
	for (const auto &[id, instance] : instances()) {
		if (!instance->profileRows().empty()) {
			result.push_back(id);
		}
	}
	return result;
}

Instance *Host::instanceFor(const QString &script) const {
	return instanceOf(script);
}

bool Host::running() const {
	return !_attached.empty()
		|| ranges::any_of(_entries, [](const Entry &entry) {
			return entry.instance != nullptr;
		});
}

void Host::dispatchMessage(FullMsgId id, const std::string &bytes) {
	for (const auto &[script, instance] : instances()) {
		if (instance->decorates()) {
			instance->decorate(id, bytes);
		}
	}
}

bool Host::interceptsLinks() const {
	return ranges::any_of(instances(), [](const auto &pair) {
		return pair.second->interceptsLinks();
	});
}

void Host::interceptLink(QString url, QVariant context) {
	auto scripts = std::vector<QString>();
	for (const auto &[id, instance] : instances()) {
		if (instance->interceptsLinks()) {
			scripts.push_back(id);
		}
	}
	runLinks(std::move(url), std::move(context), std::move(scripts), 0);
}

void Host::runLinks(
		QString url,
		QVariant context,
		std::vector<QString> scripts,
		int index) {
	if (index >= int(scripts.size())) {
		++ReopeningLinks;
		UrlClickHandler::Open(url, context);
		--ReopeningLinks;
		return;
	}
	const auto instance = instanceOf(scripts[index]);
	if (!instance || !instance->interceptsLinks()) {
		runLinks(std::move(url), std::move(context), std::move(scripts), index + 1);
		return;
	}
	const auto weak = base::make_weak(this);
	instance->interceptLink(url, [=](std::optional<QString> result) {
		crl::on_main(weak, [=] {
			if (result) {
				runLinks(*result, context, scripts, index + 1);
			}
		});
	});
}

bool Host::interceptsDrops() const {
	return ranges::any_of(instances(), [](const auto &pair) {
		return pair.second->interceptsDrops();
	});
}

bool Host::rewritesResults(std::string_view method) const {
	return ranges::any_of(instances(), [&](const auto &pair) {
		return !pair.second->middlewares(method).empty();
	});
}

void Host::interceptDrop(
		DropData data,
		std::shared_ptr<QMimeData> copy,
		Fn<void(not_null<const QMimeData*>)> replay) {
	auto scripts = std::make_shared<std::vector<QString>>();
	for (const auto &[id, instance] : instances()) {
		if (instance->interceptsDrops()) {
			scripts->push_back(id);
		}
	}
	const auto weak = base::make_weak(this);
	const auto step = std::make_shared<Fn<void(int)>>();
	*step = [=](int index) {
		if (index >= int(scripts->size())) {
			++ReplayingDrops;
			replay(copy.get());
			--ReplayingDrops;
			return;
		}
		const auto instance = instanceOf((*scripts)[index]);
		if (!instance || !instance->interceptsDrops()) {
			(*step)(index + 1);
			return;
		}
		instance->interceptDrop(data, [=](bool accept) {
			crl::on_main(weak, [=] {
				if (accept) {
					(*step)(index + 1);
				}
			});
		});
	};
	(*step)(0);
}

bool Host::interceptsNotifications() const {
	return ranges::any_of(instances(), [](const auto &pair) {
		return pair.second->interceptsNotifications();
	});
}

void Host::interceptNotification(NotificationData data) {
	auto scripts = std::vector<QString>();
	for (const auto &[id, instance] : instances()) {
		if (instance->interceptsNotifications()) {
			scripts.push_back(id);
		}
	}
	runNotifications(data, std::move(scripts), 0);
}

void Host::runNotifications(
		NotificationData data,
		std::vector<QString> scripts,
		int index) {
	if (index >= int(scripts.size())) {
		auto &owner = _session->data();
		const auto item = owner.message(data.peer, data.msg);
		if (!item) {
			return;
		}
		const auto sender = peerIsUser(data.from)
			? owner.userLoaded(peerToUser(data.from))
			: nullptr;
		++ReschedulingNotifications;
		Core::App().notifications().schedule({
			.item = item,
			.reactionOrVoteSender = sender,
			.type = Data::ItemNotificationType(data.kind),
		});
		--ReschedulingNotifications;
		return;
	}
	const auto instance = instanceOf(scripts[index]);
	if (!instance || !instance->interceptsNotifications()) {
		runNotifications(data, std::move(scripts), index + 1);
		return;
	}
	const auto weak = base::make_weak(this);
	instance->interceptNotification(data, [=](bool show) {
		crl::on_main(weak, [=] {
			if (show) {
				runNotifications(data, scripts, index + 1);
			}
		});
	});
}

void Host::feedDeleted(PeerId channel, const QVector<MTPint> &ids) {
	if (ids.isEmpty()) {
		return;
	}
	const auto count = MTP_int(ids.size());
	const auto update = peerIsChannel(channel)
		? MTP_updateDeleteChannelMessages(
			MTP_long(peerToChannel(channel).bare),
			MTP_vector<MTPint>(ids),
			MTP_int(0),
			count)
		: MTP_updateDeleteMessages(
			MTP_vector<MTPint>(ids),
			MTP_int(0),
			count);
	auto buffer = mtpBuffer();
	MTPUpdates(
		MTP_updateShort(update, MTP_int(base::unixtime::now()))
	).write(buffer);
	crl::on_main(this, [=, bytes = std::string(
			View(buffer.constData(), buffer.size()))] {
		feed(bytes);
	});
}

void Host::feed(std::string_view bytes) {
	for (const auto &[id, instance] : instances()) {
		if (instance->listens()) {
			instance->updates(bytes);
		}
	}
}

void Host::beforeResult(const MTP::Response &response) {
	if (!_listened.remove(response.requestId)) {
		return;
	}
	const auto bytes = View(response.reply.constData(), response.reply.size());
	if (LeadingId(bytes) != kRpcErrorId) {
		feed(bytes);
	}
}

bool Host::beforeUpdate(
		const MTP::Response &message,
		Fn<void(const MTP::Response&)> deliver) {
	if (Sending > 0) {
		return false;
	} else if (_updates.empty() && interceptors().empty()) {
		feed(View(message.reply.constData(), message.reply.size()));
		return false;
	}
	_updates.push_back({ .message = message, .deliver = std::move(deliver) });
	if (_updates.size() == 1) {
		processUpdates();
	}
	return true;
}

void Host::appendActions(
		not_null<Ui::PopupMenu*> menu,
		MenuKind kind,
		const ActionContext &context) {
	const auto index = (kind == MenuKind::Message)
		? 0
		: (kind == MenuKind::Chat)
		? 1
		: (kind == MenuKind::ChatRow)
		? 2
		: (kind == MenuKind::Profile)
		? 3
		: -1;
	if (index < 0) {
		return;
	}
	const auto weak = base::make_weak(this);
	for (const auto &[scriptId, instance] : instances()) {
		const auto script = scriptId;
		for (const auto &action : instance->actions(index)) {
			if (!instance->actionVisible(action.id, context)) {
				continue;
			}
			const auto id = action.id;
			const auto run = [=] {
				crl::on_main(weak, [=] {
					if (const auto strong = weak.get()) {
						if (const auto target = strong->instanceOf(script)) {
							target->runAction(id, context);
						}
					}
				});
			};
			const auto icon = action.icon;
			if (icon && icon->custom) {
				TagMenuAction(
					AddIconMenuAction(menu, action.text, run, icon->custom),
					action.key,
					icon->custom);
			} else {
				const auto builtin = icon ? icon->builtin : nullptr;
				TagMenuAction(
					menu->addAction(
						action.text,
						run,
						builtin ? builtin : &st::menuIconExperimental),
					action.key,
					builtin);
			}
		}
	}
}

std::vector<QString> Host::senders(const QString &kind) const {
	auto result = std::vector<QString>();
	for (const auto &[id, instance] : instances()) {
		if (instance->interceptsSends(kind)) {
			result.push_back(id);
		}
	}
	return result;
}

bool Host::holds(not_null<PeerData*> peer, const QString &kind) const {
	if (Resending > 0 || Secret::IsSecretPeer(peer)) {
		return false;
	}
	return holding(peer->id) || !senders(kind).empty();
}

bool Host::holding(PeerId peerId) const {
	const auto i = _sends.find(peerId);
	return (i != end(_sends)) && !i->second.empty();
}

void Host::hold(PeerId peerId, std::shared_ptr<HeldSend> held) {
	auto &queue = _sends[peerId];
	queue.push_back(std::move(held));
	if (queue.size() == 1) {
		crl::on_main(this, [=] {
			processSend(peerId);
		});
	}
}

bool Host::interceptSendMessage(
		const Api::MessageToSend &message,
		std::optional<MsgId> localMessageId) {
	const auto peer = message.action.history->peer;
	if (!holds(peer, u"text"_q)) {
		return false;
	}
	const auto original = std::make_shared<Api::MessageToSend>(message);
	const auto session = _session;
	const auto replyTo = ReplyInChat(message.action, peer->id);
	hold(peer->id, std::make_shared<HeldSend>(HeldSend{
		.data = SendData{
			.kind = u"text"_q,
			.text = message.textWithTags,
			.peer = peer,
			.replyTo = replyTo,
			.scheduled = message.action.options.scheduled,
			.silent = ShouldSendSilent(peer, message.action.options),
			.silentOption = message.action.options.silent,
			.silentForced = ForcedSilent(peer, message.action.options),
		},
		.initialReplyTo = replyTo,
		.replay = [=](const SendData &data) {
			auto copy = Api::MessageToSend(*original);
			copy.textWithTags = data.text;
			ApplySend(copy.action, data, replyTo);
			session->api().sendMessage(std::move(copy), localMessageId);
		},
	}));
	return true;
}

bool Host::interceptSendFiles(
		Ui::PreparedList &list,
		SendMediaType type,
		const std::shared_ptr<SendingAlbum> &album,
		const Api::SendAction &action) {
	const auto peer = action.history->peer;
	if (list.files.empty() || !holds(peer, u"files"_q)) {
		return false;
	}
	const auto captioned = ranges::find_if(list.files, [](const auto &file) {
		return !file.caption.text.isEmpty();
	});
	const auto index = (captioned != end(list.files))
		? int(captioned - begin(list.files))
		: 0;
	auto files = std::vector<SendFileInfo>();
	for (const auto &file : list.files) {
		using Type = Ui::PreparedFile::Type;
		files.push_back({
			.name = file.displayName.isEmpty()
				? QFileInfo(file.path).fileName()
				: file.displayName,
			.size = file.size,
			.type = (file.type == Type::Photo)
				? u"photo"_q
				: (file.type == Type::Video)
				? u"video"_q
				: (file.type == Type::Music)
				? u"music"_q
				: u"file"_q,
		});
	}
	const auto replyTo = ReplyInChat(action, peer->id);
	const auto stored = std::make_shared<Ui::PreparedList>(std::move(list));
	const auto session = _session;
	hold(peer->id, std::make_shared<HeldSend>(HeldSend{
		.data = SendData{
			.kind = u"files"_q,
			.text = stored->files[index].caption,
			.peer = peer,
			.replyTo = replyTo,
			.scheduled = action.options.scheduled,
			.silent = ShouldSendSilent(peer, action.options),
			.silentOption = action.options.silent,
			.silentForced = ForcedSilent(peer, action.options),
			.files = std::move(files),
		},
		.initialReplyTo = replyTo,
		.replay = [=](const SendData &data) {
			stored->files[index].caption = data.text;
			auto copy = action;
			ApplySend(copy, data, replyTo);
			session->api().sendFiles(std::move(*stored), type, album, copy);
		},
	}));
	return true;
}

bool Host::interceptSendExisting(
		const Api::MessageToSend &message,
		DocumentData *document,
		PhotoData *photo,
		std::optional<MsgId> localMessageId) {
	const auto peer = message.action.history->peer;
	const auto kind = document ? u"document"_q : u"photo"_q;
	if (!holds(peer, kind)) {
		return false;
	}
	const auto original = std::make_shared<Api::MessageToSend>(message);
	const auto replyTo = ReplyInChat(message.action, peer->id);
	hold(peer->id, std::make_shared<HeldSend>(HeldSend{
		.data = SendData{
			.kind = kind,
			.text = message.textWithTags,
			.peer = peer,
			.replyTo = replyTo,
			.scheduled = message.action.options.scheduled,
			.silent = ShouldSendSilent(peer, message.action.options),
			.silentOption = message.action.options.silent,
			.silentForced = ForcedSilent(peer, message.action.options),
			.document = document,
			.photo = photo,
		},
		.initialReplyTo = replyTo,
		.replay = [=](const SendData &data) {
			auto copy = Api::MessageToSend(*original);
			copy.textWithTags = data.text;
			ApplySend(copy.action, data, replyTo);
			if (document) {
				Api::SendExistingDocument(
					std::move(copy),
					not_null(document),
					localMessageId);
			} else {
				Api::SendExistingPhoto(
					std::move(copy),
					not_null(photo),
					localMessageId);
			}
		},
	}));
	return true;
}

bool Host::interceptSendInline(
		not_null<UserData*> bot,
		const std::shared_ptr<InlineBots::Result> &result,
		const Api::SendAction &action,
		std::optional<MsgId> localMessageId,
		const Fn<void(bool)> &done) {
	const auto peer = action.history->peer;
	if (!result || !holds(peer, u"inline"_q)) {
		return false;
	}
	const auto replyTo = ReplyInChat(action, peer->id);
	const auto session = _session;
	hold(peer->id, std::make_shared<HeldSend>(HeldSend{
		.data = SendData{
			.kind = u"inline"_q,
			.peer = peer,
			.replyTo = replyTo,
			.scheduled = action.options.scheduled,
			.silent = ShouldSendSilent(peer, action.options),
			.silentOption = action.options.silent,
			.silentForced = ForcedSilent(peer, action.options),
			.document = result->document(),
			.inlineResult = InlineSendInfo{
				.bot = bot->id,
				.queryId = result->getQueryId(),
				.id = result->getId(),
				.title = result->getLayoutTitle(),
				.description = result->getLayoutDescription(),
			},
		},
		.initialReplyTo = replyTo,
		.replay = [=](const SendData &data) {
			auto copy = action;
			ApplySend(copy, data, replyTo);
			session->api().sendInlineResult(
				bot,
				result,
				copy,
				localMessageId,
				done);
		},
		.dropped = [=] {
			if (done) {
				done(false);
			}
		},
	}));
	return true;
}

bool Host::interceptForward(
		Data::ResolvedForwardDraft &draft,
		const Api::SendAction &action,
		FnMut<void()> &done,
		const Fn<void(const MessageIdsList&)> &sent) {
	const auto peer = action.history->peer;
	if (draft.items.empty() || !holds(peer, u"forward"_q)) {
		return false;
	}
	auto ids = std::vector<FullMsgId>();
	for (const auto &item : draft.items) {
		ids.push_back(item->fullId());
	}
	const auto options = draft.options;
	const auto callback = std::make_shared<FnMut<void()>>(std::move(done));
	const auto session = _session;
	draft.items.clear();
	hold(peer->id, std::make_shared<HeldSend>(HeldSend{
		.data = SendData{
			.kind = u"forward"_q,
			.peer = peer,
			.scheduled = action.options.scheduled,
			.silent = ShouldSendSilent(peer, action.options),
			.silentOption = action.options.silent,
			.silentForced = ForcedSilent(peer, action.options),
			.forwards = ids,
		},
		.replay = [=](const SendData &data) {
			auto items = HistoryItemsList();
			for (const auto &id : ids) {
				if (const auto item = session->data().message(id)) {
					items.push_back(item);
				}
			}
			if (items.empty()) {
				return;
			}
			auto copy = action;
			ApplySend(copy, data, 0);
			session->api().forwardMessages(
				Data::ResolvedForwardDraft{
					.items = std::move(items),
					.options = options,
				},
				copy,
				std::move(*callback),
				sent);
		},
	}));
	return true;
}

bool Host::interceptSendRich(
		not_null<HistoryItem*> item,
		const MTPInputRichMessage &richMessage,
		const Api::SendAction &action) {
	const auto peer = action.history->peer;
	if (!holds(peer, u"rich"_q)) {
		return false;
	}
	auto rich = mtpBuffer();
	richMessage.write(rich);
	const auto &summary = item->originalText();
	const auto replyTo = ReplyInChat(action, peer->id);
	const auto id = item->fullId();
	const auto session = _session;
	hold(peer->id, std::make_shared<HeldSend>(HeldSend{
		.data = SendData{
			.kind = u"rich"_q,
			.text = TextWithTags{
				summary.text,
				TextUtilities::ConvertEntitiesToTextTags(summary.entities),
			},
			.peer = peer,
			.replyTo = replyTo,
			.scheduled = action.options.scheduled,
			.silent = ShouldSendSilent(peer, action.options),
			.silentOption = action.options.silent,
			.silentForced = ForcedSilent(peer, action.options),
			.rich = std::move(rich),
		},
		.initialReplyTo = replyTo,
		.replay = [=](const SendData &data) {
			const auto item = session->data().message(id);
			if (!item) {
				return;
			}
			auto copy = action;
			ApplySend(copy, data, replyTo);
			if (data.scheduled == action.options.scheduled
				&& data.replyTo == replyTo) {
				session->api().sendRichMessage(item, richMessage, copy);
				return;
			}
			const auto full = item->fullRichPage();
			const auto page = full ? full : item->richPage();
			item->destroy();
			if (page) {
				session->api().sendRichMessage(
					page,
					summary,
					richMessage,
					copy);
			}
		},
		.dropped = [=] {
			if (const auto item = session->data().message(id)) {
				item->destroy();
			}
		},
	}));
	return true;
}

void Host::processSend(PeerId peerId) {
	const auto i = _sends.find(peerId);
	if (i == end(_sends) || i->second.empty()) {
		return;
	}
	const auto held = i->second.front();
	const auto weak = base::make_weak(this);
	runSend(held, senders(held->data.kind), 0, [=](bool send) {
		crl::on_main(weak, [=] {
			const auto j = _sends.find(peerId);
			if (j == end(_sends)
				|| j->second.empty()
				|| j->second.front() != held) {
				return;
			}
			j->second.pop_front();
			if (send) {
				++Resending;
				held->replay(held->data);
				--Resending;
			} else if (held->dropped) {
				held->dropped();
			}
			if (j->second.empty()) {
				_sends.erase(j);
			} else {
				processSend(peerId);
			}
		});
	});
}

void Host::runSend(
		std::shared_ptr<HeldSend> held,
		std::vector<QString> scripts,
		int index,
		Fn<void(bool)> done) {
	if (index >= int(scripts.size())) {
		done(true);
		return;
	}
	const auto instance = instanceOf(scripts[index]);
	if (!instance) {
		runSend(std::move(held), std::move(scripts), index + 1, done);
		return;
	}
	const auto weak = base::make_weak(this);
	instance->interceptSend(held->data, [=](
			std::optional<SendData> result) {
		crl::on_main(weak, [=] {
			if (!result) {
				done(false);
				return;
			}
			held->data = *result;
			runSend(held, scripts, index + 1, done);
		});
	});
}

void Host::processUpdates() {
	const auto &front = _updates.front();
	const auto bytes = std::string(
		View(front.message.reply.constData(), front.message.reply.size()));
	intercept(bytes, interceptors(), 0, [=](std::string result) {
		if (_updates.empty()) {
			return;
		}
		feed(result);
		auto queued = std::move(_updates.front());
		_updates.pop_front();
		if (result != bytes) {
			queued.message.reply = ToBuffer(result);
		}
		queued.deliver(queued.message);
		if (!_updates.empty()) {
			processUpdates();
		}
	});
}

struct AppScripts {
	std::unique_ptr<Host> host;
	std::shared_ptr<Updates> updates;
};

[[nodiscard]] AppScripts &AppScriptsState() {
	static auto result = AppScripts();
	return result;
}

[[nodiscard]] Host *HostFor(
		not_null<Main::Session*> session,
		const QString &id) {
	if (const auto app = Host::App(); app && app->has(id)) {
		return app;
	}
	return Host::Find(session);
}

} // namespace

void AppendScriptActions(
		not_null<Ui::PopupMenu*> menu,
		MenuKind kind,
		not_null<PeerData*> peer,
		MsgId messageId,
		const QString &text,
		MsgId topicId,
		PeerId sublistPeerId) {
	if (const auto host = Host::Find(&peer->session())) {
		host->appendActions(menu, kind, {
			.peer = peer,
			.messageId = messageId,
			.text = text,
			.topicId = topicId,
			.sublistPeerId = sublistPeerId,
		});
	}
}

std::vector<ScriptCommandRow> ScriptCommands(not_null<PeerData*> peer) {
	const auto host = Host::Find(&peer->session());
	return host ? host->commands(peer) : std::vector<ScriptCommandRow>();
}

[[nodiscard]] Fn<void(TextWithTags)> FieldSetter(
		not_null<Ui::InputField*> field) {
	const auto weak = QPointer<Ui::InputField>(field.get());
	return [=](TextWithTags text) {
		if (const auto strong = weak.data()) {
			const auto size = int(text.text.size());
			strong->setTextWithTags(std::move(text));
			strong->setCursorPosition(size);
			strong->setFocus();
		}
	};
}

[[nodiscard]] Data::Thread *FieldThread(
		not_null<PeerData*> peer,
		not_null<Ui::InputField*> field) {
	const auto thread = ComposeThreadOf(field);
	return (thread && thread->peer() == peer) ? thread : nullptr;
}

bool RunTypedCommand(
		not_null<PeerData*> peer,
		not_null<Ui::InputField*> field) {
	static const auto expression = QRegularExpression(
		u"^/([A-Za-z0-9_]{1,32})(?:\\s+(.*))?$"_q,
		QRegularExpression::DotMatchesEverythingOption);
	const auto host = Host::Find(&peer->session());
	if (!host) {
		return false;
	}
	const auto full = field->getTextWithTags().text.trimmed();
	const auto match = expression.match(full);
	if (!match.hasMatch()) {
		return false;
	}
	const auto name = match.captured(1).toLower();
	const auto known = ranges::any_of(host->commands(peer), [&](
			const ScriptCommandRow &row) {
		return row.name == name;
	});
	if (!known) {
		return false;
	}
	const auto thread = FieldThread(peer, field);
	field->clear();
	return host->runCommand(
		peer,
		thread,
		name,
		match.captured(2).trimmed(),
		full,
		FieldSetter(field));
}

bool ChooseScriptCommand(
		not_null<PeerData*> peer,
		not_null<Ui::InputField*> field,
		const QString &command) {
	const auto host = Host::Find(&peer->session());
	if (!host || !command.startsWith('/')) {
		return false;
	}
	const auto name = command.mid(1).toLower();
	const auto rows = host->commands(peer);
	const auto i = ranges::find(rows, name, &ScriptCommandRow::name);
	if (i == end(rows)) {
		return false;
	} else if (!i->args.isEmpty()) {
		field->insertTag(command);
		return true;
	}
	field->setTextWithTags(
		field->getTextWithTagsPart(field->textCursor().position()));
	return host->runCommand(
		peer,
		FieldThread(peer, field),
		name,
		QString(),
		command,
		FieldSetter(field));
}

bool ScriptsHoldSend(not_null<Main::Session*> session, PeerId peerId) {
	const auto host = Host::Find(session);
	return host && host->holding(peerId);
}

bool InterceptSendMessage(
		not_null<Main::Session*> session,
		const Api::MessageToSend &message,
		std::optional<MsgId> localMessageId) {
	const auto host = Host::Find(session);
	return host && host->interceptSendMessage(message, localMessageId);
}

bool InterceptSendFiles(
		not_null<Main::Session*> session,
		Ui::PreparedList &list,
		SendMediaType type,
		const std::shared_ptr<SendingAlbum> &album,
		const Api::SendAction &action) {
	const auto host = Host::Find(session);
	return host && host->interceptSendFiles(list, type, album, action);
}

bool InterceptSendExisting(
		const Api::MessageToSend &message,
		DocumentData *document,
		PhotoData *photo,
		std::optional<MsgId> localMessageId) {
	const auto host = Host::Find(&message.action.history->session());
	return host
		&& host->interceptSendExisting(
			message,
			document,
			photo,
			localMessageId);
}

bool InterceptSendInline(
		not_null<Main::Session*> session,
		not_null<UserData*> bot,
		const std::shared_ptr<InlineBots::Result> &result,
		const Api::SendAction &action,
		std::optional<MsgId> localMessageId,
		const Fn<void(bool)> &done) {
	const auto host = Host::Find(session);
	return host
		&& host->interceptSendInline(
			bot,
			result,
			action,
			localMessageId,
			done);
}

bool InterceptForward(
		not_null<Main::Session*> session,
		Data::ResolvedForwardDraft &draft,
		const Api::SendAction &action,
		FnMut<void()> &done,
		const Fn<void(const MessageIdsList&)> &sent) {
	const auto host = Host::Find(session);
	return host && host->interceptForward(draft, action, done, sent);
}

bool InterceptSendRich(
		not_null<HistoryItem*> item,
		const MTPInputRichMessage &richMessage,
		const Api::SendAction &action) {
	const auto host = Host::Find(&item->history()->session());
	return host && host->interceptSendRich(item, richMessage, action);
}

SendingFromScript::SendingFromScript() {
	++Sending;
}

SendingFromScript::~SendingFromScript() {
	--Sending;
}

bool BeforeSend(
		not_null<MTP::Instance*> instance,
		mtpRequestId requestId,
		const mtpPrime *body,
		int size,
		MTP::ShiftedDcId shiftedDcId,
		mtpRequestId afterRequestId,
		crl::time msCanWait,
		Fn<void(mtpBuffer)> deliver) {
	if (const auto host = Host::Find(instance)) {
		return host->beforeSend(
			requestId,
			body,
			size,
			shiftedDcId,
			afterRequestId,
			msCanWait,
			std::move(deliver));
	}
	return false;
}

bool Held(not_null<MTP::Instance*> instance, mtpRequestId requestId) {
	const auto host = Host::Find(instance);
	return host && host->held(requestId);
}

void BeforeResult(
		not_null<MTP::Instance*> instance,
		const MTP::Response &response) {
	if (const auto host = Host::Find(instance)) {
		host->beforeResult(response);
	}
}

bool BeforeUpdate(
		not_null<MTP::Instance*> instance,
		const MTP::Response &message,
		Fn<void(const MTP::Response&)> deliver) {
	const auto host = Host::Find(instance);
	return host && host->beforeUpdate(message, std::move(deliver));
}

bool RewritesResults(
		not_null<Main::Session*> session,
		std::string_view method) {
	const auto host = Host::Find(session);
	return host && host->rewritesResults(method);
}

bool InterceptDrop(
		not_null<PeerData*> peer,
		not_null<const QMimeData*> data,
		Fn<void(not_null<const QMimeData*>)> replay) {
	if (ReplayingDrops > 0 || Secret::IsSecretPeer(peer)) {
		return false;
	}
	const auto host = Host::Find(&peer->session());
	if (!host || !host->interceptsDrops()) {
		return false;
	}
	auto copy = std::make_shared<QMimeData>();
	for (const auto &format : data->formats()) {
		copy->setData(format, data->data(format));
	}
	if (data->hasUrls()) {
		copy->setUrls(data->urls());
	}
	if (data->hasImage()) {
		copy->setImageData(data->imageData());
	}
	if (data->hasText()) {
		copy->setText(data->text());
	}
	auto info = DropData{
		.peer = peer->id,
		.text = data->hasText() ? data->text() : QString(),
		.image = data->hasImage(),
	};
	for (const auto &url : data->urls()) {
		if (url.isLocalFile()) {
			const auto path = url.toLocalFile();
			info.files.push_back({
				.name = QFileInfo(path).fileName(),
				.path = path,
				.size = QFileInfo(path).size(),
			});
		} else {
			info.urls.push_back(url.toString());
		}
	}
	host->interceptDrop(std::move(info), std::move(copy), std::move(replay));
	return true;
}

bool InterceptLink(const QString &url, const QVariant &context) {
	if (ReopeningLinks > 0) {
		return false;
	}
	auto session = (Main::Session*)nullptr;
	if (const auto window = context.value<ClickHandlerContext>().sessionWindow.get()) {
		session = &window->session();
	} else if (const auto active = Core::App().activeWindow()) {
		if (const auto controller = active->sessionController()) {
			session = &controller->session();
		}
	}
	const auto host = session ? Host::Find(session) : nullptr;
	if (!host || !host->interceptsLinks()) {
		return false;
	}
	host->interceptLink(url, context);
	return true;
}

bool InterceptNotification(const Data::ItemNotification &notification) {
	if (ReschedulingNotifications > 0) {
		return false;
	}
	const auto item = notification.item;
	const auto host = Host::Find(&item->history()->session());
	if (!host || !host->interceptsNotifications()) {
		return false;
	}
	const auto sender = notification.reactionOrVoteSender;
	host->interceptNotification({
		.peer = item->history()->peer->id,
		.msg = item->id,
		.from = sender ? sender->id : PeerId(),
		.kind = int(notification.type),
	});
	return true;
}

bool CapturesMessages(not_null<Main::Session*> session) {
	const auto host = Host::Find(session);
	return host && host->running();
}

void DispatchMessage(
		not_null<Main::Session*> session,
		FullMsgId id,
		const std::string &bytes) {
	if (const auto host = Host::Find(session)) {
		host->dispatchMessage(id, bytes);
	}
}

void FeedDeleted(
		not_null<Main::Session*> session,
		PeerId channel,
		const QVector<MTPint> &ids) {
	if (const auto host = Host::Find(session)) {
		host->feedDeleted(channel, ids);
	}
}

void AddProfileRows(
		not_null<PeerData*> peer,
		Fn<void(
			QString label,
			rpl::producer<TextWithEntities> value,
			Fn<void()> click)> add) {
	const auto host = Host::Find(&peer->session());
	if (!host) {
		return;
	}
	for (const auto &script : host->scriptsWithProfileRows()) {
		const auto instance = host->instanceFor(script);
		if (!instance) {
			continue;
		}
		const auto weak = base::make_weak(instance);
		for (const auto &row : instance->profileRows()) {
			const auto id = row.id;
			const auto clickable = row.clickable;
			auto value = rpl::producer<TextWithEntities>([=](
					auto consumer) {
				if (const auto strong = weak.get()) {
					strong->profileRowValue(id, peer, [=](
							std::optional<QString> text) {
						consumer.put_next(!text
							? TextWithEntities()
							: clickable
							? Ui::Text::Link(*text, u"internal:script-row"_q)
							: TextWithEntities{ *text });
					});
				}
				return rpl::lifetime();
			});
			auto click = row.clickable
				? Fn<void()>([=] {
					if (const auto strong = weak.get()) {
						strong->profileRowClick(id, peer);
					}
				})
				: Fn<void()>();
			add(row.label, std::move(value), std::move(click));
		}
	}
}

void ScriptNotice(
		not_null<Main::Session*> session,
		const QString &script,
		NoticeTone tone,
		TextWithEntities text,
		std::vector<NoticeButton> buttons) {
	if (!::Tele::NoticesScripts()
		|| (script.isEmpty() && text.text.trimmed().isEmpty())) {
		return;
	}
	::Tele::Notify(session, ::Tele::Notice{
		.kind = ::Tele::NoticeKind::Script,
		.tone = tone,
		.title = script,
		.text = std::move(text),
		.buttons = std::move(buttons),
	});
}

void RevokeScriptGrant(
		not_null<Main::Session*> session,
		const QString &id,
		const QString &grant) {
	if (const auto host = HostFor(session, id)) {
		host->revoke(id, grant);
	}
}

ScriptStorageUsage ScriptStorageInfo(
		not_null<Main::Session*> session,
		const QString &id) {
	const auto host = HostFor(session, id);
	return host ? host->storageUsage(id) : ScriptStorageUsage();
}

void ClearScriptStorage(
		not_null<Main::Session*> session,
		const QString &id) {
	if (const auto host = HostFor(session, id)) {
		host->clearStorage(id);
	}
}

HookTimings ScriptTimingInfo(
		not_null<Main::Session*> session,
		const QString &id) {
	const auto host = HostFor(session, id);
	const auto instance = host ? host->instanceFor(id) : nullptr;
	return instance ? instance->timings() : HookTimings();
}

QString ScriptInstallTarget(const QString &fileName) {
	const auto name = QFileInfo(fileName).fileName();
	const auto lower = name.toLower();
	if (name.isEmpty()
		|| name.startsWith('.')
		|| !(lower.endsWith(u".ts"_q) || lower.endsWith(u".js"_q))) {
		return QString();
	}
	return QDir(ScriptsFolder()).absoluteFilePath(name);
}

QString InstallScript(const QString &fileName, const QByteArray &content) {
	const auto target = ScriptInstallTarget(fileName);
	if (target.isEmpty()) {
		return Lower(u"A script is a .ts or .js file."_q);
	}
	PrepareScriptsFolder();
	auto file = QFile(target);
	if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)
		|| file.write(content) != content.size()) {
		return Lower(u"Can't write %1."_q).arg(
			QDir::toNativeSeparators(target));
	}
	return QString();
}

QString UpdateScript(const QString &id, const QByteArray &content) {
	const auto target = ScriptInstallTarget(id);
	if (target.isEmpty() || !QFileInfo(target).isFile()) {
		return Lower(u"This script is already gone."_q);
	}
	QFile::moveToTrash(target);
	auto file = QFile(target);
	if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)
		|| file.write(content) != content.size()) {
		return Lower(u"Can't write %1."_q).arg(
			QDir::toNativeSeparators(target));
	}
	return QString();
}

ScriptPeek PeekScriptContent(const QByteArray &content) {
	auto peeked = PeekText(content);
	return {
		.name = std::move(peeked.name),
		.version = std::move(peeked.meta.version),
		.grants = std::move(peeked.grants),
		.tele = peeked.meta.tele,
		.app = peeked.meta.app,
	};
}

bool NewerScriptVersion(const QString &current, const QString &candidate) {
	if (candidate.trimmed().isEmpty()) {
		return false;
	}
	const auto was = ParseVersion(current);
	const auto now = ParseVersion(candidate);
	return (was && now)
		? (CompareVersions(*was, *now) < 0)
		: (candidate.trimmed() != current.trimmed());
}

bool AllowedScriptLink(const QUrl &url) {
	const auto scheme = url.scheme().toLower();
	const auto host = url.host().toLower();
	if (!url.isValid() || host.isEmpty()) {
		return false;
	}
	return (scheme == u"https"_q)
		|| ((scheme == u"http"_q)
			&& (host == u"localhost"_q || host == u"127.0.0.1"_q));
}

void DownloadScript(
		const QUrl &url,
		const QString &etag,
		qint64 limit,
		Fn<void(ScriptDownload)> done) {
	if (const auto updates = UpdatesInstance().lock()) {
		Fetch(updates->network(), url, etag, limit, std::move(done));
	} else {
		done({ .error = Lower(u"Scripts aren't available."_q) });
	}
}

QString ScriptSource(const QString &id) {
	const auto &sources = Folder().sources;
	const auto i = sources.find(id);
	return (i != end(sources)) ? i->second.url : QString();
}

void SetScriptSource(
		const QString &id,
		const QString &url,
		const QString &etag,
		const QString &version) {
	auto &settings = Folder();
	const auto i = settings.sources.find(id);
	if (url.isEmpty()) {
		if (i == end(settings.sources)) {
			return;
		}
		settings.sources.erase(i);
	} else if (id.isEmpty() || id.size() > kMaxIdLength) {
		return;
	} else {
		settings.sources[id] = SourceSetting{
			.url = url,
			.etag = etag,
			.latest = version,
		};
	}
	WriteSettings();
	settings.sourcesChanged.fire({});
}

void CheckScriptUpdates(const QString &id, Fn<void(QString)> done) {
	if (const auto updates = UpdatesInstance().lock()) {
		updates->check(id, std::move(done));
	} else if (done) {
		done(Lower(u"Scripts aren't available."_q));
	}
}

QString RemoveScript(not_null<Main::Session*> session, const QString &id) {
	const auto host = HostFor(session, id);
	return host
		? host->remove(id)
		: Lower(u"Scripts aren't available."_q);
}

std::optional<ScriptPageView> ScriptSettingsView(
		not_null<Main::Session*> session,
		const QString &id) {
	const auto host = HostFor(session, id);
	return host ? host->settingsView(id) : std::nullopt;
}

void SetupScripts(not_null<Main::Session*> session) {
	session->lifetime().make_state<Host>(session);
	session->lifetime().make_state<std::shared_ptr<Updates>>(
		AcquireUpdates());
}

void StartAppScripts(rpl::lifetime &lifetime) {
	StartScriptsPause(lifetime);
	if constexpr (::Platform::IsMobile()) {
		Lang::Updated() | rpl::on_next(Host::RefreshShortcut, lifetime);
	}
	auto &domain = Core::App().domain();
	domain.activeValue(
	) | rpl::to_empty | rpl::filter([&domain] {
		return domain.started() && !AppScriptsState().host;
	}) | rpl::take(1) | rpl::on_next([] {
		auto &state = AppScriptsState();
		state.updates = AcquireUpdates();
		state.host = std::make_unique<Host>(nullptr);
	}, lifetime);
}

void FinishAppScripts() {
	auto &state = AppScriptsState();
	state.host = nullptr;
	state.updates = nullptr;
	FinishScriptGuard();
}

void TurnOffAllScripts() {
	LOG(("Scripts: turning all of them off from the home screen."));
	AllTurnedOff = true;
	if (Core::IsAppLaunched()) {
		crl::on_main(&Core::App(), [] { Host::TurnOffAll(); });
	}
}

std::unique_ptr<Instance> AttachAppScript(
		not_null<Main::Session*> session,
		not_null<Instance*> app,
		Fn<void()> gone) {
	const auto host = Host::Find(session);
	return host ? host->attach(app, std::move(gone)) : nullptr;
}

rpl::producer<> ScriptAccountsChanges() {
	return rpl::merge(
		AccountsChanged().events(),
		Core::App().domain().activeSessionChanges() | rpl::to_empty);
}

QString DefaultScriptsFolder() {
	return WithSlash(cWorkingDir() + u"scripts"_q);
}

QString ScriptsFolder() {
	const auto &value = Folder().value;
	return (value.isEmpty() || ::Platform::IsMobile())
		? DefaultScriptsFolder()
		: WithSlash(value);
}

void SetScriptsFolder(const QString &path) {
	const auto clean = (path.isEmpty()
		|| WithSlash(path) == DefaultScriptsFolder())
		? QString()
		: WithSlash(path);
	auto &folder = Folder();
	if (folder.value == clean) {
		return;
	}
	folder.value = clean;
	WriteSettings();
	Host::RefreshAll();
}

void PrepareScriptsFolder() {
	QDir().mkpath(ScriptsFolder());
	WriteTypings(ScriptsFolder());
}

std::vector<ScriptState> Scripts(not_null<Main::Session*> session) {
	const auto host = Host::Find(session);
	if (!host) {
		return {};
	}
	auto result = host->scripts();
	if (const auto app = Host::App()) {
		const auto before = [](const ScriptState &a, const ScriptState &b) {
			return a.id.compare(b.id, Qt::CaseInsensitive) < 0;
		};
		auto scripts = app->scripts();
		const auto middle = result.size();
		result.insert(
			end(result),
			std::make_move_iterator(begin(scripts)),
			std::make_move_iterator(end(scripts)));
		std::inplace_merge(
			begin(result),
			begin(result) + middle,
			end(result),
			before);
	}
	return result;
}

void SetScriptEnabled(
		not_null<Main::Session*> session,
		const QString &id,
		bool enabled) {
	if (const auto host = HostFor(session, id)) {
		host->setEnabled(id, enabled);
	}
}

std::vector<ScriptLogLine> ScriptLog(
		not_null<Main::Session*> session,
		const QString &id) {
	if (const auto host = HostFor(session, id)) {
		return host->log(id);
	}
	return {};
}

rpl::producer<ScriptLogged> ScriptLogChanges(
		not_null<Main::Session*> session) {
	const auto host = Host::Find(session);
	if (!host) {
		return rpl::never<ScriptLogged>();
	} else if (const auto app = Host::App()) {
		return rpl::merge(host->logChanges(), app->logChanges());
	}
	return host->logChanges();
}

int EmitScriptEvent(
		not_null<Main::Session*> session,
		const QString &from,
		const QString &fromName,
		const QString &event,
		const QByteArray &payload,
		const QString &target) {
	const auto host = Host::Find(session);
	return host ? host->emit(from, fromName, event, payload, target) : 0;
}

void ClearScriptLog(not_null<Main::Session*> session, const QString &id) {
	if (const auto host = HostFor(session, id)) {
		host->clearLog(id);
	}
}

void RescanScripts(not_null<Main::Session*> session) {
	if (const auto host = Host::Find(session)) {
		host->rescan();
	}
	if (const auto app = Host::App()) {
		app->rescan();
	}
}

void ScriptFilesChanged() {
	if constexpr (::Platform::IsMobile()) {
		crl::on_main([] {
			Folder().changes.fire({});
		});
	}
}

void ReloadScript(not_null<Main::Session*> session, const QString &id) {
	if (const auto host = HostFor(session, id)) {
		host->reload(id);
	}
}

void EvaluateInScript(
		not_null<Main::Session*> session,
		const QString &target,
		const QString &code,
		Fn<void(bool, QString, QByteArray)> done) {
	const auto host = target.isEmpty()
		? Host::Find(session)
		: HostFor(session, target);
	if (host) {
		host->evaluate(target, code, std::move(done));
	} else {
		done(false, Lower(u"Scripts aren't available."_q), {});
	}
}

void WhenScriptStarted(
		not_null<Main::Session*> session,
		const QString &id,
		Fn<void()> done) {
	if (const auto host = HostFor(session, id)) {
		host->whenStarted(id, std::move(done));
	}
}

void ApproveScript(not_null<Main::Session*> session, const QString &id) {
	if (const auto host = HostFor(session, id)) {
		host->approve(id);
	}
}

rpl::producer<> ScriptsChanged(not_null<Main::Session*> session) {
	if (const auto host = Host::Find(session)) {
		const auto app = Host::App();
		return rpl::merge(
			host->changes(),
			app ? app->changes() : rpl::producer<>(rpl::never<>()),
			Folder().sourcesChanged.events());
	}
	return rpl::never<>();
}

} // namespace Tele::Scripting
