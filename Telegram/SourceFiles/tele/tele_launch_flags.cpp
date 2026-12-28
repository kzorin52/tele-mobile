#include "tele/tele_launch_flags.h"

#include "tele/mobile/mobile_mode.h"
#include "tele/tele_demo.h"

namespace Tele {
namespace {

bool NoServer = false;
bool NoUpdate = false;
bool Offline = false;
QStringList Arguments;

} // namespace

void ApplyLaunchFlags(const QMap<QByteArray, QStringList> &parsed) {
	Demo::SetScenario(parsed.value("-teledemo").join(QString()));
	Offline = parsed.contains("-teleoffline") || Demo::Active();
	NoServer = Offline || parsed.contains("-noteleserver");
	NoUpdate = Offline || parsed.contains("-noteleupdate");
	Mobile::SetEnabledForLaunch(parsed.contains("-telemobile"));
	Arguments.clear();
	for (const auto flag : {
		"-noteleserver",
		"-noteleupdate",
		"-teleoffline",
		"-telemobile",
	}) {
		if (parsed.contains(flag)) {
			Arguments.push_back(QString::fromLatin1(flag));
		}
	}
	if (Demo::Active()) {
		Arguments.push_back(u"-teledemo"_q);
		Arguments.push_back(parsed.value("-teledemo").join(QString()));
	}
	if (NoServer || NoUpdate) {
		LOG(("Tele: launch flags, server %1, updates %2, offline %3"
			).arg(NoServer ? "off" : "on"
			).arg(NoUpdate ? "off" : "on"
			).arg(Offline ? "yes" : "no"));
	}
}

bool ServerOffForLaunch() {
	return NoServer;
}

bool UpdatesOffForLaunch() {
	return NoUpdate;
}

bool OfflineForLaunch() {
	return Offline;
}

QStringList LaunchFlagArguments() {
	return Arguments;
}

} // namespace Tele
