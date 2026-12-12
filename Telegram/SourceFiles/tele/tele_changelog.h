#pragma once

namespace Window {
class SessionController;
struct SectionShow;
} // namespace Window

namespace Tele {

void StartChangelog();
void OpenChangelog(
	not_null<Window::SessionController*> controller,
	const Window::SectionShow &params);

} // namespace Tele
