#include "tele/tele_help_links.h"

#include "core/click_handler_types.h"
#include "tele/tele_lowercase.h"
#include "ui/basic_click_handlers.h"
#include "window/window_session_controller.h"

namespace Tele {
namespace {

void OpenInSession(
		base::weak_ptr<Window::SessionController> weak,
		const QString &url) {
	UrlClickHandler::Open(url, QVariant::fromValue(ClickHandlerContext{
		.sessionWindow = weak,
	}));
}

} // namespace

bool OpenSupportBot(not_null<Window::SessionController*> window) {
	OpenInSession(base::make_weak(window), u"https://t.me/teleAppSupportBot"_q);
	return true;
}

bool OpenUpdatesChannel(base::weak_ptr<Window::SessionController> weak) {
	OpenInSession(weak, u"https://t.me/teleAppUpdates"_q);
	return true;
}

rpl::producer<QString> UpdatesChannelTitle() {
	return rpl::single(Lower(u"tele Updates"_q));
}

} // namespace Tele
