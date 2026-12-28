#pragma once

#include "base/timer.h"
#include "ui/basic_click_handlers.h"

namespace HistoryView {
class Element;
} // namespace HistoryView

namespace Tele::Mobile {

class MessageTap final {
public:
	MessageTap(Fn<void(QPoint)> single, Fn<void(QPoint)> twice);

	void begin(QPoint global);
	void end(QPoint global, bool wait);
	void cancel();

private:
	void waited();
	void flush();

	const Fn<void(QPoint)> _single;
	const Fn<void(QPoint)> _twice;
	base::Timer _timer;
	std::optional<QPoint> _pending;
	crl::time _due = 0;
	bool _second = false;

};

[[nodiscard]] bool WaitsForSecondTap(
	not_null<HistoryView::Element*> view,
	const ClickHandlerPtr &link);

} // namespace Tele::Mobile
