/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "platform/platform_mobile_notifications.h"

#include "base/platform/ios/base_utilities_ios.h"
#include "lang/lang_keys.h"
#include "platform/ios/system_events_ios.h"
#include "platform/mobile/handler_queue_mobile.h"
#include "platform/mobile/push_payload_mobile.h"
#include "platform/mobile/unsent_reply_mobile.h"

#include <QtCore/QJsonObject>

#include <UIKit/UIKit.h>
#include <UserNotifications/UserNotifications.h>

namespace Platform::MobileNotifications {
namespace {

NSString *const kReplyAction = @"reply";
NSString *const kReadAction = @"markAsRead";
NSString *const kReplyCategory = @"r";
NSString *const kReadCategory = @"c";
NSString *const kTagPrefix = @"tag_";

HandlerQueue<Response> Responses;
std::vector<Fn<bool(const NotificationId &)>> Removing;

[[nodiscard]] UNUserNotificationCenter *Center() {
	return [UNUserNotificationCenter currentNotificationCenter];
}

[[nodiscard]] rpl::variable<Permission> &CurrentPermission() {
	static auto result = rpl::variable<Permission>(Permission::Unknown);
	return result;
}

[[nodiscard]] bool &PermissionLoaded() {
	static auto result = false;
	return result;
}

[[nodiscard]] rpl::event_stream<> &PermissionLoads() {
	static auto result = rpl::event_stream<>();
	return result;
}

void RefreshPermission() {
	[Center() getNotificationSettingsWithCompletionHandler:^(
			UNNotificationSettings *settings) {
		const auto status = settings.authorizationStatus;
		crl::on_main([=] {
			CurrentPermission()
				= (status == UNAuthorizationStatusNotDetermined)
				? Permission::Unknown
				: (status == UNAuthorizationStatusDenied)
				? Permission::Denied
				: Permission::Allowed;
			PermissionLoaded() = true;
			PermissionLoads().fire({});
		});
	}];
}

void RegisterCategories() {
	UNNotificationAction *reply = [UNTextInputNotificationAction
		actionWithIdentifier:kReplyAction
		title:Q2NSString(tr::lng_notification_reply(tr::now))
		options:UNNotificationActionOptionNone
		textInputButtonTitle:Q2NSString(tr::lng_send_button(tr::now))
		textInputPlaceholder:Q2NSString(tr::lng_message_ph(tr::now))];
	UNNotificationAction *read = [UNNotificationAction
		actionWithIdentifier:kReadAction
		title:Q2NSString(tr::lng_context_mark_read(tr::now))
		options:UNNotificationActionOptionNone];
	NSMutableSet *categories = [NSMutableSet set];
	for (NSString *name in @[kReplyCategory, @"m", @"gr", @"gm"]) {
		[categories addObject:[UNNotificationCategory
			categoryWithIdentifier:name
			actions:@[reply, read]
			intentIdentifiers:@[]
			options:UNNotificationCategoryOptionNone]];
	}
	[categories addObject:[UNNotificationCategory
		categoryWithIdentifier:kReadCategory
		actions:@[read]
		intentIdentifiers:@[]
		options:UNNotificationCategoryOptionNone]];
	[Center() setNotificationCategories:categories];
}

[[nodiscard]] NSString *Number(uint64 value) {
	return [NSString stringWithFormat:@"%llu", (unsigned long long)value];
}

[[nodiscard]] NSDictionary *Serialize(const NotificationId &id) {
	const auto &context = id.contextId;
	const auto peer = context.peerId;
	NSString *key = peerIsChannel(peer)
		? @"channel_id"
		: peerIsChat(peer)
		? @"chat_id"
		: @"from_id";
	const auto bare = peerIsChannel(peer)
		? peerToChannel(peer).bare
		: peerIsChat(peer)
		? peerToChat(peer).bare
		: peerToUser(peer).bare;
	return @{
		@"user_id": Number(context.sessionId),
		key: Number(bare),
		@"msg_id": Number(id.msgId.bare),
		@"topic_id": Number(context.topicRootId.bare),
		@"monoforum_id": Number(SerializePeerId(context.monoforumPeerId)),
	};
}

[[nodiscard]] NSString *TagIdentifier(const QString &tag) {
	return [kTagPrefix stringByAppendingString:Q2NSString(tag)];
}

[[nodiscard]] bool Tagged(UNNotification *notification) {
	return [notification.request.identifier hasPrefix:kTagPrefix];
}

[[nodiscard]] NotificationId Parse(UNNotification *notification) {
	return ParsePushPayload(SystemEvents::ParseDictionary(
		notification.request.content.userInfo)).id;
}

[[nodiscard]] UNNotificationAttachment *PrepareUserpic(const QImage &image) {
	NSString *path = [NSTemporaryDirectory()
		stringByAppendingPathComponent:[[[NSUUID UUID] UUIDString]
			stringByAppendingPathExtension:@"png"]];
	if (!image.save(NS2QString(path), "PNG")) {
		return nil;
	}
	NSError *error = nil;
	UNNotificationAttachment *result = [UNNotificationAttachment
		attachmentWithIdentifier:@"userpic"
		URL:[NSURL fileURLWithPath:path]
		options:nil
		error:&error];
	if (!result) {
		LOG(("Notification Error: Could not attach a userpic: %1"
			).arg(NS2QString(error.localizedDescription)));
		[[NSFileManager defaultManager] removeItemAtPath:path error:nil];
	}
	return result;
}

[[nodiscard]] QString SoundName(const Media::Audio::LocalSound &sound) {
	static auto cache = Media::Audio::LocalDiskCache([] {
		NSString *library = NSSearchPathForDirectoriesInDomains(
			NSLibraryDirectory,
			NSUserDomainMask,
			YES).firstObject;
		return NS2QString([library
			stringByAppendingPathComponent:@"Sounds"]);
	}());
	return cache.name(sound) + u".wav"_q;
}

void RemoveNow() {
	auto filters = base::take(Removing);
	[Center() getDeliveredNotificationsWithCompletionHandler:^(
			NSArray<UNNotification*> *notifications) {
		if (!notifications.count) {
			return;
		}
		[notifications retain];
		crl::on_main([=] {
			NSMutableArray<NSString*> *remove = [NSMutableArray array];
			for (UNNotification *notification in notifications) {
				if (Tagged(notification)) {
					continue;
				}
				const auto id = Parse(notification);
				for (const auto &filter : filters) {
					if (filter(id)) {
						[remove addObject:notification.request.identifier];
						break;
					}
				}
			}
			[notifications release];
			if (remove.count) {
				[Center() removeDeliveredNotificationsWithIdentifiers:remove];
			}
		});
	}];
}

} // namespace

void Show(Message &&message) {
	@autoreleasepool {
		const auto &context = message.id.contextId;
		UNMutableNotificationContent *content
			= [[[UNMutableNotificationContent alloc] init] autorelease];
		content.title = Q2NSString(message.title);
		content.subtitle = Q2NSString(message.subtitle);
		content.body = Q2NSString(message.text);
		NSMutableDictionary *info = [[Serialize(message.id)
			mutableCopy] autorelease];
		if (!message.tag.isEmpty()) {
			info[@"tag"] = Q2NSString(message.tag);
			info[@"draft"] = Q2NSString(message.draft);
			info[@"quiet"] = @(message.quiet);
		}
		content.userInfo = info;
		content.threadIdentifier = Q2NSString(u"%1_%2_%3_%4"_q.arg(
			QString::number(context.sessionId),
			QString::number(context.peerId.value),
			QString::number(context.topicRootId.bare),
			QString::number(context.monoforumPeerId.value)));
		content.categoryIdentifier = message.reply
			? kReplyCategory
			: message.markAsRead
			? kReadCategory
			: @"";
		if (message.sound) {
			content.sound = [UNNotificationSound
				soundNamed:Q2NSString(SoundName(message.sound))];
		}
		if (!message.userpic.isNull()) {
			if (const auto userpic = PrepareUserpic(message.userpic)) {
				content.attachments = @[userpic];
			}
		}
		NSString *identifier = !message.tag.isEmpty()
			? TagIdentifier(message.tag)
			: [content.threadIdentifier stringByAppendingFormat:
				@"_%lld",
				(long long)message.id.msgId.bare];
		[Center()
			addNotificationRequest:[UNNotificationRequest
				requestWithIdentifier:identifier
				content:content
				trigger:(message.delay > 0
					? [UNTimeIntervalNotificationTrigger
						triggerWithTimeInterval:(message.delay / 1000.)
						repeats:NO]
					: nil)]
			withCompletionHandler:^(NSError *error) {
				if (error) {
					LOG(("Notification Error: Could not show: %1"
						).arg(NS2QString(error.localizedDescription)));
				}
			}];
	}
}

void Cancel(const QString &tag) {
	@autoreleasepool {
		NSArray<NSString*> *list = @[TagIdentifier(tag)];
		[Center() removePendingNotificationRequestsWithIdentifiers:list];
		[Center() removeDeliveredNotificationsWithIdentifiers:list];
	}
}

void Remove(Fn<bool(const NotificationId &)> filter) {
	if (Removing.empty()) {
		crl::on_main([] { RemoveNow(); });
	}
	Removing.push_back(std::move(filter));
}

void SetBadge(int count) {
	[Center() setBadgeCount:count withCompletionHandler:nil];
}

rpl::producer<Permission> PermissionValue() {
	if (PermissionLoaded()) {
		return CurrentPermission().value();
	}
	RefreshPermission();
	return PermissionLoads().events(
	) | rpl::take(1) | rpl::map([] {
		return CurrentPermission().value();
	}) | rpl::flatten_latest();
}

void RequestPermission() {
	[Center()
		requestAuthorizationWithOptions:(UNAuthorizationOptionAlert
			| UNAuthorizationOptionSound
			| UNAuthorizationOptionBadge)
		completionHandler:^(BOOL granted, NSError *error) {
			if (error) {
				LOG(("Notification Error: Permission request failed: %1"
					).arg(NS2QString(error.localizedDescription)));
			}
			RefreshPermission();
		}];
}

void OpenSettings() {
	[[UIApplication sharedApplication]
		openURL:[NSURL URLWithString:
			UIApplicationOpenNotificationSettingsURLString]
		options:@{}
		completionHandler:nil];
}

void SetResponseHandler(Fn<void(Response &&)> handler) {
	if (handler) {
		@autoreleasepool {
			RegisterCategories();
		}
	}
	Responses.setHandler(std::move(handler));
}

} // namespace Platform::MobileNotifications

