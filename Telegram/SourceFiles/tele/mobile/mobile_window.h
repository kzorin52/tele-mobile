#pragma once

class MainWindow;

namespace Tele::Mobile {

void SetupWindow(not_null<MainWindow*> window);

[[nodiscard]] QRect ContentRect(not_null<QWidget*> body);
[[nodiscard]] QMargins SafeInsets();

} // namespace Tele::Mobile
