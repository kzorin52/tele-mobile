#pragma once

class HistoryItem;

namespace Main {
class Session;
} // namespace Main

namespace Tele {

[[nodiscard]] bool EditUploadInComposer(not_null<HistoryItem*> item);
[[nodiscard]] rpl::producer<FullMsgId> LocalEditIdChanges(
	not_null<Main::Session*> session,
	Fn<FullMsgId()> editing);
void FollowLocalEditDrafts(
	not_null<Main::Session*> session,
	rpl::lifetime &lifetime);
bool EditUploadingMessage(
	not_null<HistoryItem*> item,
	const TextWithEntities &caption,
	const Fn<void(mtpRequestId)> &done,
	const Fn<void(const QString &, mtpRequestId)> &fail);

} // namespace Tele
