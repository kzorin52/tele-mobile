#pragma once

#include "core/crash_reports.h"

namespace Tele {

void StartFreezeWatchdog();
[[nodiscard]] CrashReports::StartResult WithFreezeReport(
	CrashReports::StartResult result);
[[nodiscard]] int FreezeReportSeconds(const QByteArray &report);
void ForgetFreezeReport();

class FreezeWatchdogPause final {
public:
	FreezeWatchdogPause();
	FreezeWatchdogPause(const FreezeWatchdogPause &) = delete;
	FreezeWatchdogPause &operator=(const FreezeWatchdogPause &) = delete;
	~FreezeWatchdogPause();

};

} // namespace Tele
