#pragma once

#include "tele/scripting/tele_script_engine.h"

namespace Tele::Scripting {

void AddWebviewNatives(JSContext *ctx, JSValueConst natives);
[[nodiscard]] std::string_view WebviewTypings();

} // namespace Tele::Scripting
