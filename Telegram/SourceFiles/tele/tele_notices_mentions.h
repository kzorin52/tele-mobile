#pragma once

namespace Main {
class Session;
} // namespace Main

namespace Window {
class SessionController;
} // namespace Window

namespace Tele {

struct Notice;

void SetupNoticeMentions(not_null<Main::Session*> session);
void ShowMentionNotice(
	not_null<Window::SessionController*> controller,
	const Notice &notice);
[[nodiscard]] bool MentionNoticeReply(
	not_null<Main::Session*> session,
	const Notice &notice);

} // namespace Tele
