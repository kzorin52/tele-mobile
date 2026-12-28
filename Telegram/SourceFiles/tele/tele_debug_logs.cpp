#include "tele/tele_debug_logs.h"

#include "tele/tele_lowercase.h"
#include "tele/tele_translations.h"
#include "ui/text/format_values.h"

#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QLoggingCategory>
#include <QtCore/QTime>

namespace Tele {
namespace {

constexpr auto kSwitchEach = 15;

rpl::event_stream<> ClearedEvents;

[[nodiscard]] QStringList FilesInUse() {
	if (!Logs::DebugEnabled()) {
		return {};
	}
	const auto now = QTime::currentTime();
	const auto part = ((now.hour() * 60 + now.minute()) / kSwitchEach)
		* kSwitchEach;
	const auto postfix = u"_%1_%2.txt"_q
		.arg(part / 60, 2, 10, QChar('0'))
		.arg(part % 60, 2, 10, QChar('0'));
	return { u"log"_q + postfix, u"mtp"_q + postfix };
}

[[nodiscard]] QString Files(int count) {
	return Lower(Plural(u"%1 file"_q, u"%1 files"_q, count)).arg(count);
}

struct Scan {
	QFileInfoList files;
	int kept = 0;
};

[[nodiscard]] Scan ScanFolder() {
	const auto inUse = FilesInUse();
	auto result = Scan();
	for (const auto &info : QDir(DebugLogsFolder()).entryInfoList(
			QDir::Files | QDir::Hidden | QDir::System)) {
		if (inUse.contains(info.fileName())) {
			++result.kept;
		} else {
			result.files.push_back(info);
		}
	}
	return result;
}

} // namespace

void LogFrames() {
#ifdef Q_OS_IOS
	if (Logs::DebugEnabled()) {
		QLoggingCategory::setFilterRules(
			u"qt.qpa.gl.debug=true\nqt.qpa.frames.debug=true"_q);
	}
#endif // Q_OS_IOS
}

QStringList DebugLogsToShare() {
	auto result = QStringList();
	for (const auto &info : QDir(DebugLogsFolder()).entryInfoList(
			{ u"log*.txt"_q },
			QDir::Files)) {
		result.push_back(info.absoluteFilePath());
	}
	const auto main = QFileInfo(cWorkingDir() + u"log.txt"_q);
	if (!result.isEmpty() && main.exists()) {
		result.push_back(main.absoluteFilePath());
	}
	return result;
}

QString DebugLogsFolder() {
	return cWorkingDir() + u"DebugLogs"_q;
}

DebugLogsInfo CountDebugLogs() {
	const auto scan = ScanFolder();
	auto result = DebugLogsInfo{
		.files = int(scan.files.size()),
		.kept = scan.kept,
	};
	for (const auto &info : scan.files) {
		result.bytes += info.size();
	}
	return result;
}

QString DebugLogsLabel(const DebugLogsInfo &info) {
	return info.files
		? (Files(info.files)
			+ u", "_q
			+ LowerOnly(Ui::FormatSizeText(info.bytes)))
		: Lower(u"Nothing to clear"_q);
}

QString ClearDebugLogsQuestion(const DebugLogsInfo &info) {
	auto result = Lower(Plural(
		u"Delete %1 file (%2) from DebugLogs?"_q,
		u"Delete %1 files (%2) from DebugLogs?"_q,
		info.files)).arg(info.files).arg(
			LowerOnly(Ui::FormatSizeText(info.bytes)));
	if (info.kept) {
		result += u"\n\n"_q + Lower(Plural(
			u"The %1 file in use stays until it rotates or the app "
			"restarts."_q,
			u"The %1 files in use stay until they rotate or the app "
			"restarts."_q,
			info.kept)).arg(info.kept);
	}
	return result;
}

QString NothingToClearText(const DebugLogsInfo &info) {
	return Lower(info.kept
		? u"Only the logs the app is writing right now are left."_q
		: u"There are no debug logs to clear."_q);
}

void ClearDebugLogs(Fn<void(QString)> done) {
	crl::async([=] {
		const auto scan = ScanFolder();
		auto removed = 0;
		auto kept = scan.kept;
		auto bytes = qint64();
		for (const auto &info : scan.files) {
			const auto size = info.size();
			if (QFile::remove(info.absoluteFilePath())) {
				++removed;
				bytes += size;
			} else {
				++kept;
			}
		}
		crl::on_main([=] {
			auto text = removed
				? Lower(Plural(
					u"Deleted %1 file, %2."_q,
					u"Deleted %1 files, %2."_q,
					removed)).arg(removed).arg(
						LowerOnly(Ui::FormatSizeText(bytes)))
				: Lower(u"Nothing was deleted."_q);
			if (kept) {
				text += ' ' + Lower(Plural(
					u"%1 file in use by the app stayed, it can be cleared "
					"after it rotates or after a restart."_q,
					u"%1 files in use by the app stayed, they can be "
					"cleared after they rotate or after a restart."_q,
					kept)).arg(kept);
			}
			ClearedEvents.fire({});
			if (done) {
				done(text);
			}
		});
	});
}

rpl::producer<> DebugLogsCleared() {
	return ClearedEvents.events();
}

} // namespace Tele
