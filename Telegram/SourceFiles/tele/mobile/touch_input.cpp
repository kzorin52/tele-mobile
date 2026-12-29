#include "tele/mobile/touch_input.h"

#include "base/timer.h"
#include "tele/mobile/drag_gesture.h"
#include "tele/mobile/mobile_mode.h"
#include "tele/mobile/mobile_window.h"
#include "tele/mobile/reveal_input.h"
#include "tele/mobile/touch_hold.h"
#include "ui/abstract_button.h"
#include "ui/controls/send_button.h"
#include "ui/effects/animations.h"
#include "ui/ui_phone_mode.h"
#include "ui/ui_touch_input.h"
#include "ui/widgets/continuous_sliders.h"
#include "ui/widgets/elastic_scroll.h"
#include "ui/widgets/fields/input_field.h"
#include "ui/widgets/scroll_area.h"
#include "styles/style_mobile_touch.h"

#include <QtGui/QTouchEvent>
#include <QtGui/QWindow>
#include <QtWidgets/QApplication>
#include <QtWidgets/QLineEdit>
#include <QtWidgets/QTextEdit>

#include <private/qeventpoint_p.h>
#include <private/qguiapplication_p.h>
#include <private/qpointingdevice_p.h>

namespace Tele::Mobile {
namespace {

constexpr auto kToTopDuration = crl::time(400);

struct Candidate {
	QWidget *button = nullptr;
	QPoint global;
	int distance = 0;
};

void ForgetLostPoints(not_null<QTouchEvent*> e) {
	const auto device = QPointingDevicePrivate::get(
		const_cast<QPointingDevice*>(e->pointingDevice()));
	const auto ids = device->activePoints.keys();
	for (const auto id : ids) {
		if (!e->pointById(id)) {
			device->removePointById(id);
		}
	}
}

[[nodiscard]] QWidget *RootOf(not_null<QWindow*> window) {
	for (const auto widget : QApplication::topLevelWidgets()) {
		if (widget->windowHandle() == window) {
			return widget;
		}
	}
	return nullptr;
}

[[nodiscard]] std::vector<QPointer<QWidget>> VisiblePopups() {
	auto result = std::vector<QPointer<QWidget>>();
	if (QApplication::activePopupWidget()) {
		for (const auto widget : QApplication::topLevelWidgets()) {
			if (widget->windowType() == Qt::Popup && widget->isVisible()) {
				result.push_back(widget);
			}
		}
	}
	return result;
}

template <typename Type>
[[nodiscard]] Type *FindAround(QWidget *widget) {
	for (; widget; widget = widget->parentWidget()) {
		if (const auto result = dynamic_cast<Type*>(widget)) {
			return result;
		} else if (widget->isWindow()) {
			break;
		}
	}
	return nullptr;
}

void FindNearest(
		not_null<QWidget*> parent,
		QPoint point,
		Candidate &nearest) {
	const auto size = st::mobileTouchTarget;
	const auto reach = QMargins(size, size, size, size) / 2;
	for (const auto child : parent->children()) {
		if (!child->isWidgetType()) {
			continue;
		}
		const auto widget = static_cast<QWidget*>(child);
		if (widget->isWindow()
			|| widget->isHidden()
			|| !widget->isEnabled()
			|| widget->testAttribute(Qt::WA_TransparentForMouseEvents)
			|| !widget->geometry().marginsAdded(reach).contains(point)) {
			continue;
		}
		const auto local = point - widget->pos();
		if (const auto button = dynamic_cast<Ui::AbstractButton*>(widget)) {
			const auto inner = button->rect().marginsRemoved(
				button->getMargins());
			const auto addx = std::max(size - inner.width(), 0) / 2;
			const auto addy = std::max(size - inner.height(), 0) / 2;
			const auto zone = inner.marginsAdded({ addx, addy, addx, addy });
			if (!inner.isEmpty() && zone.contains(local)) {
				const auto inside = QPoint(
					std::clamp(local.x(), inner.left(), inner.right()),
					std::clamp(local.y(), inner.top(), inner.bottom()));
				const auto distance = (local - inside).manhattanLength();
				if (!nearest.button || distance < nearest.distance) {
					nearest = {
						.button = button,
						.global = button->mapToGlobal(inside),
						.distance = distance,
					};
				}
			}
		}
		FindNearest(widget, local, nearest);
	}
}

[[nodiscard]] QPoint TouchShift(not_null<QWidget*> root, QPoint global) {
	const auto under = root->childAt(root->mapFromGlobal(global));
	if (root->windowType() == Qt::Popup
		|| FindAround<Ui::AbstractButton>(under)
		|| FindAround<Ui::ContinuousSlider>(under)) {
		return {};
	}
	auto nearest = Candidate();
	FindNearest(root, root->mapFromGlobal(global), nearest);
	if (!nearest.button) {
		return {};
	}
	const auto reached = root->childAt(root->mapFromGlobal(nearest.global));
	return (reached
		&& (reached == nearest.button
			|| nearest.button->isAncestorOf(reached)))
		? (nearest.global - global)
		: QPoint();
}

[[nodiscard]] bool TextInputAround(QWidget *widget) {
	return FindAround<Ui::InputField>(widget)
		|| FindAround<QTextEdit>(widget);
}

[[nodiscard]] bool KeepsRecording(QWidget *widget) {
	const auto send = FindAround<Ui::SendButton>(widget);
	return send
		&& (send->type() == Ui::SendButton::Type::Record
			|| send->type() == Ui::SendButton::Type::Round);
}

[[nodiscard]] bool KeepsHold(QWidget *widget) {
	return TextInputAround(widget)
		|| FindAround<QLineEdit>(widget)
		|| KeepsRecording(widget);
}

[[nodiscard]] bool TakesText(QWidget *widget) {
	return widget
		&& widget->testAttribute(Qt::WA_InputMethodEnabled)
		&& widget->inputMethodQuery(Qt::ImEnabled).toBool();
}

[[nodiscard]] bool DragDismissesInput(
		not_null<QWidget*> window,
		QPoint from,
		QPoint now) {
	const auto focused = QApplication::focusWidget();
	if (!TakesText(focused)) {
		return false;
	}
	const auto belowDrag = focused->mapToGlobal(QPoint()).y() > from.y();
	const auto covered = Ui::PhoneInsets().bottom();
	const auto bottom = window->mapToGlobal(QPoint(0, window->height())).y();
	return !belowDrag
		|| (covered >= st::mobileKeyboardMinimum
			&& now.y() >= bottom - covered);
}

[[nodiscard]] bool ScrollsUnder(QWidget *widget) {
	return widget
		&& !TextInputAround(widget)
		&& (FindAround<Ui::ElasticScroll>(widget)
			|| FindAround<Ui::ScrollArea>(widget));
}

template <typename Scroll>
[[nodiscard]] bool AnimateToTop(
		Ui::Animations::Simple &animation,
		QWidget *under) {
	const auto scroll = FindAround<Scroll>(under);
	if (!scroll || scroll->scrollTop() <= 0) {
		return false;
	}
	const auto from = std::min(scroll->scrollTop(), 3 * scroll->height());
	animation.start(crl::guard(scroll, [=, &animation] {
		const auto value = animation.value(0.);
		const auto whole = qRound(value);
		scroll->scrollToY(whole);
		if constexpr (std::is_same_v<Scroll, Ui::ElasticScroll>) {
			scroll->showRemainder(value - whole);
		}
	}), from, 0., kToTopDuration, anim::easeOutQuint);
	return true;
}

void AnimateWindowToTop(
		Ui::Animations::Simple &animation,
		not_null<QWidget*> root) {
	const auto under = root->childAt(root->width() / 2, root->height() / 2);
	if (!AnimateToTop<Ui::ElasticScroll>(animation, under)) {
		[[maybe_unused]] const auto done = AnimateToTop<Ui::ScrollArea>(
			animation,
			under);
	}
}

class Input final {
public:
	Input();

