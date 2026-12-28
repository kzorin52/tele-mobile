/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "platform/mobile/file_utilities_mobile.h"

#include "base/platform/base_platform_file_utilities.h"
#include "core/application.h"
#include "lang/lang_keys.h"
#include "platform/platform_media_picker.h"
#include "tele/tele_lowercase.h"
#include "ui/toast/toast.h"

#include <QtCore/QDir>
#include <QtCore/QRegularExpression>
#include <QtCore/QStandardPaths>
#include <QtCore/QTimer>

namespace Platform {
namespace {

constexpr auto kExportCheckInterval = crl::time(500);
constexpr auto kExportChecksLimit = 2 * 60 * 30;

[[nodiscard]] bool IsImageExtension(const QString &extension) {
	static const auto kList = QStringList{
		u"jpg"_q,
		u"jpeg"_q,
		u"png"_q,
		u"gif"_q,
		u"webp"_q,
		u"heic"_q,
		u"heif"_q,
	};
	return kList.contains(extension);
}

[[nodiscard]] bool IsVideoExtension(const QString &extension) {
	static const auto kList = QStringList{
		u"mp4"_q,
		u"mov"_q,
		u"m4v"_q,
	};
	return kList.contains(extension);
}

[[nodiscard]] QStringList FilterExtensions(const QString &section) {
	static const auto kExpression = QRegularExpression(
		u"\\*\\.([A-Za-z0-9_-]+)"_q);
	auto result = QStringList();
	auto i = kExpression.globalMatch(section);
	while (i.hasNext()) {
		result.push_back(i.next().captured(1).toLower());
	}
	return result;
}

[[nodiscard]] MediaPicker::Request ParseFilter(
		const QString &filter,
		bool multiple) {
	auto result = MediaPicker::Request{ .multiple = multiple };
	auto first = true;
	auto any = false;
	for (const auto &section : filter.split(u";;"_q)) {
		const auto extensions = FilterExtensions(section);
		if (extensions.isEmpty()) {
			any = true;
		}
		if (std::exchange(first, false)) {
			result.photos = extensions.isEmpty()
				|| ranges::any_of(extensions, IsImageExtension);
			result.videos = extensions.isEmpty()
				|| ranges::any_of(extensions, IsVideoExtension);
		}
		result.extensions += extensions;
	}
	if (any) {
		result.extensions.clear();
	}
	return result;
}

[[nodiscard]] base::flat_set<QString> &Exports() {
	static auto result = base::flat_set<QString>();
	return result;
}

[[nodiscard]] QString ExportPath(
		const QString &initialPath,
		const QString &filter) {
	auto name = QFileInfo(initialPath).fileName();
	if (name.isEmpty()) {
		name = u"file"_q;
	}
	auto extension = QFileInfo(name).suffix().toLower();
	if (extension.isEmpty()) {
		const auto list = FilterExtensions(filter);
		if (!list.isEmpty()) {
			extension = list.front();
			name += '.' + extension;
		}
	}
	const auto media = IsImageExtension(extension)
		|| IsVideoExtension(extension);
	const auto folder = media
		? MediaPicker::CreateTemporaryFolder()
		: FileDialog::DownloadsFolder();
	return filedialogNextFilename(name, QString(), folder);
}

void ShowExported(const QString &filepath) {
	const auto extension = QFileInfo(filepath).suffix().toLower();
	if (!IsImageExtension(extension) && !IsVideoExtension(extension)) {
		MediaPicker::Share(filepath);
		return;
	}
	MediaPicker::SaveToPhotos(
		filepath,
		IsVideoExtension(extension),
		[=](bool saved) {
			if (!saved) {
				MediaPicker::Share(filepath);
				return;
			} else if (!Core::IsAppLaunched() || Core::Quitting()) {
				return;
			}
			const auto text = Tele::Lower(u"Saved to Photos"_q);
			if (const auto parent = Core::App().getFileDialogParent()) {
				Ui::Toast::Show(parent, text);
			} else {
				Ui::Toast::Show(text);
			}
		});
}

void FinishExport(const QString &filepath) {
	if (Exports().remove(filepath)) {
		crl::on_main([=] { ShowExported(filepath); });
	}
}

void CheckExport(const QString &filepath, int64 lastSize, int checks) {
	if (!Exports().contains(filepath)) {
		return;
	}
	const auto info = QFileInfo(filepath);
	const auto size = info.exists() ? info.size() : int64();
	if (size > 0 && size == lastSize) {
		FinishExport(filepath);
	} else if (checks < kExportChecksLimit) {
		QTimer::singleShot(kExportCheckInterval, qApp, [=] {
			CheckExport(filepath, size, checks + 1);
		});
	} else {
		Exports().remove(filepath);
	}
}

} // namespace

namespace File {
namespace Unfused {

bool UnsafeShowOpenWithDropdown(const QString &filepath) {
	return false;
}

bool UnsafeShowOpenWith(const QString &filepath) {
	MediaPicker::Share(filepath);
	return true;
}

void UnsafeLaunch(const QString &filepath) {
	MediaPicker::Preview(filepath);
}

} // namespace Unfused

QString UrlToLocal(const QUrl &url) {
	return ::File::internal::UrlToLocalDefault(url);
}

void PostprocessDownloaded(const QString &filepath) {
	FinishExport(filepath);
}

void Start() {
	MediaPicker::Start();
}

void ShowInFolder(const QString &filepath) {
	MediaPicker::Share(filepath);
}

void TrackExport(const QString &filepath) {
	InvokeQueued(qApp, [=] { CheckExport(filepath, 0, 0); });
}

} // namespace File

namespace FileDialog {

bool Get(
		QPointer<QWidget> parent,
		QStringList &files,
		QByteArray &remoteContent,
		const QString &caption,
		const QString &filter,
		::FileDialog::internal::Type type,
		QString startFile) {
	using Type = ::FileDialog::internal::Type;
	if (type != Type::WriteFile) {
		return false;
	}
	const auto path = ExportPath(startFile, filter);
	Exports().emplace(path);
	files = QStringList(path);
	return true;
}

void Open(
		QPointer<QWidget> parent,
		const QString &filter,
		bool multiple,
		Fn<void(::FileDialog::OpenResult &&result)> callback,
		Fn<void()> failed) {
	const auto finish = [] {
		if (!Core::IsAppLaunched() || Core::Quitting()) {
			return false;
		}
		Core::App().notifyFileDialogShown(false);
		return true;
	};
	Core::App().notifyFileDialogShown(true);
	const auto cancelled = [=] {
		if (finish() && failed) {
			failed();
		}
	};
	const auto request = ParseFilter(filter, multiple);
	const auto show = [=](MediaPicker::Source source) {
		MediaPicker::Show(request, source, [=](QStringList &&paths) {
			if (finish() && callback) {
				callback({ .paths = std::move(paths) });
			}
		}, cancelled);
	};
	const auto preferred = Tele::Mobile::TakePreferredMediaSource();
	if (!request.photos && !request.videos) {
		show(MediaPicker::Source::Files);
		return;
	} else if (preferred != MediaPicker::Source::Ask) {
		show(preferred);
		return;
	}
	Tele::Mobile::ShowMediaMenu(parent, {
		.library = ((request.photos && request.videos)
			? tr::lng_attach_photo_or_video
			: request.photos
			? tr::lng_attach_photo
			: tr::lng_in_dlg_video)(tr::now),
		.camera = MediaPicker::CameraAvailable(),
		.chosen = show,
		.cancelled = cancelled,
	});
}

QString DownloadsFolder() {
	const auto result = QStandardPaths::writableLocation(
		QStandardPaths::DownloadLocation) + '/';
	QDir().mkpath(result);
	return result;
}

} // namespace FileDialog
} // namespace Platform
