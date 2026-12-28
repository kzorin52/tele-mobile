#pragma once

#include "base/weak_ptr.h"
#include "ui/ui_touch_scroller.h"

namespace Ui {
class ElasticScroll;
} // namespace Ui

namespace Tele::Mobile {

class TouchScroll final : public base::has_weak_ptr {
public:
	struct Args {
		Fn<Ui::ElasticScroll*()> scroll;
		Fn<bool(QPoint delta, bool pressed)> fallback;
		Fn<bool()> sideways;
		Fn<bool(QPoint delta)> scrollSideways;
		Fn<void()> input;
		Fn<void()> finished;
	};

	explicit TouchScroll(Args &&args);

	[[nodiscard]] bool press(not_null<QTouchEvent*> e);
	void track(not_null<QTouchEvent*> e);
	void drag();
	[[nodiscard]] bool release(not_null<QTouchEvent*> e);
	void cancel();
	void stop();

private:
	[[nodiscard]] Ui::TouchRange range(Qt::Orientation axis);
	[[nodiscard]] int position(Qt::Orientation axis) const;
	[[nodiscard]] bool scrollTo(Qt::Orientation axis, int position);
	void motion(Qt::Orientation axis, Ui::TouchMotion motion);

	const Args _args;
	std::optional<bool> _sideways;
	int _free = 0;
	bool _pressed = false;
	Ui::TouchScroller _scroller;

};

} // namespace Tele::Mobile
