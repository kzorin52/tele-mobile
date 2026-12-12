#pragma once

namespace Tele {

void ApplyLaunchFlags(const QMap<QByteArray, QStringList> &parsed);

[[nodiscard]] bool ServerOffForLaunch();
[[nodiscard]] bool UpdatesOffForLaunch();
[[nodiscard]] bool OfflineForLaunch();
[[nodiscard]] QStringList LaunchFlagArguments();

} // namespace Tele
