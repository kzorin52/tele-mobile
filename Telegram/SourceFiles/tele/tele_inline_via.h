#pragma once

namespace Api {
struct SendAction;
} // namespace Api

namespace InlineBots {
class Result;
} // namespace InlineBots

namespace Tele {

[[nodiscard]] bool SendInlineWithoutVia(
	not_null<InlineBots::Result*> result,
	const Api::SendAction &action,
	std::optional<MsgId> localMessageId,
	const Fn<void(bool)> &done);

} // namespace Tele
