#include "tele/tele_support_app.h"

#include "apiwrap.h"
#include "base/platform/base_platform_info.h"
#include "core/version.h"
#include "data/data_peer.h"
#include "data/data_session.h"
#include "data/data_user.h"
#include "inline_bots/bot_attach_web_view.h"
#include "main/main_session.h"
#include "tele/tele_build.h"
#include "tele/tele_help_links.h"
#include "window/window_session_controller.h"

#include <QtCore/QOperatingSystemVersion>
#include <QtCore/QSettings>
#include <QtCore/QSysInfo>
#include <QtCore/QUrl>

namespace Tele {
namespace {

constexpr auto kUsername = "teleAppSupportBot";

[[nodiscard]] QString Arch() {
	const auto arch = QSysInfo::currentCpuArchitecture();
	if (arch == u"x86_64"_q) {
		return u"x64"_q;
	} else if (arch == u"i386"_q) {
		return u"x86"_q;
	}
	return arch;
}

[[nodiscard]] QStringList SystemParts() {
#if defined Q_OS_WIN
	const auto current = QSettings(
		"HKEY_LOCAL_MACHINE\\SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion",
		QSettings::Registry64Format);
	auto release = current.value("DisplayVersion").toString();
	if (release.isEmpty()) {
		release = current.value("ReleaseId").toString();
	}
	const auto name = Platform::IsWindows11OrGreater()
		? u"11"_q
		: Platform::IsWindows10OrGreater()
		? u"10"_q
		: QSysInfo::productVersion().toLower();
	return { u"windows"_q, name, release };
#elif defined Q_OS_MAC
	const auto version = QOperatingSystemVersion::current();
	return {
		Platform::IsIOS() ? u"ios"_q : u"macos"_q,
		u"%1.%2"_q.arg(version.majorVersion()).arg(version.minorVersion()),
	};
#else
	const auto type = QSysInfo::productType().toLower();
	if (type.isEmpty() || type == u"unknown"_q) {
		return { QSysInfo::kernelType().toLower() };
	}
	return {
		QSysInfo::kernelType().toLower(),
		type,
		QSysInfo::productVersion().toLower(),
	};
#endif
}

[[nodiscard]] QString Encoded(const QString &value) {
	return QString::fromLatin1(QUrl::toPercentEncoding(value));
}

void OpenMainApp(
		base::weak_ptr<Window::SessionController> weak,
		not_null<PeerData*> peer) {
	const auto strong = weak.get();
	if (!strong) {
		return;
	}
	const auto bot = peer->asUser();
	if (!bot || !bot->botInfo || !bot->botInfo->hasMainApp) {
		OpenSupportBot(strong);
		return;
	}
	bot->session().attachWebView().open({
		.bot = bot,
		.context = {
			.controller = strong,
			.maySkipConfirmation = true,
		},
		.source = InlineBots::WebViewSourceBotProfile(),
	});
}

} // namespace

QString SupportAppVersion() {
	const auto build = BuildNumber();
	return u"%1.%2.%3-tele.%4"_q.arg(
		QString::number(AppVersion / 1000000),
		QString::number((AppVersion / 1000) % 1000),
		QString::number(AppVersion % 1000),
		(build > 0) ? QString::number(build) : u"dev"_q);
}

QString SupportAppOs() {
	static const auto result = [] {
		auto parts = SystemParts();
		parts.push_back(Arch());
		parts.removeAll(QString());
		return parts.join(' ');
	}();
	return result;
}

QString SupportAppUrl(const QString &botUsername, const QString &url) {
	if (botUsername.compare(
			QLatin1String(kUsername),
			Qt::CaseInsensitive) != 0) {
		return url;
	}
	const auto facts = u"tele_version="_q
		+ Encoded(SupportAppVersion())
		+ u"&tele_os="_q
		+ Encoded(SupportAppOs());
	const auto hash = url.indexOf('#');
	if (hash < 0) {
		return url + '#' + facts;
	} else if (hash + 1 == url.size() || url.endsWith('&')) {
		return url + facts;
	}
	return url + '&' + facts;
}

void OpenSupportApp(not_null<Window::SessionController*> window) {
	const auto weak = base::make_weak(window);
	const auto session = &window->session();
	const auto username = QString::fromLatin1(kUsername);
	if (const auto peer = session->data().peerByUsername(username)) {
		OpenMainApp(weak, peer);
		return;
	}
	using Flag = MTPcontacts_ResolveUsername::Flag;
	session->api().request(MTPcontacts_ResolveUsername(
		MTP_flags(Flag()),
		MTP_string(username),
		MTP_string()
	)).done([=](const MTPcontacts_ResolvedPeer &result) {
		const auto &data = result.data();
		session->data().processUsers(data.vusers());
		session->data().processChats(data.vchats());
		if (const auto peerId = peerFromMTP(data.vpeer())) {
			OpenMainApp(weak, session->data().peer(peerId));
		} else if (const auto strong = weak.get()) {
			OpenSupportBot(strong);
		}
	}).fail([=] {
		if (const auto strong = weak.get()) {
			OpenSupportBot(strong);
		}
	}).send();
}

} // namespace Tele
