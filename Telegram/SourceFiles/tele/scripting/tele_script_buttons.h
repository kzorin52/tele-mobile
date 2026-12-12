#pragma once

class PeerData;

namespace Main {
class Session;
} // namespace Main

namespace Tele::Scripting {

enum class ButtonPlace : uchar {
	Header,
	Compose,
};

struct ScriptButtonSpec {
	const void *owner = nullptr;
	QString id;
	ButtonPlace place = ButtonPlace::Header;
	QString icon;
	QString tooltip;
	std::vector<std::string> chats;
	Fn<void(not_null<PeerData*>)> click;
};

void RegisterScriptButton(
	not_null<Main::Session*> session,
	ScriptButtonSpec spec);
void UnregisterScriptButton(const void *owner, const QString &id);
void UnregisterScriptButtons(const void *owner);

void AttachButtons(
	not_null<QWidget*> parent,
	ButtonPlace place,
	Fn<void()> relayout);
[[nodiscard]] int ButtonsWidth(not_null<QWidget*> parent, PeerData *peer);
int LayoutButtons(
	not_null<QWidget*> parent,
	PeerData *peer,
	int right,
	int top,
	bool shown);

[[nodiscard]] bool ChatMatches(
	const std::vector<std::string> &chats,
	not_null<PeerData*> peer);

} // namespace Tele::Scripting
