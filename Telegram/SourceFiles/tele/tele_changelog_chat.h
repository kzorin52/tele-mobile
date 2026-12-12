#pragma once

class History;
class PeerData;
class UserData;

namespace Iv {
struct RichPage;
} // namespace Iv

namespace Main {
class Session;
} // namespace Main

namespace Dialogs {
struct EntryState;
} // namespace Dialogs

namespace Ui {
} // namespace Ui

namespace Dialogs::Ui {
using namespace ::Ui;
enum class QuickDialogAction;
} // namespace Dialogs::Ui

namespace Ui::Menu {
struct MenuCallback;
} // namespace Ui::Menu

namespace Window {
class SessionController;
class SectionMemento;
struct SectionShow;
} // namespace Window

namespace Tele {

struct ChangelogButton {
	QString text;
	QString url;
};

struct ChangelogMessage {
	TextWithEntities text;
	std::shared_ptr<const Iv::RichPage> rich;
	std::vector<ChangelogButton> buttons;
};

[[nodiscard]] bool IsChangelogPeer(const PeerData *peer);
[[nodiscard]] QImage *ChangelogUserpic(not_null<const PeerData*> peer);
[[nodiscard]] std::optional<QString> ChangelogStatus(
	not_null<const UserData*> user);

[[nodiscard]] bool HasChangelog(not_null<Main::Session*> session);
void PostChangelog(
	not_null<Main::Session*> session,
	const std::vector<ChangelogMessage> &messages);
void ShowChangelogHistory(
	not_null<Window::SessionController*> controller,
	const Window::SectionShow &params);

[[nodiscard]] bool ShowChangelogChat(
	not_null<Window::SessionController*> controller,
	PeerId peerId,
	const Window::SectionShow &params);
[[nodiscard]] bool ShowChangelogProfile(
	not_null<Window::SessionController*> controller,
	not_null<Window::SectionMemento*> memento,
	const Window::SectionShow &params);
[[nodiscard]] bool FillChangelogMenu(
	not_null<Window::SessionController*> controller,
	const Dialogs::EntryState &request,
	const Ui::Menu::MenuCallback &addAction);
[[nodiscard]] bool PerformChangelogQuickAction(
	not_null<Window::SessionController*> controller,
	not_null<PeerData*> peer,
	Dialogs::Ui::QuickDialogAction action);
[[nodiscard]] bool SkipChangelogDialogEntry(
	not_null<History*> history,
	Fn<void()> callback);

} // namespace Tele
