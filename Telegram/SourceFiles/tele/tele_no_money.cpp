#include "tele/tele_no_money.h"

#include "tele/tele_lowercase.h"
#include "tele/tele_options.h"
#include "window/window_session_controller.h"

namespace Tele {

bool RefuseMoney(not_null<Window::SessionController*> controller) {
	if (!NoMoney()) {
		return false;
	}
	controller->showToast(Lower(u"Money is turned off in tele settings."_q));
	return true;
}

} // namespace Tele
