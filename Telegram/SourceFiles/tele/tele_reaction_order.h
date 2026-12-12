#pragma once

#include "data/data_message_reaction_id.h"

namespace Data {
struct PossibleItemReactionsRef;
} // namespace Data

namespace Main {
class Session;
} // namespace Main

namespace Tele {

[[nodiscard]] Data::PossibleItemReactionsRef ReactionStripOrder(
	not_null<Main::Session*> session,
	const Data::PossibleItemReactionsRef &reactions);
[[nodiscard]] Data::PossibleItemReactionsRef ApplyReactionOrder(
	not_null<Main::Session*> session,
	const Data::PossibleItemReactionsRef &reactions,
	const std::vector<Data::ReactionId> &order);
[[nodiscard]] std::vector<Data::ReactionId> ParseReactionOrder(
	const QString &value);
[[nodiscard]] QString SerializeReactionOrder(
	const std::vector<Data::ReactionId> &list);
[[nodiscard]] int PinnedReactionsCount(
	const std::vector<Data::ReactionId> &list);
[[nodiscard]] QString NormalizeReactionOrder(const QString &value);

} // namespace Tele
