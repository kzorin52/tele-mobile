#pragma once

class QWidget;

namespace Tele::Mobile {

[[nodiscard]] QString VoiceCancelText(QString text);
[[nodiscard]] QString VoiceHoldTip(QString text);

[[nodiscard]] int VoiceSlide(not_null<const QWidget*> button, QPoint global);
[[nodiscard]] int VoiceSlideLimit();

} // namespace Tele::Mobile
