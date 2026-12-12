/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "media/player/media_player_volume_controller.h"

#include "core/application.h"
#include "core/core_settings.h"
#include "main/main_session.h"
#include "media/audio/media_audio.h"
#include "media/player/media_player_dropdown.h"
#include "media/player/media_player_instance.h"
#include "ui/widgets/continuous_sliders.h"
#include "ui/ui_utility.h"
#include "window/window_session_controller.h"

#include "styles/style_media_player.h"

#include <QtGui/QGuiApplication>

namespace Media::Player {

VolumeController::VolumeController(
	QWidget *parent,
	not_null<Window::SessionController*> controller,
	Fn<Tele::PlaybackCategory()> category)
: RpWidget(parent)
, _slider(this, st::mediaPlayerPanelPlayback)
, _category(std::move(category)) {
	_slider->setMoveByWheel(true);
	_slider->setChangeProgressCallback([=](float64 volume) {
		applyVolumeChange(volume);
	});
	_slider->setChangeFinishedCallback([=](float64 volume) {
		applyVolumeChange(volume);
		Core::App().saveSettingsDelayed();
	});
	rpl::merge(
		Tele::PlaybackVolumeChanges(),
		instance()->trackChanged() | rpl::to_empty,
		instance()->updatedNotifier() | rpl::to_empty
	) | rpl::on_next([=] {
		if (!_slider->isChanging()) {
			_slider->setValue(Tele::PlaybackVolume(_category()));
		}
	}, lifetime());
	_slider->setValue(Tele::PlaybackVolume(_category()));

	resize(st::mediaPlayerPanelVolumeWidth, 2 * st::mediaPlayerPanelPlaybackPadding + st::mediaPlayerPanelPlayback.width);
}

void VolumeController::setIsVertical(bool vertical) {
	using Direction = Ui::MediaSlider::Direction;
	_slider->setDirection(vertical ? Direction::Vertical : Direction::Horizontal);
	_slider->setAlwaysDisplayMarker(vertical);
}

void VolumeController::outerWheelEvent(not_null<QWheelEvent*> e) {
	QGuiApplication::sendEvent(_slider.data(), e);
}

void VolumeController::resizeEvent(QResizeEvent *e) {
	_slider->setGeometry(rect());
}

void VolumeController::applyVolumeChange(float64 volume) {
	Tele::SetPlaybackVolume(_category(), volume);
}

void PrepareVolumeDropdown(
		not_null<Dropdown*> dropdown,
		not_null<Window::SessionController*> controller,
		rpl::producer<not_null<QWheelEvent*>> outerWheelEvents,
		Fn<Tele::PlaybackCategory()> category) {
	const auto volume = Ui::CreateChild<VolumeController>(
		dropdown.get(),
		controller,
		std::move(category));
	volume->show();
	volume->setIsVertical(true);

	dropdown->sizeValue(
	) | rpl::on_next([=](QSize size) {
		const auto rect = QRect(QPoint(), size);
		const auto inner = rect.marginsRemoved(dropdown->getMargin());
		volume->setGeometry(
			inner.x(),
			inner.y() - st::lineWidth,
			inner.width(),
			(inner.height()
				+ st::lineWidth
				- ((st::mediaPlayerVolumeSize.width()
					- st::mediaPlayerPanelPlayback.width) / 2)));
	}, volume->lifetime());

	std::move(
		outerWheelEvents
	) | rpl::on_next([=](not_null<QWheelEvent*> e) {
		volume->outerWheelEvent(e);
	}, volume->lifetime());
}

} // namespace Media::Player
