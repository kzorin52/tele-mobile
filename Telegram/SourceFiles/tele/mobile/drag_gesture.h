#pragma once

#include "tele/mobile/page_motion.h"
#include "ui/ui_touch_input.h"

namespace Tele::Mobile {

class DragGesture final {
public:
	void begin(QWidget *root, QPoint global, ulong time);
	[[nodiscard]] bool update(QPoint global, ulong time);
	[[nodiscard]] bool end(bool cancelled, ulong time);
	void forget();

	[[nodiscard]] bool active() const {
		return _drag.has_value();
	}

private:
	QPointer<QWidget> _root;
	QPoint _start;
	QPoint _origin;
	Ui::TouchVelocity _velocity;
	std::optional<Drag> _drag;
	bool _candidate = false;

};

} // namespace Tele::Mobile
