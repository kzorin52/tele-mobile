#pragma once

namespace ChatHelpers {
class Show;
} // namespace ChatHelpers

namespace Ui {
class InputField;
} // namespace Ui

namespace SendMenu {
struct Details;
} // namespace SendMenu

namespace Tele {

void SetupTranslateOut(
	not_null<Ui::InputField*> field,
	std::shared_ptr<ChatHelpers::Show> show);
void TranslateOutMenu(
	not_null<Ui::InputField*> field,
	SendMenu::Details &details);

} // namespace Tele
