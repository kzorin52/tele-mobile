#include "tele/tele_demo.h"

#include <QtGui/QImage>

namespace Tele::Demo {

void SetScenario(const QString &path) {
	if (!path.isEmpty()) {
		LOG(("Tele Demo: -teledemo needs a build with TELE_DEMO=ON."));
	}
}

bool Active() {
	return false;
}

void Prepare() {
}

void StartAccount(not_null<Main::Account*> account) {
}

bool Intercept(
		not_null<MTP::Instance*> instance,
		int32 requestId,
		const int32 *data,
		int size) {
	return false;
}

QImage ReactionImage(const QString &emoji, int size, int inner) {
	return QImage();
}

} // namespace Tele::Demo
