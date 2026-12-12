#pragma once

#include "settings/settings_type.h"

namespace Info {
class TopBar;
} // namespace Info

namespace Window {
class SessionController;
} // namespace Window

namespace Tele {

void AddSettingsLanguageButton(
	not_null<Info::TopBar*> topBar,
	::Settings::Type section,
	bool layer,
	not_null<Window::SessionController*> controller);

} // namespace Tele
