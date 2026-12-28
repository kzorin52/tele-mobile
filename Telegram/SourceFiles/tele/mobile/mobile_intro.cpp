#include "tele/mobile/mobile_intro.h"

#include "base/event_filter.h"
#include "tele/mobile/mobile_mode.h"
#include "ui/controls/swipe_handler.h"
#include "ui/controls/swipe_handler_data.h"
#include "ui/rp_widget.h"
#include "styles/style_chat.h"
#include "styles/style_intro.h"

#include <QtGui/QMouseEvent>
#include <QtWidgets/QApplication>

namespace Tele::Mobile {
namespace {

constexpr auto kBackDistance = 100;

enum class Drag {
	None,
	Pressed,
	Scroll,
	Back,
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
	void showBack(QPoint shift);
	[[nodiscard]] bool mouse(not_null<QMouseEvent*> e);

	const IntroDescriptor _d;
	Ui::Controls::SwipeBackResult _back;
	Drag _drag = Drag::None;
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

void Intro::showBack(QPoint shift) {
	if (!_back.callback) {
		_back = Ui::Controls::SetupSwipeBack(_d.widget, [] {
			return std::pair(
				st::historyForwardChooseBg->c,
				st::historyForwardChooseFg->c);
		});
	}
	const auto distance = style::ConvertScale(kBackDistance);
	_back.callback({
		.ratio = std::clamp(shift.x() / float64(distance), 0., 1.),
		.translation = -shift.x(),
	});
}

bool Intro::mouse(not_null<QMouseEvent*> e) {
	const auto position = e->globalPosition().toPoint();
	const auto shift = position - _start;
	switch (e->type()) {
	case QEvent::MouseButtonPress:
		_drag = Drag::Pressed;
		_start = position;
		_startScroll = *_d.scroll;
		return false;
	case QEvent::MouseMove:
		if (_drag == Drag::Pressed
			&& shift.manhattanLength() >= QApplication::startDragDistance()) {
			_drag = (std::abs(shift.y()) >= std::abs(shift.x()))
				? Drag::Scroll
				: (shift.x() > 0 && _d.hasBack())
				? Drag::Back
				: Drag::None;
		}
		if (_drag == Drag::Scroll) {
			scrollTo(_startScroll - shift.y());
		} else if (_drag == Drag::Back) {
			showBack(shift);
		}
		return (_drag == Drag::Scroll) || (_drag == Drag::Back);
	case QEvent::MouseButtonRelease: {
		const auto drag = std::exchange(_drag, Drag::None);
		_back = {};
		if (drag == Drag::Back
			&& shift.x() >= style::ConvertScale(kBackDistance)) {
			_d.back();
		}
		return (drag == Drag::Scroll) || (drag == Drag::Back);
	}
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
