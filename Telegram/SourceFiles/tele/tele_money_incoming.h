#pragma once

namespace Main {
class Session;
} // namespace Main

namespace Ui {
class RpWidget;
} // namespace Ui

namespace style {
struct SettingsButton;
} // namespace style

namespace Tele {

struct MoneyIncomingTransfer {
	QString id;
	int64 amount = 0;
	TimeId date = 0;
	PeerId peer = 0;
	QString address;
	QString from;
	QString comment;
};

void SetupMoneyIncoming(not_null<Main::Session*> session);
[[nodiscard]] rpl::producer<MoneyIncomingTransfer> MoneyIncomingTransfers(
	not_null<Main::Session*> session);
[[nodiscard]] rpl::lifetime WatchMoneyIncoming(
	not_null<Main::Session*> session);
void MoneyIncomingSeen(not_null<Main::Session*> session);
void AddMoneyIncomingBadge(
	not_null<Ui::RpWidget*> button,
	not_null<Main::Session*> session,
	rpl::producer<QString> text,
	const style::SettingsButton &st);

} // namespace Tele
