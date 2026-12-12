#pragma once

#include "tele/scripting/tele_script_engine.h"

#include <string_view>

namespace Tele::Scripting {

void AddMoneyNatives(JSContext *ctx, JSValueConst natives);
[[nodiscard]] std::string_view MoneyTypings();

} // namespace Tele::Scripting
