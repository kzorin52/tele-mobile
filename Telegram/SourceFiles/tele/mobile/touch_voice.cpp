#include "tele/mobile/touch_voice.h"

#include "tele/mobile/mobile_mode.h"
#include "tele/tele_lowercase.h"
#include "styles/style_mobile_touch.h"

#include <QtWidgets/QWidget>

namespace Tele::Mobile {

QString VoiceCancelText(QString text) {
	return Enabled() ? Lower(u"Slide to cancel"_q) : text;
}

QString VoiceHoldTip(QString text) {
	return Enabled() ? Lower(u"Hold to record, release to send"_q) : text;
}

int VoiceSlide(not_null<const QWidget*> button, QPoint global) {
	const auto local = button->mapFromGlobal(global);
	const auto center = button->width() / 2;
	const auto shift = style::RightToLeft()
		? (local.x() - center)
		: (center - local.x());
	return std::clamp(shift - center, 0, VoiceSlideLimit());
}

int VoiceSlideLimit() {
	return st::mobileVoiceCancelSlide;
}

float64 VoiceLockProgress(QPoint pressed, QPoint global) {
	return std::clamp(
		(pressed.y() - global.y()) / float64(st::mobileVoiceLockSlide),
		0.,
		1.);
}

bool VoiceLocks(QPoint pressed, QPoint global, bool released) {
	const auto delta = pressed - global;
	return released
		? (delta.y() >= st::mobileVoiceLockRelease
			&& delta.y() > std::abs(delta.x()))
		: (delta.y() >= st::mobileVoiceLockSlide);
}

} // namespace Tele::Mobile
