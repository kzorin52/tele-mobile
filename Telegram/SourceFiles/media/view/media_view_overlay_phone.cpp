#include "media/view/media_view_overlay_widget.h"

#include "base/platform/base_platform_haptic.h"
#include "media/view/media_view_overlay_renderer.h"
#include "media/view/media_view_recognition_translation.h"
#include "data/data_document.h"
#include "data/data_document_media.h"
#include "data/data_media_rotation.h"
#include "data/data_photo.h"
#include "data/data_photo_media.h"
#include "data/data_session.h"
#include "tele/mobile/media_origin.h"
#include "tele/mobile/mobile_window.h"
#include "ui/image/image.h"
#include "ui/ui_phone_mode.h"
#include "ui/ui_touch_input.h"
#include "ui/widgets/popup_menu.h"
#include "ui/widgets/rp_window.h"
#include "styles/style_media_view.h"
#include "styles/style_widgets.h"

#include <QtWidgets/QApplication>

namespace Media::View {
namespace {

constexpr auto kMaxPinchScale = 8.;
constexpr auto kDoubleTapScale = 2.5;
constexpr auto kBackdropDistance = 80.;
constexpr auto kDismissVelocity = 1000.;
constexpr auto kDismissShare = 1. / 12.;
constexpr auto kFlightDuration = crl::time(300);
constexpr auto kFadeShare = 0.67;
constexpr auto kPageGap = 40;
constexpr auto kPageVelocity = 300.;
constexpr auto kPageShortest = crl::time(150);
constexpr auto kPageLongest = crl::time(400);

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
		p.fillRect(clip, backdropColor());
	}, strip->lifetime());
	_phoneStrip = strip;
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

QColor OverlayWidget::backdropColor() const {
	auto result = _fullScreenVideo
		? st::mediaviewVideoBg->c
		: st::mediaviewBg->c;
	if (_phoneBackdrop < 1.) {
		result.setAlphaF(result.alphaF() * _phoneBackdrop);
	}
	return result;
}

void OverlayWidget::setPhoneBackdrop(float64 value) {
	if (_phoneBackdrop != value) {
		_phoneBackdrop = value;
		if (_phoneStrip) {
			_phoneStrip->update();
		}
	}
}

QRect OverlayWidget::phoneOrigin() const {
	const auto global = _message
		? Tele::Mobile::MediaOrigin(_message)
		: QRect();
	if (global.isEmpty() || _w <= 0 || _h <= 0) {
		return QRect();
	}
	const auto rect = QRect(
		_widget->mapFromGlobal(global.topLeft()),
		global.size());
	const auto size = QSize(_w, _h).scaled(
		rect.size(),
		Qt::KeepAspectRatioByExpanding);
	return QRect(
		rect.center() - QPoint(size.width() / 2, size.height() / 2),
		size);
}

void OverlayWidget::flyPhoneContent(QRectF from, QRect to, bool closing) {
	_oldGeometry = contentGeometry();
	_oldGeometry.rect = from;
	_x = to.x();
	_y = to.y();
	_w = to.width();
	_h = to.height();
	_phoneClosing = closing;
	_phoneFlying = true;
	const auto backdrop = closing ? _phoneBackdrop : 0.;
	setPhoneBackdrop(backdrop);
	_geometryAnimation.stop();
	_geometryAnimation.start(
		[=] { update(); },
		0.,
		1.,
		kFlightDuration,
		anim::easeOutQuint);
	_phoneFlight.stop();
	_phoneFlight.start([=](float64 value) {
		const auto passed = std::min(value / kFadeShare, 1.);
		setPhoneBackdrop(closing ? (backdrop * (1. - passed)) : passed);
		update();
		if (value == 1.) {
			_phoneFlying = false;
			if (closing) {
				crl::on_main(_widget, [=] {
					if (_phoneClosing) {
						close();
					}
				});
			}
		}
	}, 0., 1., kFlightDuration);
	update();
}

void OverlayWidget::resetPhoneFlight() {
	_phoneHidControls = false;
	resetPhonePaging();
	_phoneFlight.stop();
	if (base::take(_phoneFlying) || _phoneClosing) {
		_geometryAnimation.stop();
	}
	_phoneClosing = false;
}

void OverlayWidget::showPhoneFlight() {
	setPhoneBackdrop(1.);
	if (!phoneTouches() || _fullScreenVideo || anim::Disabled()) {
		return;
	}
	const auto origin = phoneOrigin();
	if (!origin.isEmpty()) {
		flyPhoneContent(origin, finalContentRect(), false);
	}
}

void OverlayWidget::dismissPhone(bool down) {
	const auto from = contentGeometry().rect;
	const auto origin = phoneOrigin();
	flyPhoneContent(from, !origin.isEmpty()
		? origin
		: QRect(_x, down ? height() : -_h, _w, _h), true);
}

