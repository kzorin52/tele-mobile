#pragma once

#include "tele/tele_file_names.h"

class DocumentData;
class FileLoader;
class PeerData;

namespace Data {
struct FileOrigin;
} // namespace Data

namespace Main {
class Session;
} // namespace Main

namespace Ui::Menu {
struct MenuCallback;
} // namespace Ui::Menu

namespace Window {
class SessionController;
} // namespace Window

namespace Tele {

class DownloadChat final {
public:
	explicit DownloadChat(PeerId peer);
	explicit DownloadChat(FullMsgId item);
	explicit DownloadChat(const Data::FileOrigin &origin);
	DownloadChat(const DownloadChat &) = delete;
	DownloadChat &operator=(const DownloadChat &) = delete;
	~DownloadChat();

private:
	PeerId _was;
	FileNameItem _item;

};

[[nodiscard]] QString BaseDownloadPath(not_null<Main::Session*> session);
[[nodiscard]] QString ChatDownloadPath(
	not_null<Main::Session*> session,
	const QString &path);
[[nodiscard]] QString ChatDownloadPath(
	not_null<Main::Session*> session,
	PeerId peer,
	const QString &path);
[[nodiscard]] QString AutoDownloadFileName(
	not_null<DocumentData*> document,
	const Data::FileOrigin &origin,
	const QString &filename,
	bool fromCloud);
void DownloadWriteFailed(
	not_null<DocumentData*> document,
	FileLoader *loader,
	bool started);
void AddDownloadFolderAction(
	not_null<Window::SessionController*> controller,
	PeerData *peer,
	const Ui::Menu::MenuCallback &addAction);

} // namespace Tele
