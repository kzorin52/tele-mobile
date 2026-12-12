#pragma once

namespace Main {
class Session;
} // namespace Main

namespace Tele::Scripting {

struct ScriptIcon;

struct AppMenuItem {
	QString key;
	QString text;
	QString emoji;
	std::shared_ptr<const ScriptIcon> icon;
	Fn<void()> callback;
	QString script;
	Main::Session *session = nullptr;
};

void SetScriptMainMenuItems(const void *owner, std::vector<AppMenuItem> items);
void SetScriptTrayMenuItems(const void *owner, std::vector<AppMenuItem> items);
[[nodiscard]] std::vector<AppMenuItem> ScriptMainMenuItems(
	Main::Session *session);
[[nodiscard]] std::vector<AppMenuItem> ScriptTrayMenuItems();

} // namespace Tele::Scripting
