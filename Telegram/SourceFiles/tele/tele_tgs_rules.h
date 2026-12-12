#pragma once

namespace Tele {

struct TgsReport {
	QStringList errors;
	QStringList warnings;
};

inline constexpr auto kTgsMaxBytes = 64 * 1024;
inline constexpr auto kTgsSide = 512;
inline constexpr auto kTgsMaxFrames = 180;

[[nodiscard]] TgsReport CheckTgsSticker(const QByteArray &file);
[[nodiscard]] bool PassesTgsServerChecks(const QByteArray &file);
bool RepairTgsHeader(QByteArray &file);

} // namespace Tele
