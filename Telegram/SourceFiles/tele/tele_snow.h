#pragma once

namespace Ui {
class RpWidget;
class ChatTheme;
} // namespace Ui

namespace Tele {

struct SnowDescriptor {
	not_null<Ui::RpWidget*> widget;
	Fn<QRect()> area;
	Fn<Ui::ChatTheme*()> theme;
};

void SetupSnow(SnowDescriptor &&descriptor);
void PaintSnow(not_null<QWidget*> widget, QRect clip);
[[nodiscard]] bool SnowShown(not_null<QWidget*> widget);

} // namespace Tele
