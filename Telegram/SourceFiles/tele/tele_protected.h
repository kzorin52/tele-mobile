#pragma once

class HistoryItem;
class PeerData;

namespace Main {
class Session;
} // namespace Main

namespace Api {
struct SendAction;
} // namespace Api

namespace Data {
struct ResolvedForwardDraft;
} // namespace Data

namespace Tele {

void SetupProtectedCopies(not_null<Main::Session*> session);

[[nodiscard]] bool AllowsForwarding(not_null<PeerData*> peer);
[[nodiscard]] bool ForbidsForward(not_null<const HistoryItem*> item);
[[nodiscard]] bool ForbidsSaving(not_null<const HistoryItem*> item);
[[nodiscard]] bool AllowsForward(not_null<const HistoryItem*> item);

void SendProtectedCopies(
	Data::ResolvedForwardDraft &draft,
	const Api::SendAction &action);

} // namespace Tele
