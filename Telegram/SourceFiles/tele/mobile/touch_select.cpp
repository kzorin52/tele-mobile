#include "tele/mobile/touch_select.h"

#include "history/history_item.h"
#include "tele/mobile/mobile_mode.h"

namespace Tele::Mobile {
namespace {

constexpr auto kCircleZone = 56;
constexpr auto kStep = 8;
constexpr auto kScrollZone = 50;

} // namespace

TouchSelection::TouchSelection(Args &&args) : _args(std::move(args)) {
}

bool TouchSelection::start(QPoint from, QPoint now) {
	const auto local = _args.list->mapFromGlobal(from);
	const auto delta = now - from;
	if (!Enabled()
		|| (local.x() < _args.list->width() - style::ConvertScale(kCircleZone))
		|| (std::abs(delta.y()) <= std::abs(delta.x()))) {
		return false;
	}
	const auto item = _args.itemAt(local.y());
	if (!item) {
		return false;
	}
	_selecting = !_args.selected(item);
	_initial = item->fullId();
	_toggled.clear();
	_last = local.y();
	_active = true;
	_args.toggle(item, _selecting);
	return true;
}

bool TouchSelection::active() const {
	return _active;
}

void TouchSelection::update(
		QPoint global,
		int visibleTop,
		int visibleBottom) {
	if (!_active || visibleTop >= visibleBottom) {
		return;
	}
	const auto till = std::clamp(
		_args.list->mapFromGlobal(global).y(),
		visibleTop,
		visibleBottom - 1);
	const auto size = style::ConvertScale(kStep);
	while (_last != till) {
		_last += std::clamp(till - _last, -size, size);
		step(_last);
	}
}

void TouchSelection::step(int y) {
	const auto item = _args.itemAt(y);
	if (!item) {
		return;
	}
	const auto id = item->fullId();
	const auto i = ranges::find(_toggled, id);
	if (id != _initial && i == end(_toggled)) {
		if (_args.selected(item) != _selecting) {
			_args.toggle(item, _selecting);
			if (_args.selected(item) == _selecting) {
				_toggled.push_back(id);
			}
		}
		return;
	}
	const auto keep = (id == _initial)
		? 0
		: int(i - begin(_toggled)) + 1;
	while (int(_toggled.size()) > keep) {
		const auto last = _toggled.back();
		_toggled.pop_back();
		if (const auto item = _args.resolve(last)) {
			_args.toggle(item, !_selecting);
		}
	}
}

int TouchSelection::ScrollZone() {
	return style::ConvertScale(kScrollZone);
}

bool TouchSelection::finish() {
	return base::take(_active);
}

} // namespace Tele::Mobile
