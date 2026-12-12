#pragma once

class ClickHandler;

namespace Ui {
class PopupMenu;
} // namespace Ui

namespace Tele {

[[nodiscard]] QString TonSiteGatewayUrl(const QString &url);
[[nodiscard]] bool OpenTonAddressInExplorer(const QString &address);
void AddTonExplorerAction(
	not_null<Ui::PopupMenu*> menu,
	const std::shared_ptr<ClickHandler> &link);

} // namespace Tele
