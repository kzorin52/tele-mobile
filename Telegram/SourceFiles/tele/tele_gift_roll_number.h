#pragma once

class DocumentData;

namespace Data {
struct GiftUpgradeSpinner;
} // namespace Data

namespace Ui {
struct UniqueGiftCover;
} // namespace Ui

namespace Tele {

[[nodiscard]] rpl::producer<QString> RollGiftNumber(
	rpl::producer<QString> text,
	std::shared_ptr<Data::GiftUpgradeSpinner> spinner,
	rpl::lifetime &lifetime);

[[nodiscard]] rpl::producer<float64> RollGiftCount(
	int count,
	std::shared_ptr<Data::GiftUpgradeSpinner> spinner);

[[nodiscard]] rpl::producer<Ui::UniqueGiftCover> RollGiftModel(
	rpl::producer<Ui::UniqueGiftCover> data,
	std::shared_ptr<Data::GiftUpgradeSpinner> spinner,
	rpl::producer<DocumentData*> shown);

} // namespace Tele
