#pragma once

#include "tele/tele_gift_grid_cell.h"
#include "tele/tele_gift_studio_store.h"

namespace ChatHelpers {
class Show;
} // namespace ChatHelpers

namespace Ui {
class GenericBox;
} // namespace Ui

namespace Tele::GiftGrid {

using StudioCombo = Fn<std::optional<GiftStudio::Combo>()>;

struct EditorArgs {
	std::shared_ptr<ChatHelpers::Show> show;
	std::shared_ptr<Library> library;
	Cell cell;
	StudioCombo studio;
	Fn<void(Cell)> done;
};

void EditCellBox(not_null<Ui::GenericBox*> box, EditorArgs &&args);

void CatalogBox(
	not_null<Ui::GenericBox*> box,
	std::shared_ptr<Library> library,
	Fn<void(Data::StarGift)> chosen);

void RollHistoryBox(
	not_null<Ui::GenericBox*> box,
	not_null<Main::Session*> session,
	Fn<void(Cell)> chosen);

void RibbonTextBox(
	not_null<Ui::GenericBox*> box,
	QString text,
	Fn<void(QString)> done);

[[nodiscard]] Cell CellFromCombo(Cell cell, const GiftStudio::Combo &combo);

} // namespace Tele::GiftGrid
