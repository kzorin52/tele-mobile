#pragma once

namespace tgcalls {
class VideoCaptureInterface;
} // namespace tgcalls

namespace Ui {
class RoundVideoRecorder;
class RpWidget;
} // namespace Ui

namespace Tele::Mobile {

void CameraChosen(const QString &id);
[[nodiscard]] std::optional<QString> CameraId();
[[nodiscard]] bool CameraMirrored();

void SetupRoundCamera(
	not_null<Ui::RoundVideoRecorder*> recorder,
	not_null<Ui::RpWidget*> container,
	std::shared_ptr<tgcalls::VideoCaptureInterface> capturer);

} // namespace Tele::Mobile
