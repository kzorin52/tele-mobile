#pragma once

class HistoryItem;
class PeerData;
class PhotoData;
class DocumentData;

namespace ChatHelpers {
class Show;
} // namespace ChatHelpers

namespace Ui {
class FlatLabel;
class PopupMenu;
} // namespace Ui

namespace Window {
class SessionController;
} // namespace Window

namespace Tele {

[[nodiscard]] QString FormatPeerId(not_null<PeerData*> peer);
[[nodiscard]] rpl::producer<TextWithEntities> PeerIdTextValue(
	not_null<PeerData*> peer);
void SetupPeerIdLabel(
	not_null<Ui::FlatLabel*> label,
	not_null<PeerData*> peer,
	not_null<Window::SessionController*> controller);
[[nodiscard]] rpl::producer<TextWithEntities> PeerDcTextValue(
	not_null<PeerData*> peer);
void SetupPeerDcLabel(
	not_null<Ui::FlatLabel*> label,
	not_null<PeerData*> peer,
	not_null<Window::SessionController*> controller);
[[nodiscard]] int MediaDc(PhotoData *photo, DocumentData *document);
[[nodiscard]] QString AppendDc(QString text, int dc, const QString &separator);
void AddCopySetOwnerAction(
	not_null<Ui::PopupMenu*> menu,
	std::shared_ptr<ChatHelpers::Show> show,
	uint64 setId);
[[nodiscard]] QString AppendUploadDate(
	QString text,
	const HistoryItem *item,
	PhotoData *photo,
	DocumentData *document,
	const QString &separator);

} // namespace Tele
