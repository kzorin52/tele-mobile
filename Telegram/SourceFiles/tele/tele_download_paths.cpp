#include "tele/tele_download_paths.h"

namespace Tele {
namespace {

[[nodiscard]] base::flat_map<const void*, QString> &Paths() {
	static auto result = base::flat_map<const void*, QString>();
	return result;
}

[[nodiscard]] base::flat_map<const void*, QString> &Errors() {
	static auto result = base::flat_map<const void*, QString>();
	return result;
}

} // namespace

void SetDownloadPath(const void *loader, const QString &path) {
	if (path.isEmpty()) {
		Paths().remove(loader);
		Errors().remove(loader);
	} else {
		Paths()[loader] = QDir::cleanPath(path);
	}
}

bool DownloadPathTaken(const QString &path) {
	if (QFileInfo::exists(path)) {
		return true;
	}
	const auto clean = QDir::cleanPath(path);
	for (const auto &[loader, taken] : Paths()) {
		if (!taken.compare(clean, Qt::CaseInsensitive)) {
			return true;
		}
	}
	return false;
}

void SetDownloadError(const void *loader, const QString &error) {
	if (error.isEmpty()) {
		Errors().remove(loader);
	} else {
		Errors()[loader] = error;
	}
}

QString TakeDownloadError(const void *loader) {
	const auto i = Errors().find(loader);
	if (i == end(Errors())) {
		return QString();
	}
	auto result = std::move(i->second);
	Errors().erase(i);
	return result;
}

} // namespace Tele
