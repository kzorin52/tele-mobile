#pragma once

namespace Window {
class SessionController;
} // namespace Window

namespace Tele {

bool OpenSupportBot(not_null<Window::SessionController*> window);
bool OpenUpdatesChannel(base::weak_ptr<Window::SessionController> weak);
[[nodiscard]] rpl::producer<QString> UpdatesChannelTitle();

} // namespace Tele
