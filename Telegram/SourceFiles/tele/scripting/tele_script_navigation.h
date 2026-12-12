#pragma once

#include "data/data_msg_id.h"
#include "tele/scripting/tele_script_engine.h"

#include <string>

class PeerData;

namespace Main {
class Session;
} // namespace Main

namespace Window {
class SessionController;
} // namespace Window

namespace Tele::Scripting {

[[nodiscard]] JSValue OpenSettings(
	JSContext *ctx,
	not_null<Main::Session*> session,
	Window::SessionController *window,
	const std::string &name);
void OpenTopic(
	not_null<Window::SessionController*> window,
	not_null<PeerData*> peer,
	MsgId topicId,
	MsgId messageId);
[[nodiscard]] std::string NavigationTypings();

} // namespace Tele::Scripting
