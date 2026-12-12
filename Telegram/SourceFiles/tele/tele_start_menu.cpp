#include "tele/tele_start_menu.h"

#include "tele/tele_build.h"

#ifdef Q_OS_WIN
#include "platform/win/windows_app_user_model_id.h"

#include <objbase.h>
#endif // Q_OS_WIN

namespace Tele {

QString StartMenuShortcutName() {
	return BuildNumber() ? u"tele.lnk"_q : u"tele dev.lnk"_q;
}

QString LegacyStartMenuShortcutName() {
	return u"Telegram.lnk"_q;
}

void StartStartMenuShortcut() {
#ifdef Q_OS_WIN
	// upstream makes it only for native notifications
	const auto initialized = SUCCEEDED(CoInitialize(nullptr));
	if (!Platform::AppUserModelId::ValidateShortcut()) {
		LOG(("Tele Start Menu: could not create the shortcut."));
	}
	if (initialized) {
		CoUninitialize();
	}
#endif // Q_OS_WIN
}

} // namespace Tele
