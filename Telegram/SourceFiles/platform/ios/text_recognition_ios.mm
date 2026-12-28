/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "platform/ios/text_recognition_ios.h"

#include "base/platform/ios/base_utilities_ios.h"

#include <QtGui/QImage>

#include <CoreGraphics/CoreGraphics.h>
#include <Vision/Vision.h>

namespace Platform {
namespace TextRecognition {

bool IsAvailable() {
	return true;
}

Result RecognizeText(const QImage &image) {
	auto result = Result();

	@autoreleasepool {
		const auto cgImage = image.toCGImage();
		if (!cgImage) {
			return result;
		}
		const auto cgImageGuard = gsl::finally([&] {
			CGImageRelease(cgImage);
		});

		VNRecognizeTextRequest *request
			= [[[VNRecognizeTextRequest alloc] init] autorelease];
		request.recognitionLevel = VNRequestTextRecognitionLevelAccurate;
		request.automaticallyDetectsLanguage = YES;

		VNImageRequestHandler *handler = [[[VNImageRequestHandler alloc]
			initWithCGImage:cgImage
			options:@{}] autorelease];
		if (![handler performRequests:@[request] error:nil]) {
			return result;
		}

		const auto width = float64(CGImageGetWidth(cgImage));
		const auto height = float64(CGImageGetHeight(cgImage));
		const auto convert = [&](CGRect box) {
			return QRect(
				style::ConvertScale(box.origin.x * width),
				style::ConvertScale(
					(1. - box.origin.y - box.size.height) * height),
				style::ConvertScale(box.size.width * width),
				style::ConvertScale(box.size.height * height));
		};
		result.coordinateSize = QSize(
			style::ConvertScale(width),
			style::ConvertScale(height));
		for (VNRecognizedTextObservation *entry in request.results) {
			VNRecognizedText *recognized = [entry topCandidates:1].firstObject;
			if (!recognized) {
				continue;
			}
			NSString *text = recognized.string;
			const auto length = NSInteger(text.length);
			auto glyphs = std::vector<QRect>();
			glyphs.reserve(length);
			for (auto i = NSInteger(); i != length; ++i) {
				VNRectangleObservation *box = [recognized
					boundingBoxForRange:NSMakeRange(i, 1)
					error:nil];
				glyphs.push_back(box ? convert(box.boundingBox) : QRect());
			}
			result.items.push_back({
				NS2QString(text),
				convert(entry.boundingBox),
				std::move(glyphs),
			});
		}
		result.success = true;
	}

	return result;
}

} // namespace TextRecognition
} // namespace Platform
