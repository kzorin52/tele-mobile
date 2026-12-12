#include "tele/tele_ton_links.h"

#include "core/file_utilities.h"
#include "tele/tele_lowercase.h"
#include "tele/tele_options.h"
#include "ui/basic_click_handlers.h"
#include "ui/widgets/popup_menu.h"
#include "styles/style_menu_icons.h"

#include <QtCore/QRegularExpression>
#include <QtCore/QUrl>

namespace Tele {

namespace {

[[nodiscard]] const QRegularExpression &TonUrlExpression() {
	static const auto result = QRegularExpression(
		u"^(?:(?:https?|tonsite)://)?((?:[a-z0-9](?:[a-z0-9-]*[a-z0-9])?\\.)+ton)(:\\d+)?([/?#].*)?$"_q,
		QRegularExpression::CaseInsensitiveOption);
	return result;
}

} // namespace

QString TonSiteGatewayUrl(const QString &url) {
	if (!TonSitesInBrowser()) {
		return QString();
	}
	const auto match = TonUrlExpression().match(url.trimmed());
	if (!match.hasMatch()) {
		return QString();
	}
	const auto rest = match.captured(3);
	return u"https://"_q
		+ match.captured(1).toLower()
		+ u".run"_q
		+ (rest.isEmpty() ? u"/"_q : rest);
}

bool OpenTonAddressInExplorer(const QString &address) {
	auto explorer = TonAddressExplorer();
	if (explorer.isEmpty()) {
		if (!NoMoney()) {
			return false;
		}
		explorer = u"tonviewer"_q;
	}
	const auto value = address.trimmed();
	if (value.isEmpty()) {
		return false;
	}
	const auto name = value.endsWith(u".ton"_q, Qt::CaseInsensitive);
	if (explorer == u"gram"_q && name) {
		explorer = u"tonviewer"_q;
	}
	const auto encoded = QString::fromLatin1(QUrl::toPercentEncoding(value));
	const auto url = (explorer == u"tonscan"_q)
		? (u"https://tonscan.org/address/"_q + encoded)
		: (explorer == u"gram"_q)
		? (u"https://gram.org/address/"_q + encoded)
		: (u"https://tonviewer.com/"_q + encoded);
	File::OpenUrl(url);
	return true;
}

void AddTonExplorerAction(
		not_null<Ui::PopupMenu*> menu,
		const std::shared_ptr<ClickHandler> &link) {
	const auto explorer = TonAddressExplorer();
	if (!link || explorer.isEmpty()) {
		return;
	}
	const auto match = TonUrlExpression().match(
		link->copyToClipboardText().trimmed());
	if (!match.hasMatch()) {
		return;
	}
	const auto name = match.captured(1).toLower();
	const auto title = (explorer == u"tonscan"_q)
		? u"Tonscan"_q
		: u"Tonviewer"_q;
	menu->addAction(
		Lower(u"Open in %1"_q).arg(title),
		[=] { [[maybe_unused]] const auto opened = OpenTonAddressInExplorer(name); },
		&st::menuIconIpAddress);
}

} // namespace Tele