void OverlayWidget::restorePhoneBackdrop() {
	setPhoneBackdrop(1.);
	if (base::take(_phoneHidControls)) {
		activateControls();
	}
}

OverlayWidget::Entity OverlayWidget::phoneNeighbour(int delta) const {
	if (!_index) {
		return {};
	} else if (!_gallery && !_instantViewMediaData && _sharedMediaData) {
		return nextSharedMediaEntity(delta).value_or(Entity());
	}
	return entityByIndex(*_index + delta);
}

float64 OverlayWidget::phonePageStep() const {
	return width() + style::ConvertScale(kPageGap);
}

void OverlayWidget::preparePhoneNeighbours() {
	for (const auto delta : { -1, 1 }) {
		auto &neighbour = _phoneNeighbours[(delta > 0) ? 1 : 0];
		neighbour = PhoneNeighbour();
		const auto entity = phoneNeighbour(delta);
		if (const auto photo = std::get_if<not_null<PhotoData*>>(
				&entity.data)) {
			const auto raw = photo->get();
			neighbour.photo = raw->createMediaView();
			neighbour.photo->wanted(
				Data::PhotoSize::Small,
				fileOrigin(entity));
			neighbour.size = QSize(raw->width(), raw->height());
			neighbour.rotation = raw->owner().mediaRotation().get(raw);
		} else if (const auto document = std::get_if<
				not_null<DocumentData*>>(&entity.data)) {
			const auto raw = document->get();
			neighbour.document = raw->createMediaView();
			neighbour.document->thumbnailWanted(fileOrigin(entity));
			neighbour.size = raw->dimensions;
			neighbour.rotation = raw->owner().mediaRotation().get(raw);
		}
		neighbour.valid = entity.valid();
	}
}

void OverlayWidget::setPhonePageShift(float64 raw) {
	const auto &neighbour = _phoneNeighbours[(raw < 0.) ? 1 : 0];
	const auto value = (neighbour.valid || !raw)
		? raw
		: ((raw > 0.) ? 1. : -1.) * Ui::TouchBand(std::abs(raw), width());
	if (_phonePageShift != value) {
		_phonePageShift = value;
		update();
	}
}

void OverlayWidget::releasePhonePage(float64 velocity) {
	const auto shift = _phonePageShift;
	const auto fast = style::ConvertFloatScale(kPageVelocity);
	const auto direction = (std::abs(velocity) > fast)
		? velocity
		: (std::abs(shift) > width() / 2.)
		? shift
		: 0.;
	const auto delta = (direction * shift <= 0.) ? 0 : (shift < 0.) ? 1 : -1;
	const auto &neighbour = _phoneNeighbours[(delta > 0) ? 1 : 0];
	_phonePageDelta = (delta && neighbour.valid) ? delta : 0;
	const auto target = -_phonePageDelta * phonePageStep();
	const auto left = std::abs(target - shift);
	const auto along = velocity * ((target > shift) ? 1. : -1.);
	const auto duration = (along > 0.)
		? std::clamp(
			crl::time(5000. * left / along),
			kPageShortest,
			kPageLongest)
		: kPageLongest;
	_phonePaging.start([=](float64 value) {
		_phonePageShift = value;
		update();
		if (!_phonePaging.animating()) {
			InvokeQueued(_widget, [=] {
				if (!_phonePaging.animating() && !_touchPress) {
					finishPhonePaging();
				}
			});
		}
	}, shift, target, duration, anim::easeOutQuint);
}

void OverlayWidget::finishPhonePaging() {
	const auto delta = _phonePageDelta;
	if (!delta && !_phonePageShift) {
		return;
	}
	resetPhonePaging();
	if (delta) {
		moveToNext(delta);
	}
	update();
}

void OverlayWidget::resetPhonePaging() {
	_phonePaging.stop();
	_phonePageDelta = 0;
	_phonePageShift = 0.;
	_phoneNeighbours = {};
}

