/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "platform/ios/file_utilities_ios.h"

#include "base/platform/base_platform_file_utilities.h"
#include "base/platform/ios/base_utilities_ios.h"
#include "core/application.h"
#include "lang/lang_keys.h"
#include "platform/ios/media_picker_ios.h"
#include "tele/tele_lowercase.h"
#include "ui/toast/toast.h"

#include <QtCore/QBuffer>
#include <QtCore/QDir>
#include <QtCore/QRegularExpression>
#include <QtCore/QStandardPaths>
#include <QtCore/QTimer>
#include <QtGui/QImage>
#include <QtGui/qutimimeconverter.h>

#include <ImageIO/ImageIO.h>

namespace Platform {
namespace {

constexpr auto kExportCheckInterval = crl::time(500);
constexpr auto kExportChecksLimit = 2 * 60 * 30;

const auto kImageMime = u"application/x-qt-image"_q;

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

[[nodiscard]] QImage ReadPasteboardImage(const QByteArray &bytes) {
	@autoreleasepool {

	const auto source = CGImageSourceCreateWithData(
		(CFDataRef)bytes.toRawNSData(),
		nullptr);
	if (!source) {
		return QImage();
	}
	const auto guard = gsl::finally([&] { CFRelease(source); });
	NSDictionary *properties = [(NSDictionary*)
		CGImageSourceCopyPropertiesAtIndex(source, 0, nullptr) autorelease];
	const auto side = std::max(
		[properties[(id)kCGImagePropertyPixelWidth] intValue],
		[properties[(id)kCGImagePropertyPixelHeight] intValue]);
	if (side <= 0) {
		return QImage();
	}
	const auto image = CGImageSourceCreateThumbnailAtIndex(
		source,
		0,
		(CFDictionaryRef)@{
			(id)kCGImageSourceCreateThumbnailFromImageAlways: @YES,
			(id)kCGImageSourceCreateThumbnailWithTransform: @YES,
			(id)kCGImageSourceThumbnailMaxPixelSize: @(side),
		});
	if (!image) {
		return QImage();
	}
	const auto imageGuard = gsl::finally([&] { CGImageRelease(image); });
	const auto width = CGImageGetWidth(image);
	const auto height = CGImageGetHeight(image);
	auto result = QImage(
		int(width),
		int(height),
		QImage::Format_ARGB32_Premultiplied);
	if (result.isNull()) {
		return QImage();
	}
	result.fill(Qt::transparent);
	const auto space = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
	const auto context = CGBitmapContextCreate(
		result.bits(),
		width,
		height,
		8,
		result.bytesPerLine(),
		space,
		(uint32_t(kCGImageAlphaPremultipliedFirst)
			| uint32_t(kCGBitmapByteOrder32Host)));
	CGColorSpaceRelease(space);
	if (!context) {
		return QImage();
	}
	CGContextDrawImage(context, CGRectMake(0, 0, width, height), image);
	CGContextRelease(context);
	return result;

	}
}

class ImageUtiConverter final : public QUtiMimeConverter {
public:
	QString mimeForUti(const QString &uti) const override {
		static const auto kList = QStringList{
			u"public.png"_q,
			u"public.jpeg"_q,
			u"public.heic"_q,
			u"public.heif"_q,
			u"org.webmproject.webp"_q,
			u"com.compuserve.gif"_q,
		};
		return kList.contains(uti) ? kImageMime : QString();
	}

	QString utiForMime(const QString &mime) const override {
		return (mime == kImageMime) ? u"public.png"_q : QString();
	}

	QVariant convertToMime(
			const QString &mime,
			const QList<QByteArray> &data,
			const QString &uti) const override {
		if (data.isEmpty()) {
			return QVariant();
		}
		auto image = ReadPasteboardImage(data.front());
		return image.isNull() ? QVariant() : QVariant(std::move(image));
	}

	QList<QByteArray> convertFromMime(
			const QString &mime,
			const QVariant &data,
			const QString &uti) const override {
		auto result = QByteArray();
		auto buffer = QBuffer(&result);
		buffer.open(QIODevice::WriteOnly);
		const auto image = qvariant_cast<QImage>(data);
		return image.save(&buffer, "PNG", 90)
			? QList<QByteArray>{ result }
			: QList<QByteArray>();
	}
};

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
	MediaPicker::ClearTemporary();
	static const auto converter = new ImageUtiConverter();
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
