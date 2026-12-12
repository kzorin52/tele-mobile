#pragma once

#include "tele/scripting/tele_script_engine.h"

#include <string_view>

namespace Tele::Scripting {

void AddWebSocketNatives(JSContext *ctx, JSValueConst natives);
[[nodiscard]] std::string_view WebSocketTypings();

} // namespace Tele::Scripting
