#include "tele/tele_build.h"

#include "tele/tele_lowercase.h"

namespace Tele {

int BuildNumber() {
	return TELE_BUILD;
}

QString TitleLabel() {
	return (BuildNumber() > 0)
		? u"tele #%1"_q.arg(BuildNumber())
		: u"tele dev"_q;
}

QString BuildLabel() {
	return (BuildNumber() > 0)
		? Lower(u"build #%1"_q).arg(BuildNumber())
		: Lower(u"dev build"_q);
}

} // namespace Tele
