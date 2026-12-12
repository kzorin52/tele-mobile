#include "tele/tele_crash.h"

#include "base/zlib_help.h"
#include "tele/tele_freeze_watchdog.h"
#include "tele/tele_launch_flags.h"
#include "tele/tele_lowercase.h"
#include "tele/tele_options.h"

namespace Tele {
namespace {

constexpr auto kMegabyte = qint64(1024 * 1024);
constexpr auto kMaxRawDumpSize = 256 * kMegabyte;
constexpr auto kMaxDumpZipSize = 20 * kMegabyte;

[[nodiscard]] QString Megabytes(qint64 size) {
	return QString::number(double(size) / kMegabyte, 'f', 1) + u" MB"_q;
}

[[nodiscard]] QString Limit(qint64 size) {
	return QString::number(size / kMegabyte) + u" MB"_q;
}

[[nodiscard]] CrashDumpZip NotSent(const QString &reason) {
	return { .note = u"Dump: not sent (%1)"_q.arg(reason) };
}

[[nodiscard]] QString SkipReason(const QString &path) {
	const auto info = QFileInfo(path);
	if (path.isEmpty() || !info.exists()) {
		return u"missing"_q;
	} else if (info.size() <= 0) {
		return u"empty file"_q;
	} else if (info.size() > kMaxRawDumpSize) {
		return u"raw %1 > %2"_q.arg(
			Megabytes(info.size()),
			Limit(kMaxRawDumpSize));
	}
	return u"bad file name"_q;
}

} // namespace

bool CollectCrashReports() {
	return !ServerOffForLaunch() && !ServerUrl().isEmpty();
}

QString CrashReportUrl(const QString &query) {
	const auto base = ServerOffForLaunch() ? QString() : ServerUrl();
	return base.isEmpty()
		? QString()
		: (base + u"/v1/crash.php?"_q + query);
}

qint64 MaxRawDumpSize() {
	return kMaxRawDumpSize;
}

qint64 MaxDumpZipSize() {
	return kMaxDumpZipSize;
}

CrashDumpZip ZipCrashDump(const QString &path, const QString &name) {
	if (name.isEmpty()) {
		return NotSent(SkipReason(path));
	}
	auto file = QFile(path);
	if (!file.open(QIODevice::ReadOnly)) {
		return NotSent(u"read error"_q);
	}
	const auto minidump = file.readAll();
	file.close();
	if (minidump.isEmpty()) {
		return NotSent(u"empty file"_q);
	}

	auto zip = zlib::FileToWrite();
	auto info = zip_fileinfo{ { 0, 0, 0, 0, 0, 0 }, 0, 0, 0 };
	const auto utf = name.toUtf8();
	zip.openNewFile(
		utf.constData(),
		&info,
		nullptr,
		0,
		nullptr,
		0,
		nullptr,
		Z_DEFLATED,
		Z_DEFAULT_COMPRESSION);
	zip.writeInFile(minidump.constData(), minidump.size());
	zip.closeFile();
	zip.close();
	if (zip.error() != ZIP_OK) {
		return NotSent(u"zip error %1"_q.arg(zip.error()));
	}
	auto result = zip.result();
	if (result.size() > kMaxDumpZipSize) {
		return NotSent(u"zip %1 > %2"_q.arg(
			Megabytes(result.size()),
			Limit(kMaxDumpZipSize)));
	}
	return {
		.name = QString(name).replace(u".dmp"_q, u".zip"_q),
		.zip = std::move(result),
	};
}

QByteArray WithDumpNote(QByteArray report, const QString &note) {
	if (note.isEmpty()) {
		return report;
	} else if (!report.isEmpty() && !report.endsWith('\n')) {
		report.append('\n');
	}
	return report.append(note.toUtf8()).append('\n');
}

QByteArray WithReportNotes(QByteArray report, const QStringList &notes) {
	auto header = QByteArray();
	for (const auto &note : notes) {
		header.append("Tele-Note: ").append(note.toUtf8()).append('\n');
	}
	return report.prepend(header);
}

QString CrashTitle(const QByteArray &report, const QStringList &notes) {
	const auto freeze = FreezeReportSeconds(report);
	const auto title = Lower((freeze >= 0)
		? u"Last time tele froze"_q
		: u"Last time tele crashed :("_q);
	auto lines = notes;
	if (freeze > 0) {
		lines.push_front(Lower(u"not responding for %1 s"_q).arg(freeze));
	}
	if (lines.isEmpty()) {
		return title;
	}
	return u"<div>%1</div><div style=\"font-weight: normal; color: #808080;\">%2</div>"_q.arg(
		title.toHtmlEscaped(),
		LowerOnly(lines.join(u", "_q)).toHtmlEscaped());
}

QString CrashId(const QString &minidumpName) {
	return minidumpName.isEmpty()
		? u"Crash ID: none"_q
		: u"Crash ID: %1"_q.arg(
			QString(minidumpName).replace(u".dmp"_q, QString()));
}

} // namespace Tele
