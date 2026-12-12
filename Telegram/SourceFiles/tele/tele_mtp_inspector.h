#pragma once

#include "ui/widgets/menu/menu_add_action_callback.h"

class HistoryItem;
class PeerData;

namespace Dialogs {
struct EntryState;
} // namespace Dialogs

namespace Main {
class SessionShow;
} // namespace Main

namespace Ui {
class SeparatePanel;
} // namespace Ui

namespace Tele {

[[nodiscard]] QByteArray MtpWebviewStyles();
[[nodiscard]] QByteArray MtpWebviewResource(const QString &name);

[[nodiscard]] std::unique_ptr<Ui::SeparatePanel> CreateMtpPanel(
	const QString &title);
bool CloseActiveMtpPanel();
bool MinimizeActiveMtpPanel();

void ShowMtpInspector(
	std::shared_ptr<Main::SessionShow> show,
	const QString &query = QString());

[[nodiscard]] QString MtpInspectorActionText();
[[nodiscard]] QString MtpInspectorQuery(not_null<PeerData*> peer);
[[nodiscard]] QString MtpInspectorQuery(not_null<HistoryItem*> item);

void AddMtpInspectorAction(
	const Ui::Menu::MenuCallback &addAction,
	std::shared_ptr<Main::SessionShow> show,
	not_null<PeerData*> peer);
void AddMtpInspectorAction(
	const Ui::Menu::MenuCallback &addAction,
	std::shared_ptr<Main::SessionShow> show,
	const Dialogs::EntryState &request);

} // namespace Tele
