#pragma once

#include "base/flat_map.h"

#include <crl/crl_time.h>

namespace Tele::Scripting {

struct HookTiming {
	qint64 calls = 0;
	crl::profile_time total = 0;
	crl::profile_time max = 0;
};

struct HookTimings {
	base::flat_map<QString, HookTiming> hooks;
	QString slowName;
	crl::profile_time slowDuration = 0;
	qint64 slowAt = 0;
};

} // namespace Tele::Scripting
