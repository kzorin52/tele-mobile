#pragma once

namespace Tele {

struct CrashDumpZip {
	QString name;
	QByteArray zip;
	QString note;
};

[[nodiscard]] bool CollectCrashReports();
[[nodiscard]] QString CrashReportUrl(const QString &query);
[[nodiscard]] qint64 MaxRawDumpSize();
[[nodiscard]] qint64 MaxDumpZipSize();
[[nodiscard]] CrashDumpZip ZipCrashDump(
	const QString &path,
	const QString &name);
[[nodiscard]] QByteArray WithDumpNote(
	QByteArray report,
	const QString &note);
[[nodiscard]] QByteArray WithReportNotes(
	QByteArray report,
	const QStringList &notes);
[[nodiscard]] QString CrashTitle(
	const QByteArray &report,
	const QStringList &notes);
[[nodiscard]] QString CrashId(const QString &minidumpName);

} // namespace Tele
