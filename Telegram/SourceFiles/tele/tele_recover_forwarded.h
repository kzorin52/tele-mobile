#pragma once

#include "data/data_msg_id.h"

class History;
class HistoryItem;
class PeerData;

namespace Window {
class SessionController;
} // namespace Window

namespace Tele {

struct RecoveredSource {
	PeerId peer = 0;
	MsgId msgId = 0;
	QString name;
};

[[nodiscard]] ClickHandlerPtr ForwardOriginalLink(
	not_null<const HistoryItem*> item,
	ClickHandlerPtr jump);
void NoteForwardJump(
	not_null<const HistoryItem*> forward,
	not_null<PeerData*> peer,
	MsgId msgId);
[[nodiscard]] bool RecoverForwardedPost(
	not_null<Window::SessionController*> controller,
	not_null<History*> history,
	MsgId msgId);
void DropRecovered(
	not_null<History*> history,
	MsgId msgId,
	const MTPMessage &message);

[[nodiscard]] const RecoveredSource *RecoveredFrom(
	not_null<const HistoryItem*> item);
void SetRecoveredFrom(not_null<HistoryItem*> item, RecoveredSource source);
[[nodiscard]] QString RecoveredFromText(not_null<const HistoryItem*> item);

} // namespace Tele
