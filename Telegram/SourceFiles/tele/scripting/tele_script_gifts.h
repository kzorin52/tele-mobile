#pragma once

#include "tele/scripting/tele_script_engine.h"
#include "tele/scripting/tele_script_permissions.h"

#include <string_view>
#include <vector>

namespace Tele::Scripting {

void AddGiftsNatives(JSContext *ctx, JSValueConst natives);
[[nodiscard]] std::string_view GiftsTypings();
[[nodiscard]] std::vector<Grant> GiftPaymentGrants(
	std::string_view method,
	std::string_view bytes);

} // namespace Tele::Scripting
