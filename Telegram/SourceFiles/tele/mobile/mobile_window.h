#pragma once

class MainWidget;
class MainWindow;

namespace Tele::Mobile {

void SetupWindow(not_null<MainWindow*> window);

[[nodiscard]] QRect ContentRect(not_null<QWidget*> body);
[[nodiscard]] QRect SessionRect(not_null<QWidget*> body);
[[nodiscard]] QRect WideRect(not_null<QWidget*> body);
[[nodiscard]] QRect LockRect(not_null<QWidget*> body);
[[nodiscard]] QMargins SafeInsets();
[[nodiscard]] QPixmap CaptureWindow(not_null<MainWindow*> window);
[[nodiscard]] QPixmap CaptureList(
	not_null<MainWindow*> window,
	not_null<QWidget*> list);
[[nodiscard]] QPixmap CaptureMenu(not_null<MainWindow*> window);

[[nodiscard]] int SectionHeight(not_null<QWidget*> section, int height);
void PaintBottomEdge(QPainter &p, not_null<MainWidget*> main);

void SetSideBand(not_null<QWidget*> list, int top, int height);

void RegisterCover(
	not_null<QWidget*> widget,
	Fn<void(QPainter&, QRect)> paint,
	Fn<QColor()> color);
[[nodiscard]] rpl::producer<QColor> TopColorValue();
void SetIntroCoverShown(bool shown);
void EdgesChanged();

} // namespace Tele::Mobile
