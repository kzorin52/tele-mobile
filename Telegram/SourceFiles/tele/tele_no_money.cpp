#include "tele/tele_no_money.h"

#include "base/platform/base_platform_info.h"
#include "tele/tele_lowercase.h"
#include "tele/tele_options.h"
#include "window/window_session_controller.h"

namespace Tele {

bool RefuseMoney(not_null<Window::SessionController*> controller) {
	if (!NoMoney()) {
		return false;
	}
	controller->showToast(Lower(Platform::IsIOS()
		? u"The wallet doesn't work on iPhone."_q
		: u"Money is turned off in tele settings."_q));
	return true;
}

} // namespace Tele
