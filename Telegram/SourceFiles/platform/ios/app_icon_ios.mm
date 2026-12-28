/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "platform/platform_app_icon.h"

#include "base/platform/ios/base_utilities_ios.h"

namespace Platform {
namespace {

constexpr auto kPrefix = "AppIcon-"_cs;

} // namespace

QString CurrentAppIconName() {
	@autoreleasepool {

	const auto name = NS2QString(
		[UIApplication sharedApplication].alternateIconName);
	return name.startsWith(kPrefix.utf16())
		? name.mid(kPrefix.size())
		: QString();

	}
}

void SetAppIconName(const QString &name) {
	@autoreleasepool {

	NSString *icon = name.isEmpty()
		? nil
		: Q2NSString(kPrefix.utf16() + name);
	[[UIApplication sharedApplication]
		setAlternateIconName:icon
		completionHandler:^(NSError *error) {
			if (error) {
				const auto text = NS2QString(error.localizedDescription);
				crl::on_main([=] {
					LOG(("App Error: Could not change the icon: %1"
						).arg(text));
				});
			}
		}];

	}
}

} // namespace Platform