void OverlayWidget::paintPhoneNeighbours(not_null<Renderer*> renderer) {
	if (!_phonePageShift || _stories) {
		return;
	}
	const auto delta = (_phonePageShift < 0.) ? 1 : -1;
	const auto &neighbour = _phoneNeighbours[(delta > 0) ? 1 : 0];
	if (!neighbour.valid || neighbour.size.isEmpty()) {
		return;
	}
	const auto image = [&]() -> Image* {
		if (const auto photo = neighbour.photo.get()) {
			using Size = Data::PhotoSize;
			for (const auto size : {
				Size::Large,
				Size::Thumbnail,
				Size::Small,
			}) {
				if (const auto result = photo->image(size)) {
					return result;
				}
			}
			return photo->thumbnailInline();
		}
		const auto document = neighbour.document.get();
		const auto good = document->goodThumbnail();
		const auto normal = good ? good : document->thumbnail();
		return normal ? normal : document->thumbnailInline();
	}();
	if (!image) {
		return;
	}
	const auto turned = (neighbour.rotation % 180) == 90;
	const auto original = style::ConvertScale(turned
		? neighbour.size.transposed()
		: neighbour.size);
	const auto available = QSize(width(), _availableHeight);
	const auto shown = (original.width() > available.width()
		|| original.height() > available.height())
		? original.scaled(available, Qt::KeepAspectRatio)
		: original;
	const auto size = turned ? shown.transposed() : shown;
	const auto center = QPointF(
		width() / 2. + _phonePageShift + delta * phonePageStep(),
		_skipTop + _availableHeight / 2.);
	renderer->paintTransformedStaticContent(
		image->original(),
		{
			.rect = QRectF(
				center - QPointF(size.width() / 2., size.height() / 2.),
				QSizeF(size)),
			.rotation = qreal(neighbour.rotation),
		},
		false,
		false,
		(delta > 0) ? 2 : 1);
}

void OverlayWidget::finishPhoneDrag(QPoint shift, QVector2D velocity) {
	const auto horizontal = _phoneDragHorizontal;
	if (horizontal && _phonePageShift) {
		releasePhonePage(velocity.x());
		return;
	} else if (_phoneDragZoomed) {
		return;
	} else if (!horizontal
		&& !_fullScreenVideo
		&& (std::abs(shift.y()) > height() * kDismissShare
			|| std::abs(velocity.y())
				> style::ConvertScale(kDismissVelocity))) {
		dismissPhone(shift.y() > 0);
		return;
	}
	restorePhoneBackdrop();
	animatePhoneContent([=] { resizeContentByScreenSize(); });
}

void OverlayWidget::handlePhoneTouch(not_null<QTouchEvent*> e) {
	if (_phoneClosing) {
		return;
	}
	const auto type = e->type();
	const auto position = (e->pointCount() > 0)
		? _widget->mapFromGlobal(e->point(0).globalPosition().toPoint())
		: _phoneStart;
	if (type == QEvent::TouchBegin) {
		finishPhonePaging();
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
		restorePhoneBackdrop();
		resetPhonePaging();
		animatePhoneContent([=] { resizeContentByScreenSize(); });
	} else if (type == QEvent::TouchUpdate) {
		if (_touchRightButton) {
			return;
		} else if (e->pointCount() > 1) {
			if (_fullScreenVideo || _w <= 0 || _h <= 0) {
				return;
			} else if (_phonePinchDistance <= 0.
				|| e->point(0).state() == QEventPoint::State::Pressed
				|| e->point(1).state() == QEventPoint::State::Pressed) {
				restorePhoneBackdrop();
				resetPhonePaging();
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
			_phonePinchDistance = -1.;
			return;
		}
		const auto shift = position - _phoneStart;
		if (!_touchMove
			&& shift.manhattanLength() >= QApplication::startDragDistance()) {
			_touchMove = true;
			_touchTimer.cancel();
			_geometryAnimation.stop();
			_phoneDragHorizontal = std::abs(shift.x()) > std::abs(shift.y());
			_phoneDragSkip = std::clamp(
				shift.x(),
				-QApplication::startDragDistance(),
				QApplication::startDragDistance());
			if (_phoneDragHorizontal) {
				preparePhoneNeighbours();
			}
			if (!_phoneDragHorizontal
				&& !_phoneDragZoomed
				&& !_fullScreenVideo) {
				_phoneHidControls = (_controlsState == ControlsShown)
					|| (_controlsState == ControlsShowing);
				hideControls(true);
			}
		}
		if (_touchMove && !_fullScreenVideo) {
			_x = _phoneStartRect.x();
			_y = _phoneStartRect.y();
			if (_phoneDragZoomed) {
				const auto wanted = _x + shift.x()
					- (_phoneDragHorizontal ? _phoneDragSkip : 0);
				_x = wanted;
				_y += shift.y();
				snapXY();
				if (_phoneDragHorizontal) {
					setPhonePageShift(wanted - _x);
				}
			} else if (!_phoneDragHorizontal) {
				_y += shift.y();
				setPhoneBackdrop(1. - std::min(
					std::abs(shift.y())
						/ style::ConvertFloatScale(kBackdropDistance),
					1.));
			} else {
				setPhonePageShift(shift.x() - _phoneDragSkip);
			}
			update();
		}
	} else if (type == QEvent::TouchEnd) {
		_touchTimer.cancel();
		const auto pinched = (base::take(_phonePinchDistance) != 0.);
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
			finishPhoneDrag(
				position - _phoneStart,
				e->pointCount() ? e->point(0).velocity() : QVector2D());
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
