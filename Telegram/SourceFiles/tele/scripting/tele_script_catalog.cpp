#include "tele/scripting/tele_script_catalog.h"

#include "tele/scripting/tele_script_hooks.h"
#include "tele/scripting/tele_script_manager.h"
#include "tele/tele_lowercase.h"
#include "window/window_controller.h"
#include "window/window_session_controller.h"

#include <QtCore/QUrl>

namespace Tele::Scripting {

bool OpenScriptInstallLink(
		not_null<Window::SessionController*> controller,
		const QString &url) {
	const auto parsed = QUrl(url.trimmed());
	if (!AllowedScriptLink(parsed)) {
		controller->window().showToast(
			Lower(u"This link doesn't point to a script."_q));
		return true;
	}
	ShowScriptInstallFromLink(controller, parsed.toString());
	return true;
}

} // namespace Tele::Scripting
