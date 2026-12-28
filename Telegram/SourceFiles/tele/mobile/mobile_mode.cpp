#include "tele/mobile/mobile_mode.h"

#include "base/platform/base_platform_info.h"
#include "ui/ui_phone_mode.h"

namespace Tele::Mobile {

void SetEnabledForLaunch(bool enabled) {
	Ui::SetPhoneMode(enabled || ::Platform::IsMobile());
}

bool Enabled() {
	return Ui::PhoneMode();
}

} // namespace Tele::Mobile
