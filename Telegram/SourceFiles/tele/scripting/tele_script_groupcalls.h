#pragma once

#include "tele/scripting/tele_script_engine.h"

#include <string_view>

namespace Tele::Scripting {

void AddGroupCallsNatives(JSContext *ctx, JSValueConst natives);
[[nodiscard]] std::string_view GroupCallsTypings();

} // namespace Tele::Scripting
