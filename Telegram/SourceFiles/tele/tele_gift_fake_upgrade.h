#pragma once

namespace ChatHelpers {
class Show;
} // namespace ChatHelpers

namespace Data {
struct CreditsHistoryEntry;
struct GiftUpgradeResult;
struct StarGift;
struct UniqueGift;
class SavedStarGiftId;
} // namespace Data

namespace Main {
class Session;
} // namespace Main

namespace Ui {
class PopupMenu;
} // namespace Ui

namespace Window {
class SessionController;
} // namespace Window

namespace Tele {

void ShowFakeUpgrade(
	not_null<Window::SessionController*> controller,
	const QString &collection,
	Fn<void(bool)> ready);

void AddFakeUpgradeAction(
	not_null<Ui::PopupMenu*> menu,
	std::shared_ptr<ChatHelpers::Show> show,
	const Data::CreditsHistoryEntry &e);

[[nodiscard]] bool InterceptFakeUpgrade(
	not_null<Window::SessionController*> window,
	const Data::SavedStarGiftId &savedId,
	Fn<void(bool, std::shared_ptr<Data::GiftUpgradeResult>)> done);

[[nodiscard]] std::vector<std::shared_ptr<Data::UniqueGift>> FakeUpgrades(
	not_null<Main::Session*> session);
[[nodiscard]] rpl::producer<> FakeUpgradesChanged(
	not_null<Main::Session*> session);
void ClearFakeUpgrades(not_null<Main::Session*> session);

void RequestGiftCatalog(
	not_null<Main::Session*> session,
	Fn<void(const std::vector<Data::StarGift>&)> done);

} // namespace Tele
