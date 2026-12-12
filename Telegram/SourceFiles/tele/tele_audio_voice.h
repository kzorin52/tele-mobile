#pragma once

class SendFilesBox;

namespace ChatHelpers {
class Show;
} // namespace ChatHelpers

namespace Data {
class Thread;
} // namespace Data

namespace HistoryView::Controls {
struct VoiceToSend;
} // namespace HistoryView::Controls

namespace Ui {
struct PreparedFile;
class PopupMenu;
} // namespace Ui

namespace Tele {

void AddSendAsVoiceAction(
	not_null<SendFilesBox*> box,
	not_null<Ui::PopupMenu*> menu,
	int index);
void AddDockedVoiceAction(
	not_null<Ui::PopupMenu*> menu,
	std::shared_ptr<ChatHelpers::Show> show,
	not_null<QWidget*> tray,
	Fn<Data::Thread*()> thread,
	const Ui::PreparedFile &file,
	Fn<void()> sent);
[[nodiscard]] auto DockedVoiceRequests(not_null<QWidget*> parent)
-> rpl::producer<HistoryView::Controls::VoiceToSend>;

} // namespace Tele
