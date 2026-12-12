#pragma once

namespace Data {
struct PossibleItemReactions;
} // namespace Data

namespace Tele {

inline constexpr auto kReactionStripMinCount = 4;
inline constexpr auto kReactionStripMaxCount = 12;

[[nodiscard]] int ReactionStripColumns(
	const Data::PossibleItemReactions &reactions,
	int columns,
	int max);

} // namespace Tele
