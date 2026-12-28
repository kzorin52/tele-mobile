#pragma once

namespace Tele {

struct DebugLogsInfo {
	int files = 0;
	int kept = 0;
	qint64 bytes = 0;
};

void LogFrames();
[[nodiscard]] QStringList DebugLogsToShare();
[[nodiscard]] QString DebugLogsFolder();
[[nodiscard]] DebugLogsInfo CountDebugLogs();
[[nodiscard]] QString DebugLogsLabel(const DebugLogsInfo &info);
[[nodiscard]] QString ClearDebugLogsQuestion(const DebugLogsInfo &info);
[[nodiscard]] QString NothingToClearText(const DebugLogsInfo &info);
void ClearDebugLogs(Fn<void(QString)> done);
[[nodiscard]] rpl::producer<> DebugLogsCleared();

} // namespace Tele
