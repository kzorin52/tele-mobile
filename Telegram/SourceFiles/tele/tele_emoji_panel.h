#pragma once

namespace ChatHelpers {
class TabbedPanel;
} // namespace ChatHelpers

namespace Tele {

[[nodiscard]] bool EmojiPanelClickOnly(
	not_null<ChatHelpers::TabbedPanel*> panel,
	QObject *toggle);
[[nodiscard]] bool EmojiPanelKeepsOpen(
	not_null<ChatHelpers::TabbedPanel*> panel);
[[nodiscard]] bool AttachMenuOnHover();

} // namespace Tele
