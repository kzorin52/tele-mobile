#pragma once

#include "tele/scripting/tele_script_engine.h"

namespace Tele::Scripting {

void AddExtensionNatives(JSContext *ctx, JSValueConst natives);
[[nodiscard]] std::string ExtensionTypings();
[[nodiscard]] const std::vector<QString> &ExtensionScripts();

} // namespace Tele::Scripting
