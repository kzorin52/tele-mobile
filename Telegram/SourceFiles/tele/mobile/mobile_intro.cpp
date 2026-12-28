#include "tele/mobile/mobile_intro.h"

#include "base/event_filter.h"
#include "tele/mobile/mobile_mode.h"
#include "ui/rp_widget.h"
#include "styles/style_chat.h"
#include "styles/style_intro.h"

#include <QtGui/QMouseEvent>
#include <QtWidgets/QApplication>

namespace Tele::Mobile {
namespace {

enum class Move {
	None,
	Pressed,
	Scroll,
};

[[nodiscard]] int MinimalHeight() {
	return st::introStepTopMin + st::introHeight;
}

class Intro final {
public:
	explicit Intro(IntroDescriptor &&descriptor);

private:
	[[nodiscard]] int scrollMax() const;
	void scrollTo(int value);
	void revealFocused();
	[[nodiscard]] bool mouse(not_null<QMouseEvent*> e);

	const IntroDescriptor _d;
	Move _drag = Move::None;
	QPoint _start;
	int _startScroll = 0;

};

Intro::Intro(IntroDescriptor &&descriptor) : _d(std::move(descriptor)) {
	_d.widget->sizeValue(
	) | rpl::on_next([=] {
		crl::on_main(_d.widget, [=] { revealFocused(); });
	}, _d.widget->lifetime());

	base::install_event_filter(_d.widget, [=](not_null<QEvent*> e) {
		const auto type = e->type();
		const auto handled = (type == QEvent::MouseButtonPress
			|| type == QEvent::MouseMove
			|| type == QEvent::MouseButtonRelease)
			&& mouse(static_cast<QMouseEvent*>(e.get()));
		return handled
			? base::EventFilterResult::Cancel
			: base::EventFilterResult::Continue;
	});
}

int Intro::scrollMax() const {
	return std::max(MinimalHeight() - _d.widget->height(), 0);
}

void Intro::scrollTo(int value) {
	const auto scroll = std::clamp(value, 0, scrollMax());
	if (*_d.scroll != scroll) {
		*_d.scroll = scroll;
		_d.relayout();
	}
}

void Intro::revealFocused() {
	const auto focused = QApplication::focusWidget();
	if (!focused
		|| !_d.widget->isAncestorOf(focused)
		|| !focused->testAttribute(Qt::WA_InputMethodEnabled)) {
		scrollTo(*_d.scroll);
		return;
	}
	const auto skip = st::introSettingsSkip;
	const auto now = *_d.scroll;
	const auto top = focused->mapTo(_d.widget, QPoint()).y() + now;
	const auto bottom = _d.top()
		+ now
		+ st::introNextTop
		+ st::introNextButton.height;
	scrollTo(std::min(
		std::max(bottom + skip - _d.widget->height(), 0),
		std::max(top - skip, 0)));
}

bool Intro::mouse(not_null<QMouseEvent*> e) {
	const auto position = e->globalPosition().toPoint();
	const auto shift = position - _start;
	switch (e->type()) {
	case QEvent::MouseButtonPress:
		_drag = Move::Pressed;
		_start = position;
		_startScroll = *_d.scroll;
		return false;
	case QEvent::MouseMove:
		if (_drag == Move::Pressed
			&& shift.manhattanLength() >= QApplication::startDragDistance()) {
			_drag = (std::abs(shift.y()) >= std::abs(shift.x()))
				? Move::Scroll
				: Move::None;
		}
		if (_drag == Move::Scroll) {
			scrollTo(_startScroll - shift.y());
		}
		return (_drag == Move::Scroll);
	case QEvent::MouseButtonRelease:
		return std::exchange(_drag, Move::None) == Move::Scroll;
	default: return false;
	}
}

} // namespace

QRect IntroStepGeometry(QSize size, int scroll) {
	return Enabled()
		? QRect(
			0,
			-scroll,
			size.width(),
			std::max(size.height(), MinimalHeight()))
		: QRect(QPoint(), size);
}

void SetupIntro(IntroDescriptor &&descriptor) {
	if (Enabled()) {
		const auto widget = descriptor.widget;
		widget->lifetime().make_state<Intro>(std::move(descriptor));
	}
}

} // namespace Tele::Mobile
