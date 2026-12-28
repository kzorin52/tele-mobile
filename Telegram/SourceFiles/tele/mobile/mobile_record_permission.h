#pragma once

namespace Ui {
class Show;
} // namespace Ui

namespace Platform {
enum class PermissionType;
} // namespace Platform

namespace Tele::Mobile {

[[nodiscard]] bool RecordRefused(std::shared_ptr<Ui::Show> show, bool video);
void ShowPermissionDenied(
	std::shared_ptr<Ui::Show> show,
	Platform::PermissionType type);

} // namespace Tele::Mobile
