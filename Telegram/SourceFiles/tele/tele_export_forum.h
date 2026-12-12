#pragma once

class PeerData;

namespace Export {
struct Settings;
} // namespace Export

namespace Ui::Menu {
struct MenuCallback;
} // namespace Ui::Menu

namespace Window {
class SessionController;
} // namespace Window

namespace Tele {

struct ExportForumTopic {
	int32 rootId = 0;
	QString title;
	QString shownTitle;
	QString relativePath;
};

inline constexpr auto kExportForumRootId = int32(-1);
inline constexpr auto kExportForumMigratedRootId = int32(0);

[[nodiscard]] bool AddExportForumAction(
	not_null<Window::SessionController*> controller,
	not_null<PeerData*> peer,
	const Ui::Menu::MenuCallback &addAction);

[[nodiscard]] Export::Settings ExportForumWriterSettings(
	const Export::Settings &settings);

} // namespace Tele
