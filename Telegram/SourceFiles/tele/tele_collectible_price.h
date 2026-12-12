#pragma once

namespace Ui {
struct CollectibleInfo;
} // namespace Ui

namespace Tele {

[[nodiscard]] rpl::producer<QString> CollectibleFiatValue(
	const Ui::CollectibleInfo &info);

} // namespace Tele
