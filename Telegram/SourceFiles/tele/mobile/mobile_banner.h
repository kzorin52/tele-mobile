#pragma once

namespace Ui {
class RpWidget;
} // namespace Ui

namespace Tele::Mobile {

[[nodiscard]] QRect BannerGeometry(QRect screen, int height);
void SetupBanner(
	not_null<Ui::RpWidget*> widget,
	Fn<void()> open,
	Fn<void()> dismiss);

} // namespace Tele::Mobile
