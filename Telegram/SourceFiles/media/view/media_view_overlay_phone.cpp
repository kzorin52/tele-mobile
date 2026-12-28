#include "media/view/media_view_overlay_widget.h"

#include "base/platform/base_platform_haptic.h"
#include "media/view/media_view_recognition_translation.h"
#include "tele/mobile/mobile_window.h"
#include "ui/ui_phone_mode.h"
#include "ui/widgets/popup_menu.h"
#include "ui/widgets/rp_window.h"
#include "styles/style_media_view.h"
#include "styles/style_widgets.h"

#include <QtWidgets/QApplication>

namespace Media::View {
namespace {

constexpr auto kMaxPinchScale = 8.;
constexpr auto kDoubleTapScale = 2.5;

[[nodiscard]] QPointF PinchCenter(not_null<QTouchEvent*> e) {
	return (e->point(0).position() + e->point(1).position()) / 2.;
}

[[nodiscard]] float64 PinchDistance(not_null<QTouchEvent*> e) {
	const auto delta = e->point(0).position() - e->point(1).position();
	return std::max(std::hypot(delta.x(), delta.y()), 1.);
}

} // namespace

void OverlayWidget::setupPhone() {
	if (!Ui::PhoneMode()) {
		return;
	}
	const auto strip = Ui::CreateChild<Ui::RpWidget>(_body.get());
	strip->paintRequest() | rpl::on_next([=](QRect clip) {
		auto p = QPainter(strip);
		p.setCompositionMode(QPainter::CompositionMode_Source);
		p.fillRect(clip, _fullScreenVideo
			? st::mediaviewVideoBg
			: st::mediaviewBg);
	}, strip->lifetime());
	strip->show();

	rpl::combine(
		_body->sizeValue(),
		Ui::PhoneInsetsValue()
	) | rpl::on_next([=](QSize size, QMargins) {
		const auto surface = phoneSurfaceRect(size);
		strip->setGeometry(
			0,
			surface.height(),
			size.width(),
			size.height() - surface.height());
		_widget->setGeometry(surface);
		updateControlsGeometry();
	}, lifetime());
}

QRect OverlayWidget::phoneSurfaceRect(QSize body) const {
	if (!Ui::PhoneMode()) {
		return QRect(QPoint(), body);
	}
	const auto bottom = (_stories || _videoStream)
		? Ui::PhoneInsets().bottom()
		: Tele::Mobile::SafeInsets().bottom();
	return QRect(0, 0, body.width(), std::max(body.height() - bottom, 0));
}

int OverlayWidget::bottomControlsTop() const {
	return Ui::PhoneMode()
		? (height() - st::mediaviewIconSize.height())
		: height();
}

void OverlayWidget::shiftPhoneFooter() {
	if (!Ui::PhoneMode()) {
		return;
	}
	const auto insets = Tele::Mobile::SafeInsets();
	for (const auto rect : {
		&_moreNav, &_moreNavOver, &_moreNavIcon,
		&_rotateNav, &_rotateNavOver, &_rotateNavIcon,
		&_shareNav, &_shareNavOver, &_shareNavIcon,
		&_saveNav, &_saveNavOver, &_saveNavIcon,
		&_drawNav, &_drawNavOver, &_drawNavIcon,
		&_recognizeNav, &_recognizeNavOver, &_recognizeNavIcon,
	}) {
		rect->translate(-insets.right(), 0);
	}
	for (const auto rect : {
		&_nameNav, &_separatorNav, &_dateNav, &_headerNav,
	}) {
		rect->translate(insets.left(), 0);
	}
}

bool OverlayWidget::phoneTouches() const {
	return Ui::PhoneMode()
		&& !_stories
		&& !_videoStream
		&& !_themePreviewShown;
}

bool OverlayWidget::phoneZoomed() const {
	return (_w > width()) || (_h > _maxUsedHeight);
}

void OverlayWidget::animatePhoneContent(Fn<void()> change) {
	const auto was = contentGeometry();
	change();
	_oldGeometry = was;
	_geometryAnimation.stop();
	_geometryAnimation.start(
		[=] { update(); },
		0.,
		1.,
		st::widgetFadeDuration,
		anim::easeOutCirc);
	update();
}

void OverlayWidget::togglePhoneControls() {
	if (_controlsState == ControlsShown
		|| _controlsState == ControlsShowing) {
		_controlsHideTimer.cancel();
		hideControls(true);
	} else {
		activateControls();
	}
}

void OverlayWidget::phoneTap(QPoint position) {
	const auto now = crl::now();
	const auto shown = (_controlsState == ControlsShown)
		|| (_controlsState == ControlsShowing);
	updateOver(position);
	const auto plain = !ClickHandler::getActive()
		&& (_over == Over::None || _over == Over::Video)
		&& !_showRecognitionResults
		&& !_translation->active();
	const auto repeated = _phoneTapTime
		&& (now - _phoneTapTime < QApplication::doubleClickInterval())
		&& ((position - _phoneTapPosition).manhattanLength()
			< st::mediaviewDeltaFromLastAction);
	_phoneTapTime = 0;
	if (shown && !plain) {
		const auto weak = base::make_weak(_widget);
		handleMousePress(position, Qt::LeftButton);
		if (weak) {
			handleMouseRelease(position, Qt::LeftButton);
		}
		return;
	}
	togglePhoneControls();
	if (repeated && !_fullScreenVideo && _w > 0 && _h > 0) {
		animatePhoneContent([=] {
			if (phoneZoomed()) {
				resizeContentByScreenSize();
			} else {
				scalePhoneContent(finalContentRect(), kDoubleTapScale, position, position);
				snapXY();
			}
		});
	} else {
		_phoneTapTime = now;
		_phoneTapPosition = position;
	}
}

void OverlayWidget::scalePhoneContent(
		QRect from,
		float64 scale,
		QPointF anchorFrom,
		QPointF anchorTo) {
	const auto topLeft = anchorTo
		- (anchorFrom - QPointF(from.topLeft())) * scale;
	_x = int(base::SafeRound(topLeft.x()));
	_y = int(base::SafeRound(topLeft.y()));
	_w = std::max(int(base::SafeRound(from.width() * scale)), 1);
	_h = std::max(int(base::SafeRound(from.height() * scale)), 1);
}

void OverlayWidget::finishPhoneDrag(QPoint shift) {
	const auto horizontal = std::abs(shift.x()) > std::abs(shift.y());
	if (_phoneDragZoomed) {
		return;
	} else if (!horizontal
		&& !_fullScreenVideo
		&& std::abs(shift.y()) > st::mediaviewSwipeDistance) {
		close();
		return;
	} else if (horizontal
		&& std::abs(shift.x()) > st::mediaviewSwipeDistance
		&& moveToNext(shift.x() > 0 ? -1 : 1)) {
		return;
	}
	animatePhoneContent([=] { resizeContentByScreenSize(); });
}

void OverlayWidget::handlePhoneTouch(not_null<QTouchEvent*> e) {
	const auto type = e->type();
	const auto position = (e->pointCount() > 0)
		? _widget->mapFromGlobal(e->point(0).globalPosition().toPoint())
		: _phoneStart;
	if (type == QEvent::TouchBegin) {
		_touchTimer.callOnce(QApplication::startDragTime());
		_touchPress = true;
		_touchMove = _touchRightButton = false;
		_phonePinchDistance = 0.;
		_phoneStart = position;
		_touchStart = _widget->mapToGlobal(position);
		_phoneStartRect = finalContentRect();
		_phoneDragZoomed = phoneZoomed();
	} else if (!_touchPress) {
		return;
	} else if (type == QEvent::TouchCancel) {
		_touchTimer.cancel();
		_touchPress = _touchMove = _touchRightButton = false;
		animatePhoneContent([=] { resizeContentByScreenSize(); });
	} else if (type == QEvent::TouchUpdate) {
		if (_touchRightButton) {
			return;
		} else if (e->pointCount() > 1) {
			if (_fullScreenVideo || _w <= 0 || _h <= 0) {
				return;
			} else if (!_phonePinchDistance) {
				_touchTimer.cancel();
				_touchMove = true;
				_geometryAnimation.stop();
				_phonePinchDistance = PinchDistance(e);
				_phonePinchCenter = PinchCenter(e);
				_phoneStartRect = finalContentRect();
				return;
			}
			const auto most = std::max(
				kMaxPinchScale * width() / _phoneStartRect.width(),
				1.);
			scalePhoneContent(
				_phoneStartRect,
				std::min(PinchDistance(e) / _phonePinchDistance, most),
				_phonePinchCenter,
				PinchCenter(e));
			update();
			return;
		} else if (_phonePinchDistance) {
			return;
		}
		const auto shift = position - _phoneStart;
		if (!_touchMove
			&& shift.manhattanLength() >= QApplication::startDragDistance()) {
			_touchMove = true;
			_touchTimer.cancel();
			_geometryAnimation.stop();
			_phoneDragHorizontal = std::abs(shift.x()) > std::abs(shift.y());
		}
		if (_touchMove && !_fullScreenVideo) {
			_x = _phoneStartRect.x();
			_y = _phoneStartRect.y();
			if (_phoneDragZoomed) {
				_x += shift.x();
				_y += shift.y();
				snapXY();
			} else if (!_phoneDragHorizontal) {
				_y += shift.y();
			} else if (_leftNavVisible || _rightNavVisible) {
				_x += shift.x();
			}
			update();
		}
	} else if (type == QEvent::TouchEnd) {
		_touchTimer.cancel();
		const auto pinched = (base::take(_phonePinchDistance) > 0.);
		const auto moved = base::take(_touchMove);
		const auto menu = base::take(_touchRightButton);
		_touchPress = false;
		if (menu) {
			return;
		} else if (pinched) {
			animatePhoneContent([=] {
				if (phoneZoomed()) {
					snapXY();
				} else {
					resizeContentByScreenSize();
				}
			});
		} else if (moved) {
			finishPhoneDrag(position - _phoneStart);
		} else {
			phoneTap(_phoneStart);
		}
	}
}

void OverlayWidget::phoneHold() {
	if (handleContextMenu(_phoneStart)) {
		_touchRightButton = true;
		base::Platform::Haptic();
	}
}

} // namespace Media::View
