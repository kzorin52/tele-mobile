#include "tele/tele_repo.h"

namespace Tele {

bool IsRepoUrl(const QString &url, QStringView path) {
	for (const auto repo : {
			u"https://github.com/nitreojs/tele/"_q,
			u"https://github.com/gettele/desktop/"_q }) {
		if (url.startsWith(repo)
			&& QStringView(url).mid(repo.size()).startsWith(path)) {
			return true;
		}
	}
	return false;
}

} // namespace Tele
