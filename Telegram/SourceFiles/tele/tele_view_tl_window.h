#pragma once

namespace Main {
class Session;
} // namespace Main

namespace Tele {

[[nodiscard]] bool ShowTlWindow(
	not_null<Main::Session*> session,
	const QString &url,
	const QString &title);

} // namespace Tele
