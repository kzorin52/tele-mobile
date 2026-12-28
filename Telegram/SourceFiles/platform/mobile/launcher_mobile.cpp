/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "platform/mobile/launcher_mobile.h"

#include "base/base_file_utilities.h"

namespace Platform {

Launcher::Launcher(int argc, char *argv[])
: Core::Launcher(argc, argv) {
}

void Launcher::initHook() {
#ifdef Q_OS_DARWIN
	base::RegisterBundledResources(u"Telegram.rcc"_q);
#endif // Q_OS_DARWIN
}

bool Launcher::launchUpdater(UpdaterLaunch action) {
	return false;
}

} // namespace Platform
