#include "tele/mobile/mobile_mode.h"

#include "ui/ui_phone_mode.h"

namespace Tele::Mobile {

void SetEnabledForLaunch(bool enabled) {
#ifndef Q_OS_IOS
	Ui::SetPhoneMode(enabled);
#endif // Q_OS_IOS
}

bool Enabled() {
	return Ui::PhoneMode();
}

} // namespace Tele::Mobile
