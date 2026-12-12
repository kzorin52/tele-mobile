#pragma once

class HistoryItem;
class PeerData;

namespace Ui {
class GenericBox;
} // namespace Ui

namespace Ui::Menu {
struct MenuCallback;
} // namespace Ui::Menu

namespace Window {
class SessionController;
} // namespace Window

namespace Tele {

[[nodiscard]] bool HiddenByWords(const HistoryItem *item);
[[nodiscard]] rpl::producer<> HiddenWordsChanges();
[[nodiscard]] rpl::producer<int> HiddenWordsCountValue();
void HiddenWordsBox(not_null<Ui::GenericBox*> box, PeerData *peer);
void AddHiddenWordsAction(
	not_null<Window::SessionController*> controller,
	PeerData *peer,
	const Ui::Menu::MenuCallback &addAction);
[[nodiscard]] QString NormalizeHiddenWords(const QString &value);
[[nodiscard]] QString ChatHiddenWords(not_null<PeerData*> peer);
void SetChatHiddenWords(not_null<PeerData*> peer, const QString &value);

} // namespace Tele
