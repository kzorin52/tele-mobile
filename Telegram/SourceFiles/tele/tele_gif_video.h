#pragma once

class DocumentData;
class HistoryItem;
class PeerData;

namespace ChatHelpers {
class Show;
} // namespace ChatHelpers

namespace Ui {
struct PreparedFile;
struct PreparedFileInformation;
class PopupMenu;
class Show;
} // namespace Ui

namespace Window {
class SessionController;
} // namespace Window

namespace Tele {

[[nodiscard]] bool SendsAsGif(const Ui::PreparedFile &file, bool album);
[[nodiscard]] bool SendsAsSilentVideo(
	const Ui::PreparedFileInformation &information);
void ApplySilentVideoDefault(Ui::PreparedFile &file);
void KeepSendingAsGif(Ui::PreparedFile &file);
void AddSendAsGifAction(
	not_null<Ui::PopupMenu*> menu,
	const Ui::PreparedFile &file,
	bool available,
	bool album,
	Fn<void()> toggle);
void ToggleSendAsGif(
	Ui::PreparedFile &file,
	std::shared_ptr<Ui::Show> show);
void AddResendAsGifAction(
	not_null<Ui::PopupMenu*> menu,
	not_null<Window::SessionController*> controller,
	HistoryItem *item);
void AddPanelGifAsVideoAction(
	not_null<Ui::PopupMenu*> menu,
	std::shared_ptr<ChatHelpers::Show> show,
	DocumentData *document,
	PeerData *peer);

} // namespace Tele
