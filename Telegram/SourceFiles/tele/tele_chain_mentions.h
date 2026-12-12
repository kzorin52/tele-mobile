#pragma once

class UserData;

namespace Ui {
class InputField;
} // namespace Ui

namespace Tele {

[[nodiscard]] bool ChainsMention(not_null<UserData*> user);
void ContinueMentionChain(not_null<Ui::InputField*> field);

} // namespace Tele
