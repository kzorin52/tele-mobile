/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "platform/mobile/start_url_mobile.h"

#include "core/application.h"

#include <QtCore/QCoreApplication>
#include <QtGui/QFileOpenEvent>

namespace Platform {
namespace {

QList<QUrl> EarlyUrls;

[[nodiscard]] QUrl Normalize(const QUrl &url) {
	if (url.scheme() != u"tele"_q) {
		return url;
	}
	const auto host = url.host().toLower();
	const auto web = (host == u"t.me"_q)
		|| (host == u"telegram.me"_q)
		|| host.endsWith(u".t.me"_q);
	auto result = url;
	result.setScheme(web ? u"https"_q : u"tg"_q);
	return result;
}

} // namespace

bool IsStartUrlScheme(const QString &scheme) {
	static const auto list = std::array{
		u"tg"_q,
		u"tonsite"_q,
		u"ton"_q,
		u"tc"_q,
		u"tele"_q,
	};
	return ranges::contains(list, scheme.toLower());
}

void OpenStartUrl(const QUrl &url) {
	const auto normalized = Normalize(url);
	if (!Core::IsAppLaunched()) {
		EarlyUrls << normalized;
		return;
	}
	crl::on_main(&Core::App(), [=] {
		auto event = QFileOpenEvent(normalized);
		QCoreApplication::sendEvent(QCoreApplication::instance(), &event);
	});
}

void TakeEarlyStartUrls() {
	for (const auto &url : base::take(EarlyUrls)) {
		OpenStartUrl(url);
	}
}

} // namespace Platform
