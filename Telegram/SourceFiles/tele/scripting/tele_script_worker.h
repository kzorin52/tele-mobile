#pragma once

#include <quickjs.h>

#include <string_view>
#include <vector>

namespace Tele::Scripting {

void AddWorkerNatives(JSContext *ctx, JSValueConst natives);
[[nodiscard]] std::string_view WorkerTypings();
[[nodiscard]] const std::vector<QString> &WorkerScripts();

} // namespace Tele::Scripting
