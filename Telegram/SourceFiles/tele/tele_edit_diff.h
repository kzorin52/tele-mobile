#pragma once

#include "ui/text/text_entity.h"

#include <optional>

namespace Tele {

inline constexpr auto kEditDiffMaxTokens = 5000;

[[nodiscard]] std::optional<TextWithEntities> EditDiffText(
	const TextWithEntities &before,
	const TextWithEntities &after);

} // namespace Tele
