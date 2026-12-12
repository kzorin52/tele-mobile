#pragma once

namespace Tele {

struct FloodWait {
	mtpRequestId requestId = 0;
	mtpTypeId request = 0;
	int seconds = 0;
	bool resent = false;
	QString error;
};

[[nodiscard]] int FloodWaitSeconds(const QString &error);

} // namespace Tele
