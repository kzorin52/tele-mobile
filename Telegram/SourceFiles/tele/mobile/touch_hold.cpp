#include "tele/mobile/touch_hold.h"

#include "base/timer.h"
#include "tele/mobile/mobile_mode.h"
#include "tele/mobile/touch_input.h"
#include "ui/effects/animations.h"
#include "ui/ui_touch_input.h"

#include <QtGui/QMouseEvent>
#include <QtGui/QTouchEvent>
#include <QtWidgets/QApplication>

namespace Tele::Mobile {
namespace {

constexpr auto kPressDelay = crl::time(120);
constexpr auto kPressDuration = crl::time(200);
constexpr auto kReleaseDuration = crl::time(200);
constexpr auto kPressShrink = 15;

struct Hold {
	const void *key = nullptr;
	float64 shrink = 0.;
	Fn<void()> repaint;
	base::Timer timer;
	Ui::Animations::Simple animation;
	bool pressed = false;
};

[[nodiscard]] Hold &Current() {
	static const auto result = new Hold();
	return *result;
}

[[nodiscard]] QWidget *PopupChildAt(QPoint global) {
	for (const auto widget : QApplication::topLevelWidgets()) {
		if (widget->windowType() != Qt::Popup
			|| !widget->isVisible()
			|| !widget->geometry().contains(global)) {
			continue;
		} else if (const auto child = widget->childAt(
				widget->mapFromGlobal(global))) {
			return child;
		}
	}
	return nullptr;
}

void SendMouse(
		not_null<QWidget*> widget,
		QEvent::Type type,
		QPoint global) {
	const auto move = (type == QEvent::MouseMove);
	const auto local = QPointF(widget->mapFromGlobal(global));
	auto e = QMouseEvent(
		type,
		local,
		local,
		QPointF(global),
		move ? Qt::NoButton : Qt::LeftButton,
		((type == QEvent::MouseButtonPress)
			? Qt::LeftButton
			: Qt::NoButton),
		Qt::NoModifier,
		Qt::MouseEventSynthesizedByApplication);
	QCoreApplication::sendEvent(widget, &e);
}

} // namespace

crl::time HoldTime() {
	return Enabled()
		? (kPressDelay + kPressDuration)
		: crl::time(QApplication::startDragTime());
}

void PressHold(const void *key, int width, Fn<void()> repaint) {
	if (!Enabled() || width <= 0) {
		return;
	}
	auto &hold = Current();
	hold.animation.stop();
	if (const auto was = base::take(hold.repaint)) {
		was();
	}
	hold.key = key;
	hold.shrink = std::min(
		style::ConvertScale(kPressShrink) / float64(width),
		0.1);
	hold.repaint = std::move(repaint);
	hold.pressed = false;
	hold.timer.setCallback([] {
		auto &hold = Current();
		hold.pressed = true;
		hold.animation.start([] {
			if (const auto repaint = Current().repaint) {
				repaint();
			}
		}, 0., 1., kPressDuration);
	});
	hold.timer.callOnce(kPressDelay);
}

void ReleaseHold() {
	auto &hold = Current();
	hold.timer.cancel();
	if (!base::take(hold.pressed)) {
		return;
	}
	const auto from = hold.animation.value(1.);
	hold.animation.stop();
	hold.animation.start([] {
		if (const auto repaint = Current().repaint) {
			repaint();
		}
	}, from, 0., kReleaseDuration, anim::easeOutCubic);
}

HeldTransform::HeldTransform(
		QPainter &p,
		const void *key,
		QRect rect,
		const QBrush &under) {
	const auto &hold = Current();
	if (hold.key != key) {
		return;
	}
	const auto progress = hold.animation.value(hold.pressed ? 1. : 0.);
	if (progress <= 0.) {
		return;
	}
	_p = &p;
	p.save();
	if (under.style() != Qt::NoBrush) {
		p.fillRect(rect, under);
	}
	const auto scale = 1. - hold.shrink * progress;
	const auto center = QRectF(rect).center();
	p.translate(center);
	p.scale(scale, scale);
	p.translate(-center);
}

HeldTransform::~HeldTransform() {
	if (_p) {
		_p->restore();
	}
}

void DragIntoPopup(not_null<QWidget*> popup, QPoint start) {
	struct State {
		QPointer<QWidget> over;
		bool moved = false;
	};
	const auto state = std::make_shared<State>();
	ForwardHeldTouch(popup, [=](not_null<QTouchEvent*> e) {
		if (e->points().isEmpty()) {
			return;
		}
		const auto global = e->points().front().globalPosition().toPoint();
		if (!state->moved
			&& ((global - start).manhattanLength()
				< QApplication::startDragDistance())) {
			return;
		}
		state->moved = true;
		const auto type = e->type();
		const auto now = QPointer<QWidget>(
			(type == QEvent::TouchCancel) ? nullptr : PopupChildAt(global));
		if (state->over != now) {
			if (const auto was = state->over.data()) {
				Ui::SendTouchLeave(was);
			}
			state->over = now;
		}
		if (now) {
			SendMouse(now, QEvent::MouseMove, global);
		}
		if (now && type == QEvent::TouchEnd) {
			SendMouse(now, QEvent::MouseButtonPress, global);
			if (now) {
				SendMouse(now, QEvent::MouseButtonRelease, global);
			}
		}
	});
}

} // namespace Tele::Mobile
