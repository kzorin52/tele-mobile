#pragma once

#include "data/data_msg_id.h"

#include <quickjs.h>

#include <string_view>

namespace Data {
class Story;
} // namespace Data

namespace Main {
class Session;
} // namespace Main

namespace Ui::Menu {
struct MenuCallback;
} // namespace Ui::Menu

namespace Tele::Scripting {

void AddStoriesNatives(JSContext *ctx, JSValueConst natives);
[[nodiscard]] std::string_view StoriesTypings();

void AddStoryActions(
	const Ui::Menu::MenuCallback &addAction,
	Data::Story *story);
[[nodiscard]] bool InterceptStoryView(
	not_null<Main::Session*> session,
	FullStoryId id,
	bool viewed);

} // namespace Tele::Scripting
