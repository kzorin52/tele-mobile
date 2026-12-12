#pragma once

#include <QtCore/QSize>

class QImage;

namespace Ui {
struct PreparedFile;
} // namespace Ui

namespace Tele {

[[nodiscard]] QSize PhotoPaddingSize(QSize size);
// Only for static images sent as photos, after applying editor modifications.
// Bounds the allocation by the normal photo side limit before adding padding.
[[nodiscard]] bool PadPhoto(QImage &image, int sideLimit);
[[nodiscard]] QImage PhotoFilePreview(const Ui::PreparedFile &file);

} // namespace Tele
