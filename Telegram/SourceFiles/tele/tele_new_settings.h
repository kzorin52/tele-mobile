#pragma once

namespace Window {
class SessionController;
} // namespace Window

namespace Tele {

void StartNewSettings();
[[nodiscard]] const std::vector<QString> &NewSettings();
[[nodiscard]] QString NewSettingsLink();
[[nodiscard]] rpl::producer<bool> NewSettingsSeenValue();
void MarkNewSettingsSeen();
void ShowWhatsNew(not_null<Window::SessionController*> controller);

} // namespace Tele
