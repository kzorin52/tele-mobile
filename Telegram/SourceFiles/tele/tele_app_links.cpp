#include "tele/tele_app_links.h"

#include "tele/tele_options.h"

#include <QtCore/QDir>
#include <QtCore/QFileInfo>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <QtCore/QProcess>
#include <QtCore/QUrlQuery>
#include <QtCore/QVersionNumber>
#include <QtGui/QDesktopServices>

#ifdef Q_OS_WIN
#include <windows.h>
#include <shellapi.h>
#include <shlwapi.h>
#elif defined Q_OS_MACOS
#include <CoreServices/CoreServices.h>
#elif !defined DESKTOP_APP_MOBILE
#include <gio/gio.h>
#endif

namespace Tele {
namespace {

[[nodiscard]] bool IsAlnum(QChar ch) {
	return (ch >= 'a' && ch <= 'z')
		|| (ch >= 'A' && ch <= 'Z')
		|| (ch >= '0' && ch <= '9');
}

[[nodiscard]] bool IsId(const QString &value) {
	return !value.isEmpty() && ranges::all_of(value, IsAlnum);
}

[[nodiscard]] bool IsNumber(const QString &value) {
	return !value.isEmpty() && ranges::all_of(value, [](QChar ch) {
		return (ch >= '0' && ch <= '9');
	});
}

[[nodiscard]] bool IsSlug(const QString &value) {
	return !value.isEmpty() && ranges::all_of(value, [](QChar ch) {
		return IsAlnum(ch) || (ch == '-') || (ch == '_');
	});
}

[[nodiscard]] bool IsSubdomainOf(const QString &host, const QString &domain) {
	return (host == domain) || host.endsWith('.' + domain);
}

[[nodiscard]] QUrl SpotifyUrl(QStringList parts) {
	static const auto kTypes = QStringList{
		u"track"_q,
		u"album"_q,
		u"playlist"_q,
		u"artist"_q,
		u"episode"_q,
		u"show"_q,
	};
	if (!parts.isEmpty() && parts.front().startsWith(u"intl-"_q)) {
		parts.pop_front();
	}
	if (parts.size() != 2
		|| !kTypes.contains(parts[0])
		|| !IsId(parts[1])) {
		return QUrl();
	}
	return QUrl(u"spotify:%1:%2"_q.arg(parts[0], parts[1]));
}

[[nodiscard]] QUrl SteamUrl(const QUrl &url) {
	return QUrl(u"steam://openurl/"_q
		+ QString::fromUtf8(url.toEncoded()));
}

[[nodiscard]] QUrl DiscordUrl(const QString &host, const QStringList &parts) {
	const auto make = [](const QStringList &path) {
		return QUrl(u"discord://discord.com/"_q + path.join('/'));
	};
	if (host == u"discord.gg"_q) {
		return (parts.size() == 1 && IsSlug(parts[0]))
			? make({ u"invite"_q, parts[0] })
			: QUrl();
	}
	if (parts.size() == 2
		&& parts[0] == u"invite"_q
		&& IsSlug(parts[1])) {
		return make(parts);
	}
	if (parts.size() < 2
		|| parts.size() > 4
		|| parts[0] != u"channels"_q
		|| (parts[1] != u"@me"_q && !IsNumber(parts[1]))) {
		return QUrl();
	}
	for (auto i = 2; i != parts.size(); ++i) {
		if (!IsNumber(parts[i])) {
			return QUrl();
		}
	}
	return make(parts);
}

[[nodiscard]] QUrl ZoomUrl(
		const QUrl &url,
		const QString &host,
		const QStringList &parts) {
	if (parts.size() != 2 || parts[0] != u"j"_q || !IsNumber(parts[1])) {
		return QUrl();
	}
	const auto password = QUrlQuery(url).queryItemValue(
		u"pwd"_q,
		QUrl::FullyEncoded);
	return QUrl(u"zoommtg://%1/join?action=join&confno=%2"_q.arg(
		host,
		parts[1]) + (password.isEmpty() ? QString() : u"&pwd="_q + password));
}

[[nodiscard]] QUrl SlackUrl(const QStringList &parts) {
	if (parts.size() < 2
		|| parts.size() > 3
		|| parts[0] != u"client"_q
		|| !IsId(parts[1])
		|| (parts.size() == 3 && !IsId(parts[2]))) {
		return QUrl();
	}
	return QUrl((parts.size() == 3)
		? u"slack://channel?team=%1&id=%2"_q.arg(parts[1], parts[2])
		: u"slack://open?team=%1"_q.arg(parts[1]));
}

[[nodiscard]] QUrl EpicUrl(const QString &host, QStringList parts) {
	const auto prefix = u"com.epicgames.launcher://store/"_q;
	if (host == u"store.epicgames.com"_q) {
		if (parts.size() > 2 && parts[0] != u"p"_q) {
			parts.pop_front();
		}
		return (parts.size() == 2 && parts[0] == u"p"_q && IsSlug(parts[1]))
			? QUrl(prefix + u"p/"_q + parts[1])
			: QUrl();
	}
	if (parts.isEmpty() || parts[0] != u"store"_q) {
		return QUrl();
	}
	parts.pop_front();
	if (parts.size() > 2 && parts[0] != u"product"_q) {
		parts.pop_front();
	}
	return (parts.size() >= 2 && parts[0] == u"product"_q && IsSlug(parts[1]))
		? QUrl(prefix + u"product/"_q + parts[1])
		: QUrl();
}

[[nodiscard]] QUrl WithScheme(QUrl url, const QString &scheme) {
	url.setScheme(scheme);
	return url;
}

[[nodiscard]] QUrl AppUrl(const QUrl &url) {
	const auto scheme = url.scheme().toLower();
	if (scheme != u"https"_q && scheme != u"http"_q) {
		return QUrl();
	}
	const auto host = url.host().toLower();
	const auto parts = url.path().split('/', Qt::SkipEmptyParts);
	if (host == u"open.spotify.com"_q) {
		return SpotifyUrl(parts);
	} else if (host == u"store.steampowered.com"_q
		|| host == u"steamcommunity.com"_q) {
		return SteamUrl(url);
	} else if (host == u"discord.gg"_q
		|| host == u"discord.com"_q
		|| host == u"www.discord.com"_q
		|| host == u"ptb.discord.com"_q
		|| host == u"canary.discord.com"_q
		|| host == u"discordapp.com"_q
		|| host == u"www.discordapp.com"_q) {
		return DiscordUrl(host, parts);
	} else if (IsSubdomainOf(host, u"zoom.us"_q)) {
		return ZoomUrl(url, host, parts);
	} else if (host == u"teams.microsoft.com"_q) {
		return (!parts.isEmpty() && parts[0] == u"l"_q)
			? WithScheme(url, u"msteams"_q)
			: QUrl();
	} else if (host == u"notion.so"_q
		|| host == u"www.notion.so"_q
		|| host == u"notion.com"_q
		|| host == u"www.notion.com"_q) {
		if (parts.isEmpty()) {
			return QUrl();
		}
		auto result = WithScheme(url, u"notion"_q);
		result.setHost(u"www.notion.so"_q);
		return result;
	} else if (host == u"app.slack.com"_q) {
		return SlackUrl(parts);
	} else if (host == u"store.epicgames.com"_q
		|| host == u"www.epicgames.com"_q) {
		return EpicUrl(host, parts);
	}
	return QUrl();
}

[[nodiscard]] const AppLinkService *ServiceFor(const QUrl &uri) {
	const auto scheme = uri.scheme().toLower();
	const auto &services = AppLinkServices();
	const auto i = ranges::find(services, scheme, &AppLinkService::scheme);
	return (i != end(services)) ? &*i : nullptr;
}

[[nodiscard]] QString Compact(const QJsonObject &object) {
	return object.isEmpty()
		? QString()
		: QString::fromUtf8(
			QJsonDocument(object).toJson(QJsonDocument::Compact));
}

void MigrateLegacy() {
	if (!TakeLegacyOpenLinksInApps() || !AppLinks().isEmpty()) {
		return;
	}
	auto object = QJsonObject();
	for (const auto &service : AppLinkServices()) {
		if (service.sites.empty()) {
			object.insert(service.id, u"official"_q);
		}
	}
	SetAppLinks(Compact(object));
}

[[nodiscard]] QJsonObject ReadChoices() {
	MigrateLegacy();
	const auto document = QJsonDocument::fromJson(AppLinks().toUtf8());
	return document.isObject() ? document.object() : QJsonObject();
}

[[nodiscard]] QString Fill(
		const QString &part,
		const QString &app,
		const QString &url,
		const QString &uri) {
	const auto values = std::array<std::pair<QString, QString>, 3>{ {
		{ u"{app}"_q, app },
		{ u"{url}"_q, url },
		{ u"{uri}"_q, uri },
	} };
	auto result = QString();
	auto i = 0;
	while (i < part.size()) {
		const auto rest = QStringView(part).mid(i);
		const auto j = ranges::find_if(values, [&](const auto &value) {
			return rest.startsWith(value.first);
		});
		if (j != end(values)) {
			result += j->second;
			i += j->first.size();
		} else {
			result += part[i++];
		}
	}
	return result;
}

#ifndef DESKTOP_APP_MOBILE
bool StartProcess(const QString &program, const QStringList &arguments) {
	const auto info = QFileInfo(program);
	return QProcess::startDetached(
		program,
		arguments,
		info.isAbsolute() ? info.absolutePath() : QString());
}

[[nodiscard]] bool LaunchCustom(
		const AppLinkChoice &choice,
		const QString &url,
		const QString &uri) {
	const auto command = choice.command.trimmed().isEmpty()
		? AppLinkDefaultCommand()
		: choice.command;
	auto parts = QProcess::splitCommand(command);
	if (parts.isEmpty()) {
		return false;
	}
	for (auto &part : parts) {
		part = Fill(part, choice.path, url, uri);
	}
	const auto program = parts.takeFirst();
	return !program.isEmpty() && StartProcess(program, parts);
}

#endif // !DESKTOP_APP_MOBILE

#ifdef Q_OS_WIN

struct Candidate {
	AppLinkHandler handler;
	QString program;
	QStringList arguments;
};

struct KnownApp {
	QString service;
	QString id;
	QString name;
	QString folder;
	QString directory;
	QString executable;
	QStringList arguments;
	bool squirrel = false;
};

[[nodiscard]] const std::vector<KnownApp> &KnownApps() {
	static const auto result = std::vector<KnownApp>{
		{
			.service = u"spotify"_q,
			.id = u"spotify"_q,
			.name = u"Spotify"_q,
			.folder = u"APPDATA"_q,
			.directory = u"Spotify"_q,
			.executable = u"Spotify.exe"_q,
			.arguments = { u"--protocol-uri=%1"_q },
		},
		{
			.service = u"discord"_q,
			.id = u"discord"_q,
			.name = u"Discord"_q,
			.folder = u"LOCALAPPDATA"_q,
			.directory = u"Discord"_q,
			.executable = u"Discord.exe"_q,
			.arguments = { u"--url"_q, u"--"_q, u"%1"_q },
			.squirrel = true,
		},
		{
			.service = u"discord"_q,
			.id = u"discord-ptb"_q,
			.name = u"Discord PTB"_q,
			.folder = u"LOCALAPPDATA"_q,
			.directory = u"DiscordPTB"_q,
			.executable = u"DiscordPTB.exe"_q,
			.arguments = { u"--url"_q, u"--"_q, u"%1"_q },
			.squirrel = true,
		},
		{
			.service = u"discord"_q,
			.id = u"discord-canary"_q,
			.name = u"Discord Canary"_q,
			.folder = u"LOCALAPPDATA"_q,
			.directory = u"DiscordCanary"_q,
			.executable = u"DiscordCanary.exe"_q,
			.arguments = { u"--url"_q, u"--"_q, u"%1"_q },
			.squirrel = true,
		},
	};
	return result;
}

[[nodiscard]] QString KnownProgram(const KnownApp &app) {
	const auto folder = qEnvironmentVariable(app.folder.toUtf8().constData());
	if (folder.isEmpty()) {
		return QString();
	}
	const auto root = QDir(folder).filePath(app.directory);
	if (!app.squirrel) {
		const auto path = QDir(root).filePath(app.executable);
		return QFileInfo(path).isFile() ? QDir::toNativeSeparators(path) : QString();
	}
	auto best = QString();
	auto bestVersion = QVersionNumber();
	const auto versions = QDir(root).entryList(
		{ u"app-*"_q },
		QDir::Dirs | QDir::NoDotAndDotDot);
	for (const auto &name : versions) {
		const auto version = QVersionNumber::fromString(name.mid(4));
		const auto path = QDir(QDir(root).filePath(name)).filePath(
			app.executable);
		if (!version.isNull()
			&& (best.isEmpty() || version > bestVersion)
			&& QFileInfo(path).isFile()) {
			best = path;
			bestVersion = version;
		}
	}
	return QDir::toNativeSeparators(best);
}

[[nodiscard]] QString ReadString(
		HKEY root,
		const QString &path,
		const QString &name) {
	const auto key = path.toStdWString();
	const auto value = name.toStdWString();
	const auto valuePtr = name.isEmpty() ? nullptr : value.c_str();
	auto size = DWORD(512 * sizeof(wchar_t));
	for (auto attempt = 0; attempt != 3; ++attempt) {
		auto buffer = std::wstring(size / sizeof(wchar_t) + 1, L'\0');
		size = DWORD(buffer.size() * sizeof(wchar_t));
		const auto status = RegGetValueW(
			root,
			key.c_str(),
			valuePtr,
			RRF_RT_REG_SZ,
			nullptr,
			buffer.data(),
			&size);
		if (status == ERROR_SUCCESS) {
			return QString::fromWCharArray(buffer.c_str());
		} else if (status != ERROR_MORE_DATA) {
			break;
		}
	}
	return QString();
}

[[nodiscard]] QStringList ValueNames(HKEY root, const QString &path) {
	const auto wide = path.toStdWString();
	auto key = HKEY();
	if (RegOpenKeyExW(root, wide.c_str(), 0, KEY_READ, &key)
		!= ERROR_SUCCESS) {
		return {};
	}
	auto result = QStringList();
	auto name = std::array<WCHAR, 16384>();
	for (auto index = DWORD(); ; ++index) {
		auto length = DWORD(name.size());
		const auto status = RegEnumValueW(
			key,
			index,
			name.data(),
			&length,
			nullptr,
			nullptr,
			nullptr,
			nullptr);
		if (status == ERROR_NO_MORE_ITEMS) {
			break;
		} else if (status == ERROR_SUCCESS) {
			result.push_back(QString::fromWCharArray(name.data(), length));
		}
	}
	RegCloseKey(key);
	return result;
}

[[nodiscard]] QString IndirectString(const QString &value) {
	if (!value.startsWith('@')) {
		return value;
	}
	const auto wide = value.toStdWString();
	auto buffer = std::array<WCHAR, 1024>();
	return SUCCEEDED(SHLoadIndirectString(
		wide.c_str(),
		buffer.data(),
		UINT(buffer.size()),
		nullptr))
		? QString::fromWCharArray(buffer.data())
		: QString();
}

[[nodiscard]] QStringList SplitCommand(const QString &command) {
	if (command.trimmed().isEmpty()) {
		return {};
	}
	const auto wide = command.toStdWString();
	auto count = 0;
	const auto list = CommandLineToArgvW(wide.c_str(), &count);
	if (!list) {
		return {};
	}
	auto result = QStringList();
	for (auto i = 0; i != count; ++i) {
		result.push_back(QString::fromWCharArray(list[i]));
	}
	LocalFree(list);
	return result;
}

[[nodiscard]] QString NormalizedPath(const QString &path) {
	return QDir::cleanPath(QDir::fromNativeSeparators(path)).toLower();
}

[[nodiscard]] std::vector<Candidate> Candidates(
		const AppLinkService &service) {
	auto result = std::vector<Candidate>();
	const auto known = [&](const QString &program) {
		const auto normalized = NormalizedPath(program);
		return ranges::any_of(result, [&](const Candidate &candidate) {
			return NormalizedPath(candidate.program) == normalized;
		});
	};
	for (const auto &app : KnownApps()) {
		if (app.service != service.id) {
			continue;
		}
		const auto program = KnownProgram(app);
		if (!program.isEmpty()) {
			result.push_back({
				.handler = { .id = app.id, .name = app.name },
				.program = program,
				.arguments = app.arguments,
			});
		}
	}
	const auto roots = std::array<std::pair<HKEY, QString>, 3>{ {
		{ HKEY_CURRENT_USER, u"Software\\RegisteredApplications"_q },
		{ HKEY_LOCAL_MACHINE, u"Software\\RegisteredApplications"_q },
		{
			HKEY_LOCAL_MACHINE,
			u"Software\\WOW6432Node\\RegisteredApplications"_q,
		},
	} };
	for (const auto &[root, path] : roots) {
		for (const auto &name : ValueNames(root, path)) {
			const auto capabilities = ReadString(root, path, name);
			if (capabilities.isEmpty()
				|| ranges::contains(
					result,
					name,
					[](const Candidate &c) { return c.handler.id; })) {
				continue;
			}
			const auto progId = ReadString(
				root,
				capabilities + u"\\URLAssociations"_q,
				service.scheme);
			if (progId.isEmpty()) {
				continue;
			}
			auto command = SplitCommand(ReadString(
				HKEY_CLASSES_ROOT,
				progId + u"\\shell\\open\\command"_q,
				QString()));
			if (command.isEmpty() || known(command.front())) {
				continue;
			}
			const auto title = IndirectString(ReadString(
				root,
				capabilities,
				u"ApplicationName"_q));
			const auto program = command.takeFirst();
			result.push_back({
				.handler = {
					.id = name,
					.name = title.isEmpty() ? name : title,
				},
				.program = program,
				.arguments = command,
			});
		}
	}
	return result;
}

[[nodiscard]] QStringList WithUri(QStringList arguments, const QString &uri) {
	auto found = false;
	for (auto &argument : arguments) {
		for (const auto &token : { u"%1"_q, u"%l"_q, u"%L"_q }) {
			if (argument.contains(token)) {
				argument.replace(token, uri);
				found = true;
			}
		}
	}
	if (!found) {
		arguments.push_back(uri);
	}
	return arguments;
}

[[nodiscard]] std::vector<AppLinkHandler> Handlers(
		const AppLinkService &service) {
	const auto candidates = Candidates(service);
	return candidates
		| ranges::views::transform(&Candidate::handler)
		| ranges::to_vector;
}

[[nodiscard]] bool LaunchApp(
		const AppLinkService &service,
		const QString &id,
		const QString &uri) {
	const auto candidates = Candidates(service);
	const auto i = ranges::find(
		candidates,
		id,
		[](const Candidate &c) { return c.handler.id; });
	return (i != end(candidates))
		&& StartProcess(i->program, WithUri(i->arguments, uri));
}

[[nodiscard]] bool LookupHandler(const QString &scheme) {
	auto key = HKEY();
	const auto path = scheme.toStdWString();
	if (RegOpenKeyExW(
			HKEY_CLASSES_ROOT,
			path.c_str(),
			0,
			KEY_READ,
			&key) != ERROR_SUCCESS) {
		return false;
	}
	const auto result = (RegQueryValueExW(
		key,
		L"URL Protocol",
		nullptr,
		nullptr,
		nullptr,
		nullptr) == ERROR_SUCCESS);
	RegCloseKey(key);
	return result;
}

[[nodiscard]] QString DefaultName(const QString &scheme) {
	const auto wide = scheme.toStdWString();
	auto buffer = std::array<WCHAR, 1024>();
	auto size = DWORD(buffer.size());
	return SUCCEEDED(AssocQueryStringW(
		ASSOCF_IS_PROTOCOL,
		ASSOCSTR_FRIENDLYAPPNAME,
		wide.c_str(),
		L"open",
		buffer.data(),
		&size))
		? QString::fromWCharArray(buffer.data())
		: QString();
}

#elif defined DESKTOP_APP_MOBILE

[[nodiscard]] bool LaunchCustom(
		const AppLinkChoice &choice,
		const QString &url,
		const QString &uri) {
	return false;
}

[[nodiscard]] std::vector<AppLinkHandler> Handlers(
		const AppLinkService &service) {
	return {};
}

[[nodiscard]] bool LaunchApp(
		const AppLinkService &service,
		const QString &id,
		const QString &uri) {
	return false;
}

[[nodiscard]] bool LookupHandler(const QString &scheme) {
	return false;
}

[[nodiscard]] QString DefaultName(const QString &scheme) {
	return QString();
}

#elif defined Q_OS_MAC

[[nodiscard]] CFURLRef SchemeUrl(const QString &scheme) {
	const auto bytes = (scheme + ':').toUtf8();
	return CFURLCreateWithBytes(
		kCFAllocatorDefault,
		reinterpret_cast<const UInt8*>(bytes.constData()),
		bytes.size(),
		kCFStringEncodingUTF8,
		nullptr);
}

[[nodiscard]] QString BundlePath(CFURLRef app) {
	const auto path = CFURLCopyFileSystemPath(app, kCFURLPOSIXPathStyle);
	if (!path) {
		return QString();
	}
	const auto result = QString::fromCFString(path);
	CFRelease(path);
	return result;
}

[[nodiscard]] std::vector<AppLinkHandler> Handlers(
		const AppLinkService &service) {
	const auto url = SchemeUrl(service.scheme);
	if (!url) {
		return {};
	}
	const auto apps = LSCopyApplicationURLsForURL(url, kLSRolesAll);
	CFRelease(url);
	if (!apps) {
		return {};
	}
	auto result = std::vector<AppLinkHandler>();
	for (auto i = CFIndex(); i != CFArrayGetCount(apps); ++i) {
		const auto path = BundlePath(
			static_cast<CFURLRef>(CFArrayGetValueAtIndex(apps, i)));
		if (!path.isEmpty()
			&& !ranges::contains(result, path, &AppLinkHandler::id)) {
			result.push_back({
				.id = path,
				.name = QFileInfo(path).completeBaseName(),
			});
		}
	}
	CFRelease(apps);
	return result;
}

[[nodiscard]] bool LaunchApp(
		const AppLinkService &service,
		const QString &id,
		const QString &uri) {
	return ranges::contains(Handlers(service), id, &AppLinkHandler::id)
		&& QProcess::startDetached(
			u"/usr/bin/open"_q,
			{ u"-a"_q, id, uri });
}

[[nodiscard]] CFURLRef DefaultApp(const QString &scheme) {
	const auto url = SchemeUrl(scheme);
	if (!url) {
		return nullptr;
	}
	const auto app = LSCopyDefaultApplicationURLForURL(
		url,
		kLSRolesAll,
		nullptr);
	CFRelease(url);
	return app;
}

[[nodiscard]] bool LookupHandler(const QString &scheme) {
	const auto app = DefaultApp(scheme);
	if (!app) {
		return false;
	}
	CFRelease(app);
	return true;
}

[[nodiscard]] QString DefaultName(const QString &scheme) {
	const auto app = DefaultApp(scheme);
	if (!app) {
		return QString();
	}
	const auto path = BundlePath(app);
	CFRelease(app);
	return QFileInfo(path).completeBaseName();
}

#else

template <typename Callback>
void ForEachApp(const QString &scheme, Callback &&callback) {
	const auto type = (u"x-scheme-handler/"_q + scheme).toUtf8();
	const auto list = g_app_info_get_all_for_type(type.constData());
	for (auto i = list; i; i = i->next) {
		const auto info = static_cast<GAppInfo*>(i->data);
		const auto id = g_app_info_get_id(info);
		if (id && callback(QString::fromUtf8(id), info)) {
			break;
		}
	}
	g_list_free_full(list, g_object_unref);
}

[[nodiscard]] std::vector<AppLinkHandler> Handlers(
		const AppLinkService &service) {
	auto result = std::vector<AppLinkHandler>();
	ForEachApp(service.scheme, [&](const QString &id, GAppInfo *info) {
		result.push_back({
			.id = id,
			.name = QString::fromUtf8(g_app_info_get_display_name(info)),
		});
		return false;
	});
	return result;
}

[[nodiscard]] bool LaunchApp(
		const AppLinkService &service,
		const QString &id,
		const QString &uri) {
	auto result = false;
	const auto utf = uri.toUtf8();
	ForEachApp(service.scheme, [&](const QString &appId, GAppInfo *info) {
		if (appId != id) {
			return false;
		}
		const auto uris = g_list_append(
			nullptr,
			const_cast<char*>(utf.constData()));
		result = g_app_info_launch_uris(info, uris, nullptr, nullptr);
		g_list_free(uris);
		return true;
	});
	return result;
}

[[nodiscard]] bool LookupHandler(const QString &scheme) {
	const auto utf = scheme.toUtf8();
	const auto info = g_app_info_get_default_for_uri_scheme(utf.constData());
	if (!info) {
		return false;
	}
	g_object_unref(info);
	return true;
}

[[nodiscard]] QString DefaultName(const QString &scheme) {
	const auto utf = scheme.toUtf8();
	const auto info = g_app_info_get_default_for_uri_scheme(utf.constData());
	if (!info) {
		return QString();
	}
	const auto result = QString::fromUtf8(g_app_info_get_display_name(info));
	g_object_unref(info);
	return result;
}

#endif

} // namespace

const std::vector<AppLinkService> &AppLinkServices() {
	static const auto result = std::vector<AppLinkService>{
		{ u"spotify"_q, u"Spotify"_q, u"spotify"_q },
		{ u"steam"_q, u"Steam"_q, u"steam"_q },
		{ u"discord"_q, u"Discord"_q, u"discord"_q },
		{ u"zoom"_q, u"Zoom"_q, u"zoommtg"_q },
		{ u"teams"_q, u"Microsoft Teams"_q, u"msteams"_q },
		{ u"notion"_q, u"Notion"_q, u"notion"_q },
		{ u"slack"_q, u"Slack"_q, u"slack"_q },
		{ u"epic"_q, u"Epic Games"_q, u"com.epicgames.launcher"_q },
		{ u"maps"_q, u"Maps"_q, u"geo"_q, {
			{
				u"google"_q,
				u"Google Maps"_q,
				u"https://maps.google.com/maps?q={lat},{lon}&ll={lat},{lon}"
					"&z=16"_q,
			},
			{
				u"osm"_q,
				u"OpenStreetMap"_q,
				u"https://www.openstreetmap.org/?mlat={lat}&mlon={lon}"
					"#map=16/{lat}/{lon}"_q,
			},
			{
				u"yandex"_q,
				u"Yandex Maps"_q,
				u"https://yandex.ru/maps/?ll={lon},{lat}&z=16"
					"&pt={lon},{lat}"_q,
			},
			{
				u"2gis"_q,
				u"2GIS"_q,
				u"https://2gis.ru/geo/{lon},{lat}?m={lon},{lat}/16"_q,
			},
			{
				u"apple"_q,
				u"Apple Maps"_q,
				u"https://maps.apple.com/?ll={lat},{lon}&q={title}&z=16"_q,
			},
		} },
	};
	return result;
}

bool AppLinkHasDefault(const QString &scheme) {
	return LookupHandler(scheme);
}

QString AppLinkDefaultName(const QString &scheme) {
	return DefaultName(scheme);
}

std::vector<AppLinkHandler> AppLinkHandlers(const AppLinkService &service) {
	return Handlers(service);
}

QString AppLinkDefaultCommand() {
#ifdef Q_OS_MAC
	return u"open -a \"{app}\" {uri}"_q;
#else
	return u"\"{app}\" {uri}"_q;
#endif
}

AppLinkChoice ParseAppLinkChoice(const QString &value) {
	if (value == u"official"_q) {
		return { .mode = AppLinkMode::Default };
	} else if (value.startsWith(u"alt:"_q) && value.size() > 4) {
		return { .mode = AppLinkMode::App, .app = value.mid(4) };
	} else if (value.startsWith(u"site:"_q) && value.size() > 5) {
		return { .mode = AppLinkMode::Site, .app = value.mid(5) };
	} else if (value.startsWith(u"custom:"_q)) {
		const auto rest = value.mid(7);
		const auto separator = rest.indexOf('|');
		const auto path = (separator < 0) ? rest : rest.left(separator);
		if (!path.isEmpty()) {
			return {
				.mode = AppLinkMode::Custom,
				.path = path,
				.command = (separator < 0) ? QString() : rest.mid(separator + 1),
			};
		}
	}
	return {};
}

QString SerializeAppLinkChoice(const AppLinkChoice &choice) {
	switch (choice.mode) {
	case AppLinkMode::Default: return u"official"_q;
	case AppLinkMode::App: return u"alt:"_q + choice.app;
	case AppLinkMode::Site: return u"site:"_q + choice.app;
	case AppLinkMode::Custom:
		return u"custom:"_q + choice.path + '|' + choice.command;
	case AppLinkMode::Browser: break;
	}
	return QString();
}

AppLinkChoice AppLinkChoiceFor(const QString &service) {
	return ParseAppLinkChoice(ReadChoices().value(service).toString());
}

QString AppLinkChoiceLabel(
		const AppLinkService &service,
		const AppLinkChoice &choice) {
	switch (choice.mode) {
	case AppLinkMode::Browser:
		return service.sites.empty() ? u"Browser"_q : u"System default"_q;
	case AppLinkMode::Default: return u"Default app"_q;
	case AppLinkMode::App: {
		const auto handlers = Handlers(service);
		const auto i = ranges::find(handlers, choice.app, &AppLinkHandler::id);
		return (i != end(handlers)) ? i->name : (choice.app + u", not found"_q);
	}
	case AppLinkMode::Custom: return QFileInfo(choice.path).fileName();
	case AppLinkMode::Site: {
		const auto &sites = service.sites;
		const auto i = ranges::find(sites, choice.app, &AppLinkSite::id);
		return (i != end(sites))
			? i->name
			: (choice.app + u", not found"_q);
	}
	}
	return QString();
}

void SetAppLinkChoice(const QString &service, const AppLinkChoice &choice) {
	auto object = ReadChoices();
	const auto value = SerializeAppLinkChoice(choice);
	if (value.isEmpty()) {
		object.remove(service);
	} else {
		object.insert(service, value);
	}
	SetAppLinks(Compact(object));
}

rpl::producer<> AppLinksChanges() {
	return AppLinksValue() | rpl::to_empty;
}

rpl::producer<int> AppLinksCountValue() {
	return AppLinksValue() | rpl::map([](const QString &) {
		const auto object = ReadChoices();
		return int(ranges::count_if(AppLinkServices(), [&](
				const AppLinkService &service) {
			return ParseAppLinkChoice(object.value(service.id).toString()).mode
				!= AppLinkMode::Browser;
		}));
	});
}

bool OpenInApp(const QString &url) {
	const auto target = AppUrl(QUrl(url));
	if (!target.isValid() || target.isEmpty()) {
		return false;
	}
	const auto service = ServiceFor(target);
	if (!service) {
		return false;
	}
	const auto choice = AppLinkChoiceFor(service->id);
	const auto uri = QString::fromUtf8(target.toEncoded());
	switch (choice.mode) {
	case AppLinkMode::Site:
	case AppLinkMode::Browser: return false;
	case AppLinkMode::Default:
		return LookupHandler(target.scheme())
			&& QDesktopServices::openUrl(target);
	case AppLinkMode::App: return LaunchApp(*service, choice.app, uri);
	case AppLinkMode::Custom: return LaunchCustom(choice, url, uri);
	}
	return false;
}

bool OpenMapsInApp(
		const QString &lat,
		const QString &lon,
		const QString &title,
		const QString &url) {
	const auto &services = AppLinkServices();
	const auto service = ranges::find(
		services,
		u"maps"_q,
		&AppLinkService::id);
	if (service == end(services)) {
		return false;
	}
	const auto choice = AppLinkChoiceFor(service->id);
	const auto uri = u"geo:%1,%2"_q.arg(lat, lon);
	switch (choice.mode) {
	case AppLinkMode::Site: {
		const auto &sites = service->sites;
		const auto i = ranges::find(sites, choice.app, &AppLinkSite::id);
		if (i == end(sites)) {
			return false;
		}
		const auto label = QString::fromUtf8(QUrl::toPercentEncoding(
			title.isEmpty() ? u"Point"_q : title));
		return QDesktopServices::openUrl(QUrl(QString(i->url)
			.replace(u"{lat}"_q, lat)
			.replace(u"{lon}"_q, lon)
			.replace(u"{title}"_q, label)));
	}
	case AppLinkMode::App: return LaunchApp(*service, choice.app, uri);
	case AppLinkMode::Custom: return LaunchCustom(choice, url, uri);
	case AppLinkMode::Browser:
	case AppLinkMode::Default: break;
	}
	return false;
}

} // namespace Tele