@interface TeleNotificationsDelegate
	: NSObject<UNUserNotificationCenterDelegate>
@end

@implementation TeleNotificationsDelegate

- (void) userNotificationCenter:(UNUserNotificationCenter *)center
		willPresentNotification:(UNNotification *)notification
		withCompletionHandler:
			(void (^)(UNNotificationPresentationOptions))completionHandler {
	const auto active = [UIApplication sharedApplication].applicationState
		== UIApplicationStateActive;
	NSNumber *quiet = notification.request.content.userInfo[@"quiet"];
	if (active && quiet.boolValue) {
		completionHandler(UNNotificationPresentationOptionList);
		return;
	}
	completionHandler((active && !Platform::MobileNotifications::Tagged(notification))
		? UNNotificationPresentationOptionNone
		: (UNNotificationPresentationOptionBanner
			| UNNotificationPresentationOptionList
			| UNNotificationPresentationOptionSound));
}

- (void) userNotificationCenter:(UNUserNotificationCenter *)center
		didReceiveNotificationResponse:(UNNotificationResponse *)response
		withCompletionHandler:(void (^)(void))completionHandler {
	using namespace Platform::MobileNotifications;

	NSString *action = response.actionIdentifier;
	if ([action isEqualToString:UNNotificationDismissActionIdentifier]) {
		completionHandler();
		return;
	}
	const auto data = Platform::SystemEvents::ParseDictionary(
		response.notification.request.content.userInfo);
	auto result = Response{
		.id = Platform::ParsePushPayload(data).id,
		.text = data.value(u"draft"_q).toString(),
		.tag = data.value(u"tag"_q).toString(),
	};
	if ([response isKindOfClass:[UNTextInputNotificationResponse class]]) {
		result.type = Response::Type::Reply;
		result.text = Platform::NS2QString(
			((UNTextInputNotificationResponse*)response).userText);
	} else if ([action isEqualToString:kReadAction]) {
		result.type = Response::Type::MarkAsRead;
	}
	Platform::KeepTypedText(result);
	const auto done = Block_copy(completionHandler);
	result.done = Platform::SystemEvents::LimitWait([=] {
		done();
		Block_release(done);
	});
	Responses.deliver(std::move(result));
}

@end

namespace Platform::SystemEvents {

void StartNotifications() {
	static const auto delegate = [[TeleNotificationsDelegate alloc] init];
	[UNUserNotificationCenter currentNotificationCenter].delegate = delegate;
	[[NSNotificationCenter defaultCenter]
		addObserverForName:UIApplicationDidBecomeActiveNotification
		object:nil
		queue:nil
		usingBlock:^(NSNotification *notification) {
			MobileNotifications::RefreshPermission();
		}];
}

} // namespace Platform::SystemEvents
