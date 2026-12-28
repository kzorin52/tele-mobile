#include "tele/mobile/mobile_web_apps.h"

#include "core/file_utilities.h"
#include "core/local_url_handlers.h"
#include "data/data_user.h"
#include "inline_bots/bot_attach_web_view.h"
#include "main/main_session.h"
#include "tele/tele_lowercase.h"
#include "ui/boxes/confirm_box.h"
#include "ui/layers/show.h"
#include "window/window_session_controller.h"

#include <QtCore/QUrl>

namespace Tele::Mobile {
namespace {

using namespace InlineBots;

[[nodiscard]] QString BotLink(
		not_null<UserData*> bot,
		const QString &path,
		const QString &parameter,
		const QString &token) {
	const auto username = bot->username();
	if (username.isEmpty()) {
		return QString();
	}
	return bot->session().createInternalLinkFull(username
		+ path
		+ '?'
		+ parameter
		+ (token.isEmpty()
			? QString()
			: ('=' + QString::fromLatin1(QUrl::toPercentEncoding(token)))));
}

[[nodiscard]] QString TelegramLink(const WebViewDescriptor &descriptor) {
	const auto bot = descriptor.bot;
	const auto &command = descriptor.button.startCommand;
	const auto main = [&](const QString &token) {
		return BotLink(bot, QString(), u"startapp"_q, token);
	};
	const auto attach = [&](const QString &token) {
		return BotLink(bot, QString(), u"startattach"_q, token);
	};
	return v::match(descriptor.source, [&](const WebViewSourceLinkApp &data) {
		return BotLink(bot, '/' + data.appname, u"startapp"_q, data.token);
	}, [&](const WebViewSourceLinkBotProfile &data) {
		return main(data.token);
	}, [&](const WebViewSourceLinkAttachMenu &data) {
		return attach(data.token.isEmpty() ? command : data.token);
	}, [&](const WebViewSourceAttachMenu &) {
		return attach(command);
	}, [&](const WebViewSourceMainMenu &) {
		return main(command);
	}, [&](const WebViewSourceBotProfile &) {
		return main(command);
	}, [&](const WebViewSourceAgeVerification &) {
		return main(command);
	}, [](const auto &) {
		return QString();
	});
}

[[nodiscard]] bool IsWebUrl(const QString &url) {
	const auto parsed = QUrl(url);
	const auto scheme = parsed.scheme().toLower();
	return parsed.isValid()
		&& !parsed.host().isEmpty()
		&& (scheme == u"https"_q || scheme == u"http"_q);
}

} // namespace

void OpenWebAppExternally(const WebViewDescriptor &descriptor) {
	const auto controller = descriptor.context.controller.get();
	const auto show = descriptor.parentShow
		? descriptor.parentShow
		: controller
		? controller->uiShow()
		: nullptr;
	const auto link = TelegramLink(descriptor);
	if (!link.isEmpty()) {
		File::OpenUrl(link);
		return;
	}
	const auto url = QString::fromUtf8(descriptor.button.url);
	if (!IsWebUrl(url)) {
		if (show) {
			show->showToast(v::is<WebViewSourceJoinChat>(descriptor.source)
				? Lower(u"This chat checks new members in a mini app. "
					"Join it from the Telegram app."_q)
				: Lower(u"Mini apps don't run here. "
					"Open this one in the Telegram app."_q));
		}
		return;
	}
	const auto telegram = Core::TryConvertUrlToLocal(url).startsWith(
		u"tg://"_q);
	if (telegram || v::is<WebViewSourceGame>(descriptor.source) || !show) {
		File::OpenUrl(url);
		return;
	}
	show->show(Ui::MakeConfirmBox({
		.text = Lower(u"Open this mini app in Safari? "
			"The bot won't know who you are there."_q)
			+ u"\n\n"_q
			+ url,
		.confirmed = [=](Fn<void()> close) {
			close();
			File::OpenUrl(url);
		},
		.confirmText = Lower(u"Open"_q),
	}));
}

} // namespace Tele::Mobile
