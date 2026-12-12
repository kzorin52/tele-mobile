#pragma once

namespace Ui {
class IconButton;
} // namespace Ui

namespace Tele {

[[nodiscard]] not_null<Ui::IconButton*> AddViewerLoopButton(
	not_null<QWidget*> parent);

} // namespace Tele
