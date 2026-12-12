#pragma once

namespace Main {
class Session;
} // namespace Main

namespace Ui {
class InputField;
} // namespace Ui

namespace Tele {

void SetupCalcmulaInline(
	not_null<Ui::InputField*> field,
	not_null<Main::Session*> session,
	Fn<bool()> blocked);

} // namespace Tele
