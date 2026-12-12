#pragma once

#include "base/unique_qptr.h"
#include "data/data_msg_id.h"

class History;
class HistoryItem;
class PeerData;
class UserData;
class DocumentData;
class PhotoData;
class QPainter;

namespace Data {
struct FileOrigin;
} // namespace Data

namespace Main {
class Session;
} // namespace Main

namespace Dialogs {
struct EntryState;
} // namespace Dialogs

namespace Ui {
class PopupMenu;
class Show;
class IconButtonWithText;
} // namespace Ui

namespace Dialogs::Ui {
using namespace ::Ui;
enum class QuickDialogAction;
} // namespace Dialogs::Ui

namespace Ui::Menu {
struct MenuCallback;
} // namespace Ui::Menu

namespace Window {
class SessionController;
class SectionMemento;
struct SectionShow;
} // namespace Window

namespace Api {
struct MessageToSend;
} // namespace Api

namespace HistoryView {
class ListWidget;
struct ContextMenuRequest;
} // namespace HistoryView

namespace Tele::Secret {

inline constexpr auto kPeerBase = (uint64(1) << 46);
inline constexpr auto kPeerSpan = (uint64(1) << 33);

[[nodiscard]] inline bool IsSecretBare(uint64 bare) {
	return (bare >= kPeerBase)
		&& (bare < kPeerBase + kPeerSpan)
		&& (bare & 1);
}

[[nodiscard]] inline bool IsSecretPeerId(PeerId id) {
	return peerIsUser(id) && IsSecretBare(peerToUser(id).bare);
}

[[nodiscard]] bool IsSecretPeer(const PeerData *peer);
[[nodiscard]] UserData *RealUser(const PeerData *peer);
[[nodiscard]] std::optional<QString> StatusText(not_null<const UserData*> user);

[[nodiscard]] bool InterceptSend(const Api::MessageToSend &message);

[[nodiscard]] bool LoadDocument(
	not_null<DocumentData*> document,
	const Data::FileOrigin &origin,
	const QString &toFile,
	bool autoLoading);
[[nodiscard]] bool LoadPhoto(not_null<PhotoData*> photo);
[[nodiscard]] bool IsSecretDocument(not_null<const DocumentData*> document);

[[nodiscard]] int MessageTtl(not_null<const HistoryItem*> item);
[[nodiscard]] bool IsTimedMedia(not_null<const HistoryItem*> item);
[[nodiscard]] crl::time HoldMediaTtl(not_null<History*> history, MsgId id);
[[nodiscard]] QString TimerText(not_null<const HistoryItem*> item);
[[nodiscard]] bool ShowsTimerButton(not_null<PeerData*> peer);
[[nodiscard]] bool SetupTimerButton(
	not_null<Ui::IconButtonWithText*> button,
	std::shared_ptr<Ui::Show> show,
	not_null<PeerData*> peer);
void ChooseTimer(std::shared_ptr<Ui::Show> show, not_null<PeerData*> peer);

void Setup(not_null<Main::Session*> session);
void LoggedOut(not_null<Main::Session*> session);

[[nodiscard]] int HandleUpdate(
	not_null<Main::Session*> session,
	const MTPUpdate &update);
void HandleDifference(
	not_null<Main::Session*> session,
	const QVector<MTPEncryptedMessage> &messages,
	int qts);
[[nodiscard]] int MissedQts(not_null<Main::Session*> session, int serverQts);
[[nodiscard]] int DifferenceEmpty(not_null<Main::Session*> session);

[[nodiscard]] bool ShowChat(
	not_null<Window::SessionController*> controller,
	PeerId peerId,
	const Window::SectionShow &params);
[[nodiscard]] bool ShowProfile(
	not_null<Window::SessionController*> controller,
	not_null<Window::SectionMemento*> memento,
	const Window::SectionShow &params);
[[nodiscard]] bool FillMenu(
	not_null<Window::SessionController*> controller,
	const Dialogs::EntryState &request,
	const Ui::Menu::MenuCallback &addAction);
void AddStartAction(
	not_null<Window::SessionController*> controller,
	PeerData *peer,
	const Ui::Menu::MenuCallback &addAction);
[[nodiscard]] bool PerformQuickAction(
	not_null<Window::SessionController*> controller,
	not_null<PeerData*> peer,
	Dialogs::Ui::QuickDialogAction action);
[[nodiscard]] bool SkipDialogEntry(
	not_null<History*> history,
	Fn<void()> callback);
[[nodiscard]] int PaintLock(
	QPainter &p,
	not_null<PeerData*> peer,
	QPoint position,
	int outerWidth,
	bool active,
	bool selected);
[[nodiscard]] base::unique_qptr<Ui::PopupMenu> ContextMenu(
	not_null<HistoryView::ListWidget*> list,
	const HistoryView::ContextMenuRequest &request);

} // namespace Tele::Secret
