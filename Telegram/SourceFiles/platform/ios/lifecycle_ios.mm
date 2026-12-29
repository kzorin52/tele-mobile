/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "platform/mobile/lifecycle_mobile.h"

#include "base/platform/ios/base_utilities_ios.h"
#include "core/sandbox.h"

#include <QtWidgets/QWidget>

#include <UIKit/UIKit.h>
#include <Network/Network.h>
#include <malloc/malloc.h>

namespace Platform {
namespace {

UIView *Cover = nil;

class IosBackgroundTask final : public BackgroundTask {
public:
	explicit IosBackgroundTask(Fn<void()> expired);
	~IosBackgroundTask();

	[[nodiscard]] bool valid() const;

private:
	UIBackgroundTaskIdentifier _id = UIBackgroundTaskInvalid;

};

IosBackgroundTask::IosBackgroundTask(Fn<void()> expired)
: _id([[UIApplication sharedApplication]
	beginBackgroundTaskWithName:@"tele.finish"
	expirationHandler:^{ expired(); }]) {
}

IosBackgroundTask::~IosBackgroundTask() {
	if (valid()) {
		[[UIApplication sharedApplication] endBackgroundTask:_id];
	}
}

bool IosBackgroundTask::valid() const {
	return (_id != UIBackgroundTaskInvalid);
}

void Observe(
		NSNotificationName name,
		Fn<void()> callback,
		rpl::lifetime &lifetime) {
	const auto observer = [[[NSNotificationCenter defaultCenter]
		addObserverForName:name
		object:nil
		queue:nil
		usingBlock:^(NSNotification *notification) {
			callback();
		}] retain];
	lifetime.add([=] {
		[[NSNotificationCenter defaultCenter] removeObserver:observer];
		[observer release];
	});
}

[[nodiscard]] NSArray<UIWindow*> *PresentingWindows() {
	NSMutableArray<UIWindow*> *result = [NSMutableArray array];
	for (UIScene *scene in [UIApplication sharedApplication].connectedScenes) {
		if (![scene isKindOfClass:[UIWindowScene class]]) {
			continue;
		}
		for (UIWindow *window in ((UIWindowScene*)scene).windows) {
			if (window.rootViewController.presentedViewController) {
				[result addObject:window];
			}
		}
	}
	return result;
}

} // namespace

std::unique_ptr<BackgroundTask> StartBackgroundTask(Fn<void()> expired) {
	auto result = std::make_unique<IosBackgroundTask>(std::move(expired));
	return result->valid() ? std::move(result) : nullptr;
}

void WatchMemoryWarnings(Fn<void()> callback, rpl::lifetime &lifetime) {
	Observe(
		UIApplicationDidReceiveMemoryWarningNotification,
		std::move(callback),
		lifetime);
}

void WatchDeviceLock(Fn<void(bool locked)> callback, rpl::lifetime &lifetime) {
	Observe(UIApplicationProtectedDataWillBecomeUnavailable, [=] {
		callback(true);
	}, lifetime);
	Observe(UIApplicationProtectedDataDidBecomeAvailable, [=] {
		callback(false);
	}, lifetime);
}

void WatchNetwork(Fn<void()> changed, rpl::lifetime &lifetime) {
	const auto monitor = nw_path_monitor_create();
	if (!monitor) {
		return;
	}
	__block auto known = false;
	nw_path_monitor_set_update_handler(monitor, ^(nw_path_t path) {
		if (std::exchange(known, true)
			&& nw_path_get_status(path) == nw_path_status_satisfied) {
			changed();
		}
	});
	nw_path_monitor_set_queue(monitor, dispatch_get_main_queue());
	nw_path_monitor_start(monitor);
	lifetime.add([=] {
		nw_path_monitor_cancel(monitor);
		nw_release(monitor);
	});
}

void WatchScreenshots(Fn<void()> callback, rpl::lifetime &lifetime) {
	Observe(
		UIApplicationUserDidTakeScreenshotNotification,
		std::move(callback),
		lifetime);
}

rpl::producer<bool> ScreenRecordedValue() {
	return [](auto consumer) {
		auto lifetime = rpl::lifetime();
		const auto check = [=] {
			consumer.put_next([UIScreen mainScreen].captured == YES);
		};
		Observe(UIScreenCapturedDidChangeNotification, [=] {
			Core::Sandbox::Instance().customEnterFromEventLoop(check);
		}, lifetime);
		check();
		return lifetime;
	};
}

void ReleaseSystemMemory() {
	crl::async([] {
		malloc_zone_pressure_relief(nullptr, 0);
	});
}

void ShowSwitcherCover(not_null<QWidget*> window, QColor color) {
	if (Cover) {
		return;
	}
	UIWindow *parent = reinterpret_cast<UIView*>(window->winId()).window;
	if (!parent) {
		parent = PresentingWindows().firstObject;
	}
	Cover = [[UIView alloc] initWithFrame:parent.bounds];
	Cover.autoresizingMask = UIViewAutoresizingFlexibleWidth
		| UIViewAutoresizingFlexibleHeight;
	Cover.backgroundColor = [UIColor
		colorWithRed:color.redF()
		green:color.greenF()
		blue:color.blueF()
		alpha:1.];
	[parent addSubview:Cover];
}

void HideSwitcherCover() {
	[Cover removeFromSuperview];
	[std::exchange(Cover, nil) release];
}

bool SystemViewShown() {
	return PresentingWindows().count > 0;
}

void CloseSystemViews() {
	for (UIWindow *window in PresentingWindows()) {
		[window.rootViewController
			dismissViewControllerAnimated:NO
			completion:nil];
	}
}

void PrepareWorkingDir(const QString &path) {
	@autoreleasepool {
		NSString *folder = Q2NSString(path);
		NSURL *url = [NSURL fileURLWithPath:folder isDirectory:YES];
		NSError *error = nil;
		if (![url setResourceValue:@YES
				forKey:NSURLIsExcludedFromBackupKey
				error:&error]) {
			LOG(("App Error: Could not exclude '%1' from backup: %2").arg(
				path,
				NS2QString([error localizedDescription])));
		}
		NSDictionary *attributes = @{
			NSFileProtectionKey
				: NSFileProtectionCompleteUntilFirstUserAuthentication
		};
		for (NSString *item in @[
				folder,
				[folder stringByAppendingPathComponent:@"tdata"]]) {
			error = nil;
			if (![[NSFileManager defaultManager]
					setAttributes:attributes
					ofItemAtPath:item
					error:&error]) {
				LOG(("App Error: Could not set protection of '%1': %2").arg(
					NS2QString(item),
					NS2QString([error localizedDescription])));
			}
		}
	}
}

} // namespace Platform
