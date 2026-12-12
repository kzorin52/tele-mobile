#pragma once

struct TextWithEntities;
class ClickHandler;

namespace Ui {
class PopupMenu;
} // namespace Ui

namespace Tele {

[[nodiscard]] QString StripTracking(const QString &url);
[[nodiscard]] QString PrepareOpenedLink(const QString &url);
[[nodiscard]] QString WebAppUrlWithoutFullscreen(const QString &url);
void PrepareSentLinks(TextWithEntities &text);
void AddOpenUncleanedAction(
	not_null<Ui::PopupMenu*> menu,
	const std::shared_ptr<ClickHandler> &link);

} // namespace Tele
