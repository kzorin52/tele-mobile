#pragma once

namespace Tele {

void SetDownloadPath(const void *loader, const QString &path);
[[nodiscard]] bool DownloadPathTaken(const QString &path);
void SetDownloadError(const void *loader, const QString &error);
[[nodiscard]] QString TakeDownloadError(const void *loader);

} // namespace Tele
