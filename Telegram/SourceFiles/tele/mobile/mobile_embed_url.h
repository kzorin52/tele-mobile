#pragma once

#include <QtCore/QRegularExpression>
#include <QtCore/QUrl>

namespace Tele::Mobile {

[[nodiscard]] inline QString EmbedPageUrl(
		const QString &url,
		const QByteArray &html) {
	if (!url.isEmpty()) {
		return url;
	}
	const auto text = QString::fromUtf8(html);
	for (const auto &attribute : {
		u"cite"_q,
		u"data-instgrm-permalink"_q,
		u"<iframe[^>]*\\ssrc"_q,
		u"<a[^>]*\\shref"_q,
	}) {
		const auto expression = QRegularExpression(
			attribute + u"\\s*=\\s*[\"']((?:https?:)?//[^\"'\\s]+)[\"']"_q,
			QRegularExpression::CaseInsensitiveOption);
		auto result = QString();
		auto matches = expression.globalMatch(text);
		while (matches.hasNext()) {
			result = matches.next().captured(1);
		}
		if (result.isEmpty()) {
			continue;
		}
		result.replace(u"&amp;"_q, u"&"_q);
		if (result.startsWith(u"//"_q)) {
			result.prepend(u"https:"_q);
		}
		if (QUrl(result).isValid()) {
			return result;
		}
	}
	return QString();
}

} // namespace Tele::Mobile
