#pragma once

namespace Api {
struct SendOptions;
} // namespace Api

namespace Ui::Menu {
struct MenuCallback;
} // namespace Ui::Menu

class History;
class PeerData;

namespace Tele {

void StartSilent();
[[nodiscard]] std::optional<bool> SilentChatChoice(
	not_null<PeerData*> peer);
[[nodiscard]] bool SilentInChat(not_null<PeerData*> peer);
[[nodiscard]] bool SendSilent(
	not_null<PeerData*> peer,
	const Api::SendOptions &options);
[[nodiscard]] rpl::producer<QString> SilentPlaceholder(
	History *history,
	rpl::producer<QString> placeholder);
void AddSilentChatAction(
	PeerData *peer,
	const Ui::Menu::MenuCallback &addAction);

} // namespace Tele
