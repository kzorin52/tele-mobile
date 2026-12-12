#pragma once

#include "tele/scripting/tele_script_engine.h"

namespace Tele::Scripting {

void AddTeledataNatives(JSContext *ctx, JSValueConst natives);
[[nodiscard]] std::string_view TeledataTypings();

} // namespace Tele::Scripting
