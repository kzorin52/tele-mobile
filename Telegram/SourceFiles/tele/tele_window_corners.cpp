#include "tele/tele_window_corners.h"

#include "base/platform/base_platform_info.h"
#include "tele/tele_options.h"

#ifdef Q_OS_WIN
#include "ui/platform/ui_platform_window.h"
#endif // Q_OS_WIN

namespace Tele {

bool RoundedWindowCornersSupported() {
	return ::Platform::IsWindows() && !::Platform::IsWindows11OrGreater();
}

void StartRoundedWindowCorners() {
#ifdef Q_OS_WIN
	if (!RoundedWindowCornersSupported()) {
		return;
	}
	static auto lifetime = rpl::lifetime();
	RoundedWindowCornersValue(
	) | rpl::on_next([](bool enabled) {
		Ui::Platform::SetWindowsRoundedCorners(enabled);
	}, lifetime);
#endif // Q_OS_WIN
}

} // namespace Tele