	[[nodiscard]] static Input &Instance();

	[[nodiscard]] bool filter(
		not_null<QWindow*> window,
		not_null<QEvent*> e);
	[[nodiscard]] QPoint lastTouch() const {
		return _lastTouch;
	}
	void forwardHeld(
		not_null<QWidget*> widget,
		Fn<void(not_null<QTouchEvent*>)> handler);
	void scrollToTop(not_null<QWidget*> window);

private:
	[[nodiscard]] bool touch(
		not_null<QWindow*> window,
		not_null<QTouchEvent*> e);
	[[nodiscard]] bool mouse(
		not_null<QWindow*> window,
		not_null<QMouseEvent*> e);
	[[nodiscard]] bool dragged(
		not_null<QWindow*> window,
		not_null<QTouchEvent*> e);
	void takeTouch(
		not_null<QWindow*> window,
		not_null<QTouchEvent*> e);
	void checkDismiss(not_null<QWindow*> window, QPoint global);
	void hold();
	void followPopup();
	void dropPress(QWidget *pressed);
	[[nodiscard]] bool openedByTouch(not_null<QWindow*> window) const;
	void finished(not_null<QWindow*> window);
	void moveCursor(std::optional<QPoint> global);

	base::Timer _holdTimer;
	QPointer<QWindow> _holdWindow;
	QPointer<QWidget> _holdUnder;
	QPoint _holdStart;
	bool _swallow = false;

