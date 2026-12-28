/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "platform/ios/system_events_ios.h"

#include "base/platform/ios/base_utilities_ios.h"
#include "logs.h"
#include "platform/mobile/start_url_mobile.h"
#include "platform/platform_lifecycle.h"
#include "platform/platform_media_picker.h"
#include "tele/scripting/tele_script_hooks.h"

#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <QtCore/QUrl>

#include <BackgroundTasks/BackgroundTasks.h>
#include <UIKit/UIKit.h>
#include <objc/runtime.h>

namespace Platform::SystemEvents {
namespace {

using FetchDone = void(^)(UIBackgroundFetchResult);

NSString *const kRefreshTask = @"dev.tele.refresh";
NSString *const kScriptsOff = @"dev.tele.scripts.off";
constexpr auto kRefreshDelay = 15 * 60;

void SetMethod(Class to, Protocol *protocol, SEL selector, id block) {
	const auto description = protocol_getMethodDescription(
		protocol,
		selector,
		NO,
		YES);
	class_replaceMethod(
		to,
		selector,
		imp_implementationWithBlock(block),
		description.types);
}

void OpenShortcut(UIApplicationShortcutItem *item) {
	if ([item.type isEqualToString:kScriptsOff]) {
		Tele::Scripting::TurnOffAllScripts();
	} else if (item) {
		OpenStartUrl(QUrl(NS2QString(item.type)));
	}
}

[[nodiscard]] QUrl TakeFile(NSURL *url) {
	const auto access = [url startAccessingSecurityScopedResource];
	const auto guard = gsl::finally([&] {
		if (access) {
			[url stopAccessingSecurityScopedResource];
		}
	});
	NSString *path = [Q2NSString(MediaPicker::CreateTemporaryFolder())
		stringByAppendingPathComponent:url.lastPathComponent];
	NSError *error = nil;
	if (![[NSFileManager defaultManager]
			copyItemAtPath:url.path
			toPath:path
			error:&error]) {
		LOG(("App Error: Could not take an opened file: %1"
			).arg(NS2QString(error.localizedDescription)));
		return QUrl();
	}
	return QUrl::fromLocalFile(NS2QString(path));
}

void OpenUrls(NSSet<UIOpenURLContext*> *contexts) {
	for (UIOpenURLContext *context in contexts) {
		NSURL *url = context.URL;
		const auto parsed = url.fileURL
			? TakeFile(url)
			: QUrl::fromNSURL(url);
		if (!parsed.isEmpty()) {
			OpenStartUrl(parsed);
		}
	}
}

void ScheduleRefresh() {
	if (PushReady()) {
		return;
	}
	BGAppRefreshTaskRequest *request = [[[BGAppRefreshTaskRequest alloc]
		initWithIdentifier:kRefreshTask] autorelease];
	request.earliestBeginDate = [NSDate
		dateWithTimeIntervalSinceNow:kRefreshDelay];
	NSError *error = nil;
	if (![[BGTaskScheduler sharedScheduler]
			submitTaskRequest:request
			error:&error]) {
		LOG(("App Info: Background refresh is not available: %1"
			).arg(NS2QString(error.localizedDescription)));
	}
}

void RegisterRefresh() {
	[[BGTaskScheduler sharedScheduler]
		registerForTaskWithIdentifier:kRefreshTask
		usingQueue:dispatch_get_main_queue()
		launchHandler:^(BGTask *task) {
			ScheduleRefresh();
			[task retain];
			PushReceived({}, [=] {
				[task setTaskCompletedWithSuccess:YES];
				[task release];
			});
		}];
	[[NSNotificationCenter defaultCenter]
		addObserverForName:UIApplicationDidEnterBackgroundNotification
		object:nil
		queue:nil
		usingBlock:^(NSNotification *notification) {
			ScheduleRefresh();
		}];
}

void HookApplication(Class to) {
	const auto protocol = @protocol(UIApplicationDelegate);
	SetMethod(
		to,
		protocol,
		@selector(application:didRegisterForRemoteNotificationsWithDeviceToken:),
		^(id self, UIApplication *application, NSData *token) {
			PushTokenReceived(token);
		});
	SetMethod(
		to,
		protocol,
		@selector(application:didFailToRegisterForRemoteNotificationsWithError:),
		^(id self, UIApplication *application, NSError *error) {
			PushTokenFailed(error);
		});
	SetMethod(
		to,
		protocol,
		@selector(application:didReceiveRemoteNotification:fetchCompletionHandler:),
		^(
				id self,
				UIApplication *application,
				NSDictionary *data,
				FetchDone completion) {
			const auto done = Block_copy(completion);
			PushReceived(ParseDictionary(data), [=] {
				done(UIBackgroundFetchResultNewData);
				Block_release(done);
			});
		});
}

void HookScene(Class to) {
	const auto connect = @selector(scene:willConnectToSession:options:);
	using Connect = void(*)(
		id,
		SEL,
		UIScene*,
		UISceneSession*,
		UISceneConnectionOptions*);
	const auto original = reinterpret_cast<Connect>(
		class_getMethodImplementation(to, connect));
	SetMethod(
		to,
		@protocol(UISceneDelegate),
		connect,
		^(
				id self,
				UIScene *scene,
				UISceneSession *session,
				UISceneConnectionOptions *options) {
			OpenShortcut(options.shortcutItem);
			original(self, connect, scene, session, options);
		});
	SetMethod(
		to,
		@protocol(UIWindowSceneDelegate),
		@selector(windowScene:performActionForShortcutItem:completionHandler:),
		^(
				id self,
				UIWindowScene *scene,
				UIApplicationShortcutItem *item,
				void (^completion)(BOOL)) {
			OpenShortcut(item);
			completion(YES);
		});
	SetMethod(
		to,
		@protocol(UISceneDelegate),
		@selector(scene:openURLContexts:),
		^(id self, UIScene *scene, NSSet<UIOpenURLContext*> *contexts) {
			OpenUrls(contexts);
		});
}

__attribute__((constructor)) void Install() {
	@autoreleasepool {
		const auto application = NSClassFromString(
			@"QIOSApplicationDelegate");
		const auto scene = NSClassFromString(@"QIOSWindowSceneDelegate");
		if (!application || !scene) {
			NSLog(@"tele: Qt delegate classes were not found.");
			return;
		}
		HookApplication(application);
		HookScene(scene);
		StartNotifications();
		RegisterRefresh();
		[[NSNotificationCenter defaultCenter]
			addObserverForName:UIApplicationDidFinishLaunchingNotification
			object:nil
			queue:nil
			usingBlock:^(NSNotification *notification) {
				StartPush();
			}];
	}
}

} // namespace

QJsonObject ParseDictionary(NSDictionary *data) {
	@autoreleasepool {
		if (!data || ![NSJSONSerialization isValidJSONObject:data]) {
			return {};
		}
		return QJsonDocument::fromJson(QByteArray::fromNSData(
			[NSJSONSerialization
				dataWithJSONObject:data
				options:0
				error:nil])).object();
	}
}

Fn<void()> LimitWait(Fn<void()> done) {
	const auto shared = std::make_shared<Fn<void()>>(std::move(done));
	const auto result = [=] {
		if (const auto callback = base::take(*shared)) {
			callback();
		}
	};
	dispatch_after(
		dispatch_time(DISPATCH_TIME_NOW, 15 * NSEC_PER_SEC),
		dispatch_get_main_queue(),
		^{ result(); });
	return result;
}

} // namespace Platform::SystemEvents

namespace Platform {

void SetScriptsOffShortcut(const QString &title) {
	@autoreleasepool {
		NSArray<UIApplicationShortcutItem*> *items = @[];
		if (!title.isEmpty()) {
			UIApplicationShortcutItem *item = [[[UIApplicationShortcutItem alloc]
				initWithType:SystemEvents::kScriptsOff
				localizedTitle:Q2NSString(title)
				localizedSubtitle:nil
				icon:[UIApplicationShortcutIcon
					iconWithSystemImageName:@"stop.circle"]
				userInfo:nil] autorelease];
			items = @[item];
		}
		[UIApplication sharedApplication].shortcutItems = items;
	}
}

} // namespace Platform
