#pragma once

namespace Tele {

[[nodiscard]] QImage ReadStickerThumbnail(
	const QByteArray &content,
	const QString &filepath,
	QString &filemime);
void RepairTgsUpload(const QString &filepath, QByteArray &content);
[[nodiscard]] bool LacksStickerAttribute(
	const QVector<MTPDocumentAttribute> &attributes);

} // namespace Tele
