#pragma once

#include "tele/mobile/mobile_mode.h"

namespace Tele::Mobile {

inline constexpr auto kListRevealDuration = crl::time(300);
inline constexpr auto kListScrollDuration = crl::time(400);

[[nodiscard]] inline crl::time ListRevealDuration(crl::time desktop) {
	return Enabled() ? kListRevealDuration : desktop;
}

[[nodiscard]] inline crl::time ListScrollDuration(crl::time desktop) {
	return Enabled() ? kListScrollDuration : desktop;
}

} // namespace Tele::Mobile
