#pragma once

struct TextWithTags;

namespace Main {
class Session;
} // namespace Main

namespace Ui {
class ChatStyle;
class InputField;
} // namespace Ui

namespace Tele {

void SetupLiveMarkdown(
	not_null<Ui::InputField*> field,
	std::shared_ptr<Ui::ChatStyle> style,
	not_null<Main::Session*> session);
void SetupLiveQuotes(not_null<Ui::InputField*> field);
[[nodiscard]] TextWithTags LiveMarkdownText(
	not_null<const Ui::InputField*> field);

} // namespace Tele
