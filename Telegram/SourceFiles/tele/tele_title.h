#pragma once

namespace Window {
class Controller;
} // namespace Window

namespace Tele {

[[nodiscard]] QString TitleText(not_null<Window::Controller*> window);
[[nodiscard]] QString PreviewTitleText(
	not_null<Window::Controller*> window,
	const QString &source);
[[nodiscard]] rpl::producer<QString> TitleTextValue(
	not_null<Window::Controller*> window);
[[nodiscard]] QString PreviewWindowTitleText(
	not_null<Window::Controller*> window,
	const QString &source);
[[nodiscard]] std::optional<QString> WindowTitleText(
	not_null<Window::Controller*> window);
[[nodiscard]] bool WindowTitleLocked();
[[nodiscard]] rpl::producer<> WindowTitleChanges(
	not_null<Window::Controller*> window);

} // namespace Tele
