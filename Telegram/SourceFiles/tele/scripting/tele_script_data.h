#pragma once

#include "tele/scripting/tele_script_engine.h"

namespace Tele::Scripting {

void AddDataNatives(JSContext *ctx, JSValueConst natives);
[[nodiscard]] std::string_view DataTypings();

} // namespace Tele::Scripting
