/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "platform/ios/pasteboard_ios.h"

#include <QtCore/QBuffer>
#include <QtGui/QImage>
#include <QtGui/qutimimeconverter.h>

#include <Foundation/Foundation.h>
#include <ImageIO/ImageIO.h>

namespace Platform {
namespace {

const auto kImageMime = u"application/x-qt-image"_q;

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

void RegisterPasteboardImages() {
	static const auto converter = new ImageUtiConverter();
}

} // namespace Platform
