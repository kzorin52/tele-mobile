/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "platform/platform_mobile_push.h"

#include "base/platform/ios/base_utilities_ios.h"
#include "platform/ios/system_events_ios.h"
#include "platform/mobile/handler_queue_mobile.h"
#include "platform/mobile/push_payload_mobile.h"
#include "platform/platform_system_calls.h"

#include <PushKit/PushKit.h>
#include <UIKit/UIKit.h>

namespace Platform::MobilePush {
namespace {

HandlerQueue<Payload> Payloads;

[[nodiscard]] rpl::variable<State> &CurrentState() {
	static auto result = rpl::variable<State>(State::Unknown);
	return result;
}

[[nodiscard]] rpl::variable<std::vector<Token>> &CurrentTokens() {
	static auto result = rpl::variable<std::vector<Token>>();
	return result;
}

[[nodiscard]] QString ReadEnvironment() {
	@autoreleasepool {
		NSData *profile = [NSData dataWithContentsOfFile:
			[[NSBundle mainBundle]
				pathForResource:@"embedded"
				ofType:@"mobileprovision"]];
		if (!profile) {
			return QString();
		}
		const auto from = [profile
			rangeOfData:[@"<?xml" dataUsingEncoding:NSUTF8StringEncoding]
			options:0
			range:NSMakeRange(0, profile.length)];
		const auto till = [profile
			rangeOfData:[@"</plist>" dataUsingEncoding:NSUTF8StringEncoding]
			options:NSDataSearchBackwards
			range:NSMakeRange(0, profile.length)];
		if (from.location == NSNotFound || till.location == NSNotFound) {
			return QString();
		}
		NSDictionary *plist = [NSPropertyListSerialization
			propertyListWithData:[profile subdataWithRange:NSMakeRange(
				from.location,
				NSMaxRange(till) - from.location)]
			options:NSPropertyListImmutable
			format:nil
			error:nil];
		return NS2QString(plist[@"Entitlements"][@"aps-environment"]);
	}
}

[[nodiscard]] const QString &Environment() {
	static const auto result = ReadEnvironment();
	return result;
}

[[nodiscard]] bool Sandbox() {
#if TARGET_OS_SIMULATOR
	return true;
#else // TARGET_OS_SIMULATOR
	return (Environment() == u"development"_q);
#endif // TARGET_OS_SIMULATOR
}

void SetToken(TokenType type, NSData *data) {
	auto list = CurrentTokens().current();
	list.erase(ranges::remove(list, type, &Token::type), end(list));
	if (data.length) {
		list.push_back({
			.type = type,
			.value = QString::fromLatin1(
				QByteArray::fromNSData(data).toHex()),
			.sandbox = Sandbox(),
		});
	}
	CurrentTokens() = std::move(list);
}

} // namespace

void Request() {
	[[UIApplication sharedApplication] registerForRemoteNotifications];
}

rpl::producer<State> StateValue() {
	return CurrentState().value();
}

rpl::producer<std::vector<Token>> TokensValue() {
	return CurrentTokens().value();
}

void SetPayloadHandler(Fn<void(Payload &&)> handler) {
	Payloads.setHandler(std::move(handler));
}

} // namespace Platform::MobilePush

@interface TeleCallPushDelegate : NSObject<PKPushRegistryDelegate>
@end

@implementation TeleCallPushDelegate

- (void) pushRegistry:(PKPushRegistry *)registry
		didUpdatePushCredentials:(PKPushCredentials *)credentials
		forType:(PKPushType)type {
	NSData *token = [credentials.token retain];
	crl::on_main([=] {
		Platform::MobilePush::SetToken(
			Platform::MobilePush::TokenType::ApnsVoip,
			token);
		[token release];
	});
}

- (void) pushRegistry:(PKPushRegistry *)registry
		didInvalidatePushTokenForType:(PKPushType)type {
	crl::on_main([] {
		Platform::MobilePush::SetToken(
			Platform::MobilePush::TokenType::ApnsVoip,
			nil);
	});
}

- (void) pushRegistry:(PKPushRegistry *)registry
		didReceiveIncomingPushWithPayload:(PKPushPayload *)payload
		forType:(PKPushType)type
		withCompletionHandler:(void (^)(void))completion {
	using namespace Platform;

	const auto data = SystemEvents::ParseDictionary(
		payload.dictionaryPayload);
	const auto parsed = ParsePushPayload(data);
	const auto done = Block_copy(completion);
	SystemCalls::ReportPushedCall({
		.callId = parsed.call.id,
		.peerId = parsed.id.contextId.peerId.value,
		.selfId = parsed.id.contextId.sessionId,
		.name = parsed.call.name,
		.video = parsed.call.video,
	}, [=] {
		done();
		Block_release(done);
	});
	SystemEvents::PushReceived(data, [] {});
}

@end

namespace Platform::SystemEvents {

void StartPush() {
	if (MobilePush::Environment().isEmpty()) {
		return;
	}
	static const auto delegate = [[TeleCallPushDelegate alloc] init];
	static const auto registry = [[PKPushRegistry alloc]
		initWithQueue:dispatch_get_main_queue()];
	registry.delegate = delegate;
	registry.desiredPushTypes = [NSSet setWithObject:PKPushTypeVoIP];
}

void PushTokenReceived(NSData *token) {
	[token retain];
	crl::on_main([=] {
		MobilePush::SetToken(MobilePush::TokenType::Apns, token);
		MobilePush::CurrentState() = MobilePush::State::Ready;
		[token release];
	});
}

void PushTokenFailed(NSError *error) {
	LOG(("Push Info: This copy of the app has no push token: %1"
		).arg(NS2QString(error.localizedDescription)));
	crl::on_main([] {
		MobilePush::CurrentState() = MobilePush::State::Unavailable;
	});
}

void PushReceived(const QJsonObject &data, Fn<void()> done) {
	MobilePush::Payloads.deliver({ .data = data, .done = LimitWait(std::move(done)) });
}

bool PushReady() {
	return MobilePush::CurrentState().current() == MobilePush::State::Ready;
}

} // namespace Platform::SystemEvents
