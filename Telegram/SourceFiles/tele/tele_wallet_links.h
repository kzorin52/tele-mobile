#pragma once

class HistoryItem;

namespace Main {
class SessionShow;
} // namespace Main

namespace Ui {
class PopupMenu;
class RpWidget;
} // namespace Ui

namespace Tele {

[[nodiscard]] QString WalletTransactionUrl(const QByteArray &hash);
[[nodiscard]] QString WalletAddressUrl(const QString &friendly);
void AddWalletTransactionCopyLink(
	not_null<Ui::PopupMenu*> menu,
	std::shared_ptr<Main::SessionShow> show,
	const QString &url);
void SetupWalletTransactionMenu(
	not_null<Ui::RpWidget*> row,
	std::shared_ptr<Main::SessionShow> show,
	Fn<QByteArray()> hash);
void AddTransferMessageLinkActions(
	not_null<Ui::PopupMenu*> menu,
	std::shared_ptr<Main::SessionShow> show,
	not_null<const HistoryItem*> item);

} // namespace Tele
