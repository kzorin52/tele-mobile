#pragma once

#include "tele/scripting/tele_script_ui.h"

namespace Main {
class Session;
} // namespace Main

namespace Window {
class SessionController;
} // namespace Window

namespace Tele::Scripting {

struct ScriptIcon;

struct ScriptSettingsEntry {
	QString key;
	QString title;
	QString emoji;
	std::shared_ptr<const ScriptIcon> icon;
	Fn<void(not_null<Window::SessionController*>)> open;
	Main::Session *session = nullptr;
};

void ShowScriptSection(
	not_null<Window::SessionController*> controller,
	QString title,
	ScriptPageView view);
void SetScriptSettingsEntries(
	const void *owner,
	std::vector<ScriptSettingsEntry> entries);

} // namespace Tele::Scripting
