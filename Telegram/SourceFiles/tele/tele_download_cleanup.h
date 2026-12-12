#pragma once

namespace Main {
class Session;
} // namespace Main

namespace Window {
class SessionController;
} // namespace Window

namespace Tele {

void StartDownloadCleanup(rpl::lifetime &lifetime);
void NoteDownloaded(not_null<Main::Session*> session, const QString &path);
void SkipDownloadRecording(const QString &path);

[[nodiscard]] rpl::producer<QString> DownloadFolderLabel();
void ShowDownloadFolderBox(not_null<Window::SessionController*> controller);

} // namespace Tele
