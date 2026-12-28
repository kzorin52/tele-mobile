#pragma once

namespace Tele::Mobile {

void DismissInput();
void ForwardHeldTouch(
	not_null<QWidget*> widget,
	Fn<void(not_null<QTouchEvent*>)> handler);
[[nodiscard]] bool FilterTouch(not_null<QObject*> object, not_null<QEvent*> e);

} // namespace Tele::Mobile
