#pragma once

#include "base/unique_qptr.h"

class Image;

namespace Ui {
class AbstractButton;
class RpWidget;
} // namespace Ui

namespace Editor {
class ColorPicker;
} // namespace Editor

namespace Tele {

[[nodiscard]] base::unique_qptr<Ui::AbstractButton> MakeEditorEyedropperButton(
	not_null<QWidget*> parent,
	Fn<void()> clicked);

void SetupEditorEyedropper(
	not_null<Ui::RpWidget*> editor,
	not_null<QWidget*> content,
	std::shared_ptr<Image> photo,
	not_null<Editor::ColorPicker*> picker);

} // namespace Tele
