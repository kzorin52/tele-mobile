#pragma once

namespace Tele {

[[nodiscard]] bool ScreenCaptureExcluded(
	not_null<QWidget*> window,
	bool requested);
void WatchScreenCapture(rpl::lifetime &lifetime);

} // namespace Tele
