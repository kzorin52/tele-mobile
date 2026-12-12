#pragma once

namespace Ui {
class VerticalLayout;
} // namespace Ui

namespace Tele {

[[nodiscard]] rpl::producer<TextWithEntities> StreamerPhoneValue(
	rpl::producer<TextWithEntities> phone);
[[nodiscard]] rpl::producer<QString> StreamerPhoneValue(
	rpl::producer<QString> phone);
[[nodiscard]] QString StreamerPhone(const QString &phone);
void AddStreamerMenuToggle(not_null<Ui::VerticalLayout*> container);

} // namespace Tele
