#pragma once

namespace Main {
class SessionShow;
} // namespace Main

namespace Payments {
struct CreditsFormData;
} // namespace Payments

namespace Ui {
class GenericBox;
} // namespace Ui

namespace Tele {

enum class LocalPasswordAction {
	TransferGifts,
	ConvertGifts,
	SellGifts,
	UpgradeGifts,
	BuyGifts,
	SendGifts,
	PaidReactions,
	PaidMedia,
	PaidMessages,
	Subscriptions,
	BotPayments,
	StakingGrams,
	SendingGrams,
};

[[nodiscard]] bool LocalPasswordSet();
[[nodiscard]] rpl::producer<bool> LocalPasswordSetValue();
[[nodiscard]] bool LocalPasswordNeeded(LocalPasswordAction action);

void RequireLocalPassword(
	std::shared_ptr<Main::SessionShow> show,
	LocalPasswordAction action,
	Fn<void()> done,
	Fn<void()> cancelled = nullptr);
[[nodiscard]] bool InterceptLocalPassword(
	std::shared_ptr<Main::SessionShow> show,
	LocalPasswordAction action,
	Fn<void()> retry,
	Fn<void()> cancelled = nullptr);
void RequireLocalPasswordForForm(
	std::shared_ptr<Main::SessionShow> show,
	const Payments::CreditsFormData &form,
	Fn<void()> done);
void ConfirmLocalPassword(
	std::shared_ptr<Main::SessionShow> show,
	Fn<void()> done,
	Fn<void()> cancelled = nullptr);

void LocalPasswordBox(
	not_null<Ui::GenericBox*> box,
	std::shared_ptr<Main::SessionShow> show);

} // namespace Tele
