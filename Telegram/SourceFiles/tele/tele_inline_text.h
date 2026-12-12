#pragma once

namespace Ui {
class InputField;
} // namespace Ui

namespace SendMenu {
struct Details;
} // namespace SendMenu

namespace Tele {

void SetupInlineAsText(
	not_null<Ui::InputField*> field,
	Fn<bool()> active,
	Fn<void()> send);
[[nodiscard]] SendMenu::Details InlineAsTextMenu(
	not_null<Ui::InputField*> field,
	SendMenu::Details details);

} // namespace Tele
