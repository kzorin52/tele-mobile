#pragma once

class History;

namespace Api {
struct MessageToSend;
struct SendOptions;
} // namespace Api

namespace SendMenu {
struct Details;
} // namespace SendMenu

namespace Ui {
class GenericBox;
class PopupMenu;
} // namespace Ui

namespace Tele {

// Edits your last message instead of sending a new one, if it can.
// While such an edit is in flight, other texts in that chat wait behind it.
[[nodiscard]] bool MergeIntoLastMessage(const Api::MessageToSend &message);
// The same check without side effects, before sending.
[[nodiscard]] bool WouldMerge(const Api::MessageToSend &message);
// A fallback send of text that already went through the send hooks.
[[nodiscard]] bool MergeResending();

void MergeMenu(
	History *history,
	MsgId topicRootId,
	SendMenu::Details &details);
void AddSendAsNewMessage(
	not_null<Ui::PopupMenu*> menu,
	const SendMenu::Details &details,
	Fn<void(Api::SendOptions)> send);

[[nodiscard]] QString NormalizeMergeSeparator(const QString &value);
[[nodiscard]] QString MergeSeparatorLabel(
	const QString &separator,
	const QString &custom);
void MergeSeparatorBox(not_null<Ui::GenericBox*> box);

} // namespace Tele
