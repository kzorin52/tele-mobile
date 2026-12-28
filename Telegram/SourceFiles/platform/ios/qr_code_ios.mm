/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "platform/platform_qr_code.h"

#include "base/platform/ios/base_utilities_ios.h"

#include <CoreImage/CoreImage.h>

namespace Platform {

QString ReadQrCode(const QString &path) {
	@autoreleasepool {

	CIImage *image = [CIImage
		imageWithContentsOfURL:[NSURL fileURLWithPath:Q2NSString(path)]
		options:@{ kCIImageApplyOrientationProperty: @YES }];
	if (!image) {
		return QString();
	}
	CIDetector *detector = [CIDetector
		detectorOfType:CIDetectorTypeQRCode
		context:nil
		options:@{ CIDetectorAccuracy: CIDetectorAccuracyHigh }];
	for (CIFeature *feature in [detector featuresInImage:image]) {
		if ([feature isKindOfClass:[CIQRCodeFeature class]]) {
			NSString *text = [(CIQRCodeFeature*)feature messageString];
			if (text.length) {
				return NS2QString(text);
			}
		}
	}
	return QString();

	}
}

} // namespace Platform
