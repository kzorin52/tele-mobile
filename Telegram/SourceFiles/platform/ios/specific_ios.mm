/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "platform/ios/specific_ios.h"

#include "base/platform/ios/base_utilities_ios.h"
#include "base/qt_signal_producer.h"
#include "core/version.h"
#include "data/data_location.h"
#include "window/main_window.h"

#include <QtGui/QGuiApplication>

#include <sys/sysctl.h>
#include <sys/un.h>
#include <unistd.h>

#include <AVFAudio/AVFAudio.h>
#include <AVFoundation/AVFoundation.h>
#include <UIKit/UIKit.h>

namespace Platform {
namespace {

constexpr auto kSocketPathLimit = int(sizeof(sockaddr_un::sun_path)) - 1;

void OpenApplicationSettings() {
	[[UIApplication sharedApplication]
		openURL:[NSURL URLWithString:UIApplicationOpenSettingsURLString]
		options:@{}
		completionHandler:nil];
}

} // namespace

void start() {
}

void finish() {
}

QString SingleInstanceLocalServerName(const QString &hash) {
	@autoreleasepool {
		const auto local = NS2QString(NSTemporaryDirectory()) + hash.left(4);
		return (QFile::encodeName(local).size() <= kSocketPathLimit)
			? local
			: (u"/tmp/"_q + hash + '-' + cGUIDStr());
	}
}

bool LocalSocketPeerAllowed(qintptr descriptor) {
	auto uid = uid_t();
	auto gid = gid_t();
	return (descriptor >= 0)
		&& !getpeereid(int(descriptor), &uid, &gid)
		&& (uid == geteuid());
}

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

rpl::producer<bool> ApplicationHiddenValue() {
	return rpl::single(
		QGuiApplication::applicationState()
	) | rpl::then(base::qt_signal_producer(
		qGuiApp,
		&QGuiApplication::applicationStateChanged
	)) | rpl::map([](Qt::ApplicationState state) {
		return (state == Qt::ApplicationSuspended)
			|| (state == Qt::ApplicationHidden);
	}) | rpl::distinct_until_changed();
}

int64 ClipboardChangeCount() {
	return [[UIPasteboard generalPasteboard] changeCount];
}

QImage DefaultApplicationIcon() {
	return Window::Logo();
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
