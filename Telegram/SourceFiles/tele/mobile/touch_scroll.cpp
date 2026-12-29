#include "tele/mobile/touch_scroll.h"

#include "ui/widgets/elastic_scroll.h"

namespace Tele::Mobile {
namespace {

constexpr auto kUnlimited = 1e9;

} // namespace

TouchScroll::TouchScroll(Args &&args)
: _args(std::move(args))
, _scroller({
	.range = [=](Qt::Orientation axis) { return range(axis); },
	.position = [=](Qt::Orientation axis) { return position(axis); },
	.scroll = [=](Qt::Orientation axis, int position) {
		return scrollTo(axis, position);
	},
	.motion = [=](Qt::Orientation axis, Ui::TouchMotion motion) {
		this->motion(axis, motion);
	},
	.remainder = [=](Qt::Orientation axis) {
		const auto scroll = (axis == Qt::Vertical) ? _args.scroll() : nullptr;
		return scroll ? scroll->remainder() : 0.;
	},
	.showRemainder = [=](Qt::Orientation axis, float64 remainder) {
		const auto scroll = (axis == Qt::Vertical) ? _args.scroll() : nullptr;
		if (scroll) {
			scroll->showRemainder(remainder);
		}
	},
}) {
}

bool TouchScroll::press(not_null<QTouchEvent*> e) {
	_sideways = std::nullopt;
	return _scroller.press(e);
}

void TouchScroll::track(not_null<QTouchEvent*> e) {
	_scroller.track(e);
}

void TouchScroll::drag() {
	_scroller.drag();
}

bool TouchScroll::release(not_null<QTouchEvent*> e) {
	return _scroller.release(e);
}

void TouchScroll::cancel() {
	_scroller.cancel();
}

void TouchScroll::stop() {
	_scroller.stop();
}

Ui::TouchRange TouchScroll::range(Qt::Orientation axis) {
	if (axis == Qt::Vertical) {
		if (const auto scroll = _args.scroll()) {
			return scroll->touchRange();
		}
	} else {
		if (!_sideways) {
			_sideways = _args.sideways && _args.sideways();
		}
		if (!*_sideways) {
			return {};
		}
	}
	return {
		.restFrom = -kUnlimited,
		.freeFrom = -kUnlimited,
		.freeTill = kUnlimited,
		.restTill = kUnlimited,
	};
}

int TouchScroll::position(Qt::Orientation axis) const {
	const auto scroll = (axis == Qt::Vertical) ? _args.scroll() : nullptr;
	return scroll ? scroll->touchPosition() : _free;
}

bool TouchScroll::scrollTo(Qt::Orientation axis, int position) {
	if (axis == Qt::Vertical) {
		_args.input();
		if (const auto scroll = _args.scroll()) {
			return scroll->touchScrollTo(position);
		}
	}
	const auto weak = base::make_weak(this);
	const auto delta = _free - position;
	const auto scrolled = (axis == Qt::Vertical)
		? _args.fallback(QPoint(0, delta), _pressed)
		: _args.scrollSideways(QPoint(delta, 0));
	if (weak && scrolled) {
		_free = position;
	}
	return scrolled;
}

void TouchScroll::motion(Qt::Orientation axis, Ui::TouchMotion motion) {
	const auto weak = base::make_weak(this);
	_pressed = (motion == Ui::TouchMotion::Drag);
	if (const auto scroll = _args.scroll()) {
		scroll->touchMotion((axis == Qt::Vertical)
			? motion
			: Ui::TouchMotion::None);
	}
	if (weak && motion == Ui::TouchMotion::None) {
		_args.finished();
	}
}

} // namespace Tele::Mobile