	DragGesture _drag;
	bool _cancelling = false;
	bool _dragTook = false;

	int _touchId = -1;
	bool _touching = false;
	bool _mayDismiss = false;
	bool _statusTap = false;
	Ui::Animations::Simple _toTop;
	QPointer<QWidget> _heldBy;
	std::vector<QPointer<QWidget>> _popups;
	Fn<void(not_null<QTouchEvent*>)> _held;
	bool _heldPasses = false;
	QPoint _touchStart;
	QPoint _lastTouch;
	QPointer<QWidget> _touchUnder;
	QPoint _shift;

};

Input::Input() : _holdTimer([=] { hold(); }) {
	StartRevealInput();
}

bool Input::openedByTouch(not_null<QWindow*> window) const {
	const auto root = RootOf(window);
	return root
		&& (root->windowType() == Qt::Popup)
		&& !ranges::contains(_popups, root, &QPointer<QWidget>::data);
}

Input &Input::Instance() {
	static const auto result = new Input();
	return *result;
}

void Input::forwardHeld(
		not_null<QWidget*> widget,
		Fn<void(not_null<QTouchEvent*>)> handler) {
	if (_touching) {
		_heldBy = widget.get();
		_held = std::move(handler);
		_heldPasses = false;
	}
}

bool Input::filter(not_null<QWindow*> window, not_null<QEvent*> e) {
	switch (e->type()) {
	case QEvent::TouchBegin:
	case QEvent::TouchUpdate:
	case QEvent::TouchEnd:
	case QEvent::TouchCancel: {
		const auto event = static_cast<QTouchEvent*>(e.get());
		const auto device = event->pointingDevice();
		if (device
			&& device->type() == QInputDevice::DeviceType::TouchScreen) {
			return touch(window, event);
		}
	} break;

	case QEvent::MouseButtonPress:
	case QEvent::MouseButtonRelease:
	case QEvent::MouseMove:
	case QEvent::MouseButtonDblClick: {
		const auto event = static_cast<QMouseEvent*>(e.get());
		if (event->type() == QEvent::MouseButtonRelease) {
			ReleaseHold();
		}
		return (event->source() == Qt::MouseEventSynthesizedByQt)
			&& (openedByTouch(window) || mouse(window, event));
	} break;

	default: break;
	}
	return false;
}

bool Input::touch(not_null<QWindow*> window, not_null<QTouchEvent*> e) {
	if (_cancelling) {
		return false;
	}
	const auto type = e->type();
	if (type == QEvent::TouchBegin) {
		ForgetLostPoints(e);
	}
	if (type == QEvent::TouchBegin
		&& e->pointCount() > 0
		&& !std::exchange(_touching, true)) {
		_held = nullptr;
		_swallow = false;
		_toTop.stop();
		_popups = VisiblePopups();
		_touchId = e->point(0).id();
		const auto root = RootOf(window);
		_shift = root
			? TouchShift(root, e->point(0).globalPosition().toPoint())
			: QPoint();
		_touchStart = e->point(0).globalPosition().toPoint();
		_touchUnder = root
			? root->childAt(root->mapFromGlobal(_touchStart))
			: nullptr;
		_mayDismiss = ScrollsUnder(_touchUnder);
		_statusTap = root
			&& (root->windowType() != Qt::Popup)
			&& (root->mapFromGlobal(_touchStart).y() < SafeInsets().top());
	}
	for (auto i = 0; i != int(e->pointCount()); ++i) {
		auto &point = e->point(i);
		if (point.state() == QEventPoint::State::Pressed) {
			QMutableEventPoint::setTarget(point, nullptr);
		}
		if (point.id() != _touchId) {
			continue;
		}
		if (!_shift.isNull()) {
			const auto shift = QPointF(_shift);
			QMutableEventPoint::setPosition(point, point.position() + shift);
			QMutableEventPoint::setScenePosition(
				point,
				point.scenePosition() + shift);
			QMutableEventPoint::setGlobalPosition(
				point,
				point.globalPosition() + shift);
		}
		const auto global = point.globalPosition().toPoint();
		_lastTouch = global;
		moveCursor(global);
		checkDismiss(window, global);
		if ((global - _touchStart).manhattanLength()
			>= QApplication::startDragDistance()) {
			_statusTap = false;
			ReleaseHold();
		}
	}
	const auto end = (type == QEvent::TouchEnd)
		|| (type == QEvent::TouchCancel);
	if (type == QEvent::TouchUpdate) {
		followPopup();
	}
	const auto held = end ? base::take(_held) : _held;
	if (held && _heldBy) {
		held(e);
	}
	if (end) {
		ReleaseHold();
		if (type == QEvent::TouchEnd && _statusTap) {
			if (const auto root = RootOf(window)) {
				scrollToTop(root);
			}
		}
		_statusTap = false;
		_touching = false;
		crl::on_main([=, weak = QPointer<QWindow>(window.get())] {
			if (const auto strong = weak.data(); strong && !_touching) {
				finished(strong);
			}
		});
	}
	return (held && !_heldPasses)
		|| openedByTouch(window)
		|| dragged(window, e);
}

bool Input::dragged(not_null<QWindow*> window, not_null<QTouchEvent*> e) {
	const auto type = e->type();
	const auto point = e->pointById(_touchId);
	const auto time = ulong(e->timestamp());
	if (type == QEvent::TouchBegin) {
		const auto root = RootOf(window);
		const auto allowed = root
			&& (root->windowType() != Qt::Popup)
			&& (e->pointCount() == 1)
			&& !KeepsRecording(_touchUnder);
		_drag.begin(allowed ? root : nullptr, _touchStart, time);
		_dragTook = _drag.active();
	} else if (type != QEvent::TouchUpdate) {
		(void)_drag.end(type == QEvent::TouchCancel, time);
	} else if (_drag.active()
		&& (!point || point->state() == QEventPoint::State::Released)) {
		(void)_drag.end(false, time);
	} else if (!_dragTook
		&& (_held
			|| _swallow
			|| e->pointCount() > 1
			|| QApplication::activePopupWidget())) {
		_drag.forget();
	} else if (point
		&& _drag.update(point->globalPosition().toPoint(), time)
		&& !_dragTook) {
		_dragTook = true;
		takeTouch(window, e);
	}
	if (_dragTook) {
		e->accept();
	}
	return _dragTook;
}

void Input::takeTouch(
		not_null<QWindow*> window,
		not_null<QTouchEvent*> e) {
	_holdTimer.cancel();
	auto cancel = QTouchEvent(
		QEvent::TouchCancel,
		e->pointingDevice(),
		e->modifiers());
	_cancelling = true;
	QCoreApplication::sendEvent(window, &cancel);
	_cancelling = false;
	const auto button = FindAround<Ui::AbstractButton>(_touchUnder);
	dropPress(button ? button : _touchUnder.data());
}

void Input::scrollToTop(not_null<QWidget*> window) {
	AnimateWindowToTop(_toTop, window);
}

void Input::checkDismiss(not_null<QWindow*> window, QPoint global) {
	const auto delta = global - _touchStart;
	if (!_mayDismiss
		|| std::abs(delta.y()) < QApplication::startDragDistance()
		|| std::abs(delta.y()) <= std::abs(delta.x())) {
		return;
	}
	const auto root = RootOf(window);
	if (root && DragDismissesInput(root, _touchStart, global)) {
		_mayDismiss = false;
		crl::on_main(DismissInput);
	}
}

bool Input::mouse(not_null<QWindow*> window, not_null<QMouseEvent*> e) {
	const auto type = e->type();
	const auto global = e->globalPosition().toPoint();
	if (type == QEvent::MouseButtonPress) {
		_swallow = false;
		const auto root = RootOf(window);
		_holdWindow = window.get();
		_holdUnder = root
			? root->childAt(root->mapFromGlobal(global))
			: nullptr;
		_holdStart = global;
		_holdTimer.callOnce(HoldTime());
		return false;
	} else if (type == QEvent::MouseButtonRelease) {
		_holdTimer.cancel();
		return base::take(_swallow);
	} else if ((global - _holdStart).manhattanLength()
		>= QApplication::startDragDistance()) {
		_holdTimer.cancel();
	}
	return _swallow;
}

void Input::hold() {
	const auto window = _holdWindow.data();
	const auto root = window ? RootOf(window) : nullptr;
	if (!root || root->windowType() == Qt::Popup) {
		return;
	}
	const auto under = root->childAt(root->mapFromGlobal(_holdStart));
	const auto was = _holdUnder.data();
	const auto same = was
		&& under
		&& (was == under
			|| was->isAncestorOf(under)
			|| under->isAncestorOf(was));
	if (!same || KeepsHold(was) || KeepsHold(under)) {
		return;
	}
	const auto button = FindAround<Ui::AbstractButton>(under);
	const auto pressed = QPointer<QWidget>(button ? button : under);
	const auto held = Ui::SendTouchHold(root, _holdStart);
	ReleaseHold();
	if (held) {
		dropPress(pressed.data());
	}
}

void Input::followPopup() {
	const auto popup = QApplication::activePopupWidget();
	if (!popup
		|| _held
		|| _dragTook
		|| ranges::contains(_popups, popup, &QPointer<QWidget>::data)) {
		return;
	}
	DragIntoPopup(popup, _touchStart);
	_heldPasses = true;
	if (!_swallow) {
		if (const auto button = FindAround<Ui::AbstractButton>(_touchUnder)) {
			dropPress(button);
		}
	}
}

void Input::dropPress(QWidget *pressed) {
	_swallow = true;
	if (!pressed) {
		return;
	}
	const auto weak = QPointer<QWidget>(pressed);
	const auto far = QPointF(-QWIDGETSIZE_MAX, -QWIDGETSIZE_MAX);
	const auto send = [&](
			QEvent::Type type,
			Qt::MouseButton button,
			Qt::MouseButtons buttons) {
		auto e = QMouseEvent(
			type,
			far,
			far,
			far,
			button,
			buttons,
			Qt::NoModifier,
			Qt::MouseEventSynthesizedByApplication);
		QCoreApplication::sendEvent(pressed, &e);
	};
	if (dynamic_cast<Ui::AbstractButton*>(pressed)) {
		send(QEvent::MouseMove, Qt::NoButton, Qt::LeftButton);
	}
	if (weak) {
		send(QEvent::MouseButtonRelease, Qt::LeftButton, Qt::NoButton);
	}
}

void Input::finished(not_null<QWindow*> window) {
	moveCursor(std::nullopt);
	auto e = QEvent(QEvent::Leave);
	QCoreApplication::sendEvent(window, &e);
	if (!QApplication::activePopupWidget()) {
		return;
	}
	for (auto under = base::take(_touchUnder); under;) {
		const auto parent = QPointer<QWidget>(under->isWindow()
			? nullptr
			: under->parentWidget());
		Ui::SendTouchLeave(under.data());
		under = parent;
	}
}

void Input::moveCursor(std::optional<QPoint> global) {
#ifdef DESKTOP_APP_MOBILE
	if (global) {
		QGuiApplicationPrivate::lastCursorPosition = QPointF(*global);
	} else {
		QGuiApplicationPrivate::lastCursorPosition.reset();
	}
#endif // DESKTOP_APP_MOBILE
}

} // namespace

void DismissInput() {
	const auto focused = QApplication::focusWidget();
	if (TakesText(focused)) {
		focused->clearFocus();
	}
}

QPoint LastTouchPosition() {
	return Input::Instance().lastTouch();
}

void ScrollToTop(not_null<QWidget*> window) {
	Input::Instance().scrollToTop(window);
}

void ForwardHeldTouch(
		not_null<QWidget*> widget,
		Fn<void(not_null<QTouchEvent*>)> handler) {
	Input::Instance().forwardHeld(widget, std::move(handler));
}

bool FilterTouch(not_null<QObject*> object, not_null<QEvent*> e) {
	if (!Enabled() || !object->isWindowType()) {
		return false;
	}
	return Input::Instance().filter(static_cast<QWindow*>(object.get()), e);
}

} // namespace Tele::Mobile
