#pragma once

class QWidget;

namespace Tele::Mobile {

[[nodiscard]] QString VoiceCancelText(QString text);
[[nodiscard]] QString VoiceHoldTip(QString text);

[[nodiscard]] int VoiceSlide(not_null<const QWidget*> button, QPoint global);
[[nodiscard]] int VoiceSlideLimit();
[[nodiscard]] float64 VoiceLockProgress(QPoint pressed, QPoint global);
[[nodiscard]] bool VoiceLocks(QPoint pressed, QPoint global, bool released);

} // namespace Tele::Mobile
