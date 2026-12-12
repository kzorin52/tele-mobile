/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

#include "base/object_ptr.h"
#include "ui/rp_widget.h"
#include "tele/tele_volumes.h"

class QWheelEvent;

namespace Ui {
class MediaSlider;
} // namespace Ui

namespace Window {
class SessionController;
} // namespace Window

namespace Media::Player {

class Dropdown;

class VolumeController final : public Ui::RpWidget {
public:
	VolumeController(
		QWidget *parent,
		not_null<Window::SessionController*> controller,
		Fn<Tele::PlaybackCategory()> category);

	void setIsVertical(bool vertical);
	void outerWheelEvent(not_null<QWheelEvent*> e);

protected:
	void resizeEvent(QResizeEvent *e) override;

private:
	void applyVolumeChange(float64 volume);

	object_ptr<Ui::MediaSlider> _slider;
	const Fn<Tele::PlaybackCategory()> _category;

};

void PrepareVolumeDropdown(
	not_null<Dropdown*> dropdown,
	not_null<Window::SessionController*> controller,
	rpl::producer<not_null<QWheelEvent*>> outerWheelEvents,
	Fn<Tele::PlaybackCategory()> category);

} // namespace Media::Player
