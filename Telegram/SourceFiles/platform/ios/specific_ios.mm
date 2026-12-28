/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "platform/platform_specific.h"

#include "base/platform/ios/base_utilities_ios.h"
#include "core/version.h"
#include "data/data_location.h"

#include <sys/sysctl.h>

#include <AVFAudio/AVFAudio.h>
#include <AVFoundation/AVFoundation.h>
#include <UIKit/UIKit.h>

namespace Platform {
namespace {

void OpenApplicationSettings() {
	[[UIApplication sharedApplication]
		openURL:[NSURL URLWithString:UIApplicationOpenSettingsURLString]
		options:@{}
		completionHandler:nil];
}

} // namespace

PermissionStatus GetPermissionStatus(PermissionType type) {
	switch (type) {
	case PermissionType::Microphone:
		switch ([[AVAudioApplication sharedInstance] recordPermission]) {
		case AVAudioApplicationRecordPermissionUndetermined:
			return PermissionStatus::CanRequest;
		case AVAudioApplicationRecordPermissionGranted:
			return PermissionStatus::Granted;
		case AVAudioApplicationRecordPermissionDenied:
			return PermissionStatus::Denied;
		}
		break;
	case PermissionType::Camera:
		switch ([AVCaptureDevice
				authorizationStatusForMediaType:AVMediaTypeVideo]) {
		case AVAuthorizationStatusNotDetermined:
			return PermissionStatus::CanRequest;
		case AVAuthorizationStatusAuthorized:
			return PermissionStatus::Granted;
		case AVAuthorizationStatusDenied:
		case AVAuthorizationStatusRestricted:
			return PermissionStatus::Denied;
		}
		break;
	}
	return PermissionStatus::Denied;
}

void RequestPermission(
		PermissionType type,
		Fn<void(PermissionStatus)> resultCallback) {
	const auto done = ^(BOOL granted) {
		crl::on_main([=] {
			resultCallback(granted
				? PermissionStatus::Granted
				: PermissionStatus::Denied);
		});
	};
	switch (type) {
	case PermissionType::Microphone:
		[AVAudioApplication requestRecordPermissionWithCompletionHandler:done];
		break;
	case PermissionType::Camera:
		[AVCaptureDevice
			requestAccessForMediaType:AVMediaTypeVideo
			completionHandler:done];
		break;
	}
}

void OpenSystemSettingsForPermission(PermissionType type) {
	OpenApplicationSettings();
}

bool OpenSystemSettings(SystemSettingsType type) {
	OpenApplicationSettings();
	return true;
}

int64 ClipboardChangeCount() {
	return [[UIPasteboard generalPasteboard] changeCount];
}

void LaunchMaps(const Data::LocationPoint &point, Fn<void()> fail) {
	@autoreleasepool {
		const auto url = u"https://maps.apple.com/?q=Point&z=16&ll=%1,%2"_q
			.arg(point.latAsString(), point.lonAsString());
		[[UIApplication sharedApplication]
			openURL:[NSURL URLWithString:Q2NSString(url)]
			options:@{}
			completionHandler:^(BOOL success) {
				if (!success) {
					crl::on_main([=] { fail(); });
				}
			}];
	}
}

QString LocalizedCurrencyName(
		const QString &currency,
		const QString &languageId) {
	@autoreleasepool {
		NSLocale *locale = [NSLocale localeWithLocaleIdentifier:
			Q2NSString(languageId)];
		NSString *language = locale.languageCode;
		if (!language || ![[NSLocale availableLocaleIdentifiers]
				containsObject:language]) {
			return QString();
		}
		NSString *name = [locale localizedStringForCurrencyCode:
			Q2NSString(currency)];
		return name ? NS2QString(name) : QString();
	}
}

CoreCounts CountCores() {
	const auto read = [](const char *name) {
		auto value = int32();
		auto length = sizeof(value);
		return (!sysctlbyname(name, &value, &length, nullptr, 0)
			&& length == sizeof(value))
			? std::max(int(value), 0)
			: 0;
	};
	return {
		.physical = read("hw.physicalcpu"),
		.performance = read("hw.perflevel0.physicalcpu"),
	};
}

std::vector<QString> KeyboardLanguages() {
	auto result = std::vector<QString>();
	@autoreleasepool {
		for (UITextInputMode *mode in [UITextInputMode activeInputModes]) {
			NSString *language = mode.primaryLanguage;
			if (language.length
				&& ![language isEqualToString:@"emoji"]
				&& ![language isEqualToString:@"dictation"]) {
				result.push_back(NS2QString(language));
			}
		}
	}
	return result;
}

} // namespace Platform

QString psAppDataPath() {
	@autoreleasepool {
		NSURL *url = [[NSFileManager defaultManager]
			URLForDirectory:NSApplicationSupportDirectory
			inDomain:NSUserDomainMask
			appropriateForURL:nil
			create:YES
			error:nil];
		NSString *path = url
			? [url path]
			: [NSHomeDirectory() stringByAppendingPathComponent:
				@"Library/Application Support"];
		return Platform::NS2QString(path) + '/' + AppName.utf16() + '/';
	}
}
