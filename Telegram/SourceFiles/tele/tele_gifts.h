#pragma once

namespace ChatHelpers {
class Show;
} // namespace ChatHelpers

namespace Data {
struct CreditsHistoryEntry;
struct UniqueGift;
} // namespace Data

namespace Ui {
class GenericBox;
class TableLayout;
} // namespace Ui

namespace Tele {

void AddGiftIdRow(
	std::shared_ptr<ChatHelpers::Show> show,
	not_null<Ui::TableLayout*> table,
	const Data::CreditsHistoryEntry &entry);

void AddSeeTgButton(
	std::shared_ptr<ChatHelpers::Show> show,
	not_null<Ui::GenericBox*> box,
	const Data::UniqueGift *gift);

} // namespace Tele
