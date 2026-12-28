#include "tele/mobile/touch_input.h"

#include "base/timer.h"
#include "tele/mobile/mobile_mode.h"
#include "ui/abstract_button.h"
#include "ui/controls/send_button.h"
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

#include <private/qeventpoint_p.h>
#include <private/qguiapplication_p.h>
#include <private/qpointingdevice_p.h>

namespace Tele::Mobile {
namespace {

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

[[nodiscard]] bool KeepsHold(QWidget *widget) {
	if (FindAround<Ui::InputField>(widget) || FindAround<QLineEdit>(widget)) {
		return true;
	}
	const auto send = FindAround<Ui::SendButton>(widget);
	return send
		&& (send->type() == Ui::SendButton::Type::Record
			|| send->type() == Ui::SendButton::Type::Round);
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
		&& !FindAround<Ui::InputField>(widget)
		&& (FindAround<Ui::ElasticScroll>(widget)
			|| FindAround<Ui::ScrollArea>(widget));
}

class Input final {
public:
	Input();

	[[nodiscard]] static Input &Instance();

	[[nodiscard]] bool filter(
		not_null<QWindow*> window,
		not_null<QEvent*> e);
	void forwardHeld(
		not_null<QWidget*> widget,
		Fn<void(not_null<QTouchEvent*>)> handler);

private:
	[[nodiscard]] bool touch(
		not_null<QWindow*> window,
		not_null<QTouchEvent*> e);
	[[nodiscard]] bool mouse(
		not_null<QWindow*> window,
		not_null<QMouseEvent*> e);
	void checkDismiss(not_null<QWindow*> window, QPoint global);
	void hold();
	void dropPress(QWidget *pressed);
	[[nodiscard]] bool openedByTouch(not_null<QWindow*> window) const;
	void finished(not_null<QWindow*> window);
	void moveCursor(std::optional<QPoint> global);

	base::Timer _holdTimer;
	QPointer<QWindow> _holdWindow;
	QPoint _holdStart;
	bool _swallow = false;

	int _touchId = -1;
	bool _touching = false;
	bool _mayDismiss = false;
	QPointer<QWidget> _heldBy;
	std::vector<QPointer<QWidget>> _popups;
	Fn<void(not_null<QTouchEvent*>)> _held;
	QPoint _touchStart;
	QPointer<QWidget> _touchUnder;
	QPoint _shift;

};

Input::Input() : _holdTimer([=] { hold(); }) {
}

bool Input::openedByTouch(not_null<QWindow*> window) const {
	const auto root = RootOf(window);
	return root
		&& (root->windowType() == Qt::Popup)
		&& !ranges::contains(_popups, root, &QPointer<QWidget>::data);
}

Input &Input::Instance() {
	static auto result = Input();
	return result;
}

void Input::forwardHeld(
		not_null<QWidget*> widget,
		Fn<void(not_null<QTouchEvent*>)> handler) {
	if (_touching) {
		_heldBy = widget.get();
		_held = std::move(handler);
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
		return (event->source() == Qt::MouseEventSynthesizedByQt)
			&& (openedByTouch(window) || mouse(window, event));
	} break;

	default: break;
	}
	return false;
}

bool Input::touch(not_null<QWindow*> window, not_null<QTouchEvent*> e) {
	const auto type = e->type();
	if (type == QEvent::TouchBegin) {
		ForgetLostPoints(e);
	}
	if (type == QEvent::TouchBegin
		&& e->pointCount() > 0
		&& !std::exchange(_touching, true)) {
		_held = nullptr;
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
		moveCursor(global);
		checkDismiss(window, global);
	}
	const auto end = (type == QEvent::TouchEnd)
		|| (type == QEvent::TouchCancel);
	const auto held = end ? base::take(_held) : _held;
	if (held && _heldBy) {
		held(e);
	}
	if (end) {
		_touching = false;
		crl::on_main([=, weak = QPointer<QWindow>(window.get())] {
			if (const auto strong = weak.data(); strong && !_touching) {
				finished(strong);
			}
		});
	}
	return held || openedByTouch(window);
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
		_holdWindow = window.get();
		_holdStart = global;
		_holdTimer.callOnce(QApplication::startDragTime());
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
	if (!under || KeepsHold(under)) {
		return;
	}
	const auto button = FindAround<Ui::AbstractButton>(under);
	const auto pressed = QPointer<QWidget>(button ? button : under);
	if (Ui::SendTouchHold(root, _holdStart)) {
		dropPress(pressed.data());
	}
}

void Input::dropPress(QWidget *pressed) {
	_swallow = true;
	if (!pressed) {
		return;
	}
	const auto far = QPointF(-QWIDGETSIZE_MAX, -QWIDGETSIZE_MAX);
	auto e = QMouseEvent(
		QEvent::MouseButtonRelease,
		far,
		far,
		far,
		Qt::LeftButton,
		Qt::NoButton,
		Qt::NoModifier,
		Qt::MouseEventSynthesizedByApplication);
	QCoreApplication::sendEvent(pressed, &e);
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
#ifdef Q_OS_IOS
	if (global) {
		QGuiApplicationPrivate::lastCursorPosition = QPointF(*global);
	} else {
		QGuiApplicationPrivate::lastCursorPosition.reset();
	}
#endif // Q_OS_IOS
}

} // namespace

void DismissInput() {
	const auto focused = QApplication::focusWidget();
	if (TakesText(focused)) {
		focused->clearFocus();
	}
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
