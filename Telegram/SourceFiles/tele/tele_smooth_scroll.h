#pragma once

namespace Ui {
class RpWidget;
} // namespace Ui

namespace Tele {

void StartSmoothScroll();
[[nodiscard]] bool SmoothGlideActive();

void RepaintAfterDownloads(
	not_null<Ui::RpWidget*> widget,
	rpl::producer<> downloads,
	Fn<void()> repaint);

} // namespace Tele
