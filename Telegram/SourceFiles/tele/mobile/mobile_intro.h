#pragma once

namespace Ui {
class RpWidget;
} // namespace Ui

namespace Tele::Mobile {

struct IntroDescriptor {
	not_null<Ui::RpWidget*> widget;
	not_null<int*> scroll;
	Fn<int()> top;
	Fn<void()> relayout;
	Fn<bool()> hasBack;
	Fn<void()> back;
};
[[nodiscard]] QRect IntroStepGeometry(QSize size, int scroll);
void SetupIntro(IntroDescriptor &&descriptor);

} // namespace Tele::Mobile
