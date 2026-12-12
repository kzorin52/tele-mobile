#pragma once

#include "tele/scripting/tele_script_engine.h"

namespace Tele::Scripting {

void AddIntlNatives(JSContext *ctx, JSValueConst natives);
[[nodiscard]] std::string_view IntlTypings();

} // namespace Tele::Scripting
