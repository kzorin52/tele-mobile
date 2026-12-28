#include "tele/mobile/drag_gesture.h"

#include "ui/style/style_core_scale.h"

#include <QtWidgets/QWidget>

namespace Tele::Mobile {
namespace {

constexpr auto kEdgeWidth = 16;
constexpr auto kForceDistance = 10;

} // namespace

void DragGesture::begin(QWidget *root, QPoint global, ulong time) {
	_velocity.reset();
	_root = root;
	_start = global;
	_origin = global;
	_drag = root ? GrabMotion(global) : std::nullopt;
	_candidate = root && !_drag;
	if (!_drag && MotionRuns() && !MotionCatchable()) {
		FinishMotion();
	}
	_velocity.add(global, time);
}

bool DragGesture::update(QPoint global, ulong time) {
	_velocity.add(global, time);
	if (_drag) {
		_drag->move(global.x() - _origin.x());
		return true;
	} else if (!_candidate || !_root) {
		return false;
	}
	const auto delta = global - _start;
	const auto direction = Ui::TouchDirection(delta);
	if (!direction) {
		return false;
	}
	_candidate = false;
	if (*direction != Qt::Horizontal) {
		return false;
	}
	const auto local = _root->mapFromGlobal(_start);
	const auto edge = style::ConvertScale(kEdgeWidth);
	const auto request = DragRequest{
		.global = _start,
		.toRight = (delta.x() > 0),
		.edge = (local.x() < edge) || (local.x() >= _root->width() - edge),
	};
	const auto under = _root->childAt(local);
	_drag = MotionRuns()
		? CatchMotion(under, request)
		: FindDrag(under, request);
	const auto passed = std::min(std::abs(delta.x()), kForceDistance);
	_origin = _start + QPoint(delta.x() > 0 ? passed : -passed, 0);
	if (_drag) {
		_drag->move(global.x() - _origin.x());
	}
	return _drag.has_value();
}

bool DragGesture::end(bool cancelled, ulong time) {
	_candidate = false;
	if (const auto drag = base::take(_drag)) {
		drag->release(_velocity.value(time).x(), cancelled);
		return true;
	}
	return false;
}

void DragGesture::forget() {
	_candidate = false;
}

} // namespace Tele::Mobile
