#include "tele/tele_sticker_truth.h"

#include "lottie/lottie_animation.h"
#include "lottie/lottie_common.h"
#include "tele/tele_tgs_rules.h"

#include <QtCore/QFile>
#include <QtCore/QMimeDatabase>

namespace Tele {
namespace {

constexpr auto kMaxTgsBytes = 64 * 1024;

[[nodiscard]] QString FileMime(
		const QByteArray &bytes,
		const QString &filepath) {
	const auto database = QMimeDatabase();
	return (bytes.isEmpty() && !filepath.isEmpty())
		? database.mimeTypeForFile(
			filepath,
			QMimeDatabase::MatchContent).name()
		: database.mimeTypeForData(bytes).name();
}

} // namespace

QImage ReadStickerThumbnail(
		const QByteArray &content,
		const QString &filepath,
		QString &filemime) {
	auto bytes = Lottie::ReadContent(content, filepath);
	RepairTgsHeader(bytes);
	const auto bundled = filepath.startsWith(u":/"_q);
	auto result = (!bytes.isEmpty()
		&& (bundled
			|| (bytes.size() <= kMaxTgsBytes
				&& PassesTgsServerChecks(bytes))))
		? Lottie::ReadThumbnail(bytes)
		: QImage();
	if (result.isNull()) {
		filemime = FileMime(bytes, filepath);
	}
	return result;
}

void RepairTgsUpload(const QString &filepath, QByteArray &content) {
	if (!filepath.endsWith(u".tgs"_q, Qt::CaseInsensitive)) {
		return;
	} else if (!content.isEmpty()) {
		RepairTgsHeader(content);
		return;
	}
	auto file = QFile(filepath);
	if (file.size() > kMaxTgsBytes || !file.open(QIODevice::ReadOnly)) {
		return;
	}
	auto bytes = file.readAll();
	if (RepairTgsHeader(bytes)) {
		content = std::move(bytes);
	}
}

bool LacksStickerAttribute(
		const QVector<MTPDocumentAttribute> &attributes) {
	return ranges::none_of(attributes, [](const MTPDocumentAttribute &a) {
		return (a.type() == mtpc_documentAttributeSticker)
			|| (a.type() == mtpc_documentAttributeCustomEmoji);
	});
}

} // namespace Tele
