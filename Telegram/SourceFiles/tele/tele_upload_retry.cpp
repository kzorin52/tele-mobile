#include "tele/tele_upload_retry.h"

#include "mtproto/mtproto_response.h"
#include "tele/tele_lowercase.h"
#include "ui/toast/toast.h"

#include <QtCore/QFile>
#include <QtCore/QRegularExpression>

namespace Tele {

std::optional<int> MissingUploadPart(const MTP::Error &error) {
	static const auto expression = QRegularExpression(
		u"^FILE_PART_(\\d+)_MISSING$"_q);
	const auto match = expression.match(error.type());
	if (!match.hasMatch()) {
		return std::nullopt;
	}
	auto ok = false;
	const auto result = match.captured(1).toInt(&ok);
	return ok ? std::make_optional(result) : std::nullopt;
}

crl::time UploadPartRetryDelay(int retry) {
	return crl::time(1000) << std::clamp(retry - 1, 0, 4);
}

QByteArray ReadUploadPart(
		const QByteArray &content,
		const QString &path,
		int64 offset,
		int size) {
	if (!content.isEmpty()) {
		return (offset < content.size()) ? content.mid(offset, size) : QByteArray();
	}
	auto file = QFile(path);
	if (path.isEmpty()
		|| !file.open(QIODevice::ReadOnly)
		|| !file.seek(offset)) {
		return QByteArray();
	}
	return file.read(size);
}

void UploadPartFailed(const QString &name, const MTP::Error &error) {
	LOG(("Uploader: Part of \"%1\" failed with %2 %3."
		).arg(name
		).arg(error.code()
		).arg(error.type()));
	Ui::Toast::Show(name.isEmpty()
		? Lower(u"Couldn't upload the file: %1"_q).arg(error.type())
		: Lower(u"Couldn't upload %1: %2"_q).arg(name, error.type()));
}

} // namespace Tele
