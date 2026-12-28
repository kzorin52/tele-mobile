/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "platform/platform_system_calls.h"

#include "base/call_delayed.h"
#include "base/platform/ios/base_utilities_ios.h"
#include "platform/mobile/helpers_mobile.h"
#include "platform/mobile/pushed_calls_mobile.h"
#include "platform/platform_call_audio.h"

#import <CallKit/CallKit.h>
#include <TargetConditionals.h>

namespace Platform::SystemCalls {
namespace {

constexpr auto kKeepEndedTimeout = 60 * crl::time(1000);
#if TARGET_OS_SIMULATOR
constexpr auto kSimulatedDelay = 5 * crl::time(1000);
#endif // TARGET_OS_SIMULATOR

struct Entry {
	NSUUID *uuid = nil;
	Fn<void(bool)> started;
	bool waiting = false;
	bool attached = false;
	bool answered = false;
	bool ended = false;
	bool muted = false;
	bool video = false;
	bool outgoing = false;
	bool accepted = false;
};

base::flat_map<uint64, Entry> Entries;
Handlers Current;

[[nodiscard]] Entry *Find(uint64 id) {
	const auto i = Entries.find(id);
	return (i != end(Entries)) ? &i->second : nullptr;
}

[[nodiscard]] uint64 FindId(NSUUID *uuid) {
	for (const auto &[id, entry] : Entries) {
		if ([entry.uuid isEqual:uuid]) {
			return id;
		}
	}
	return 0;
}

void Forget(uint64 id) {
	const auto i = Entries.find(id);
	if (i != end(Entries)) {
		[i->second.uuid release];
		Entries.erase(i);
	}
}

void MarkEnded(uint64 id) {
	const auto entry = Find(id);
	if (!entry) {
		return;
	} else if (entry->attached) {
		Forget(id);
		return;
	}
	entry->ended = true;
	base::call_delayed(kKeepEndedTimeout, [=] {
		Forget(id);
	});
}

void Reset() {
	for (const auto &[id, entry] : base::take(Entries)) {
		[entry.uuid release];
		if (entry.started) {
			entry.started(false);
		} else if (entry.attached && Current.end) {
			Current.end(id);
		}
	}
	CallAudio::CallActivatedExternally(false);
}

} // namespace
} // namespace Platform::SystemCalls

@interface TeleCallsDelegate : NSObject<CXProviderDelegate>
@end // @interface TeleCallsDelegate

@implementation TeleCallsDelegate

- (void) providerDidReset:(CXProvider *)provider {
	using namespace Platform::SystemCalls;

	Platform::EnterFromSystem([] { Reset(); });
}

- (void) provider:(CXProvider *)provider
		performStartCallAction:(CXStartCallAction *)action {
	using namespace Platform::SystemCalls;

	const auto id = FindId(action.callUUID);
	if (!id) {
		[action fail];
		return;
	}
	[action fulfill];
	[provider
		reportOutgoingCallWithUUID:action.callUUID
		startedConnectingAtDate:nil];
	Platform::EnterFromSystem([&] {
		const auto entry = Find(id);
		if (!entry) {
			return;
		}
		entry->accepted = true;
		if (const auto started = base::take(entry->started)) {
			started(true);
		}
	});
}

- (void) provider:(CXProvider *)provider
		performAnswerCallAction:(CXAnswerCallAction *)action {
	using namespace Platform::SystemCalls;

	const auto id = FindId(action.callUUID);
	const auto entry = Find(id);
	if (!entry) {
		[action fail];
		return;
	}
	entry->answered = true;
	if (entry->attached && !entry->waiting && Current.answer) {
		Platform::EnterFromSystem([&] { Current.answer(id); });
	}
	[action fulfill];
}

- (void) provider:(CXProvider *)provider
		performEndCallAction:(CXEndCallAction *)action {
	using namespace Platform::SystemCalls;

	const auto id = FindId(action.callUUID);
	const auto entry = Find(id);
	const auto attached = entry && entry->attached;
	MarkEnded(id);
	if (attached && Current.end) {
		Platform::EnterFromSystem([&] { Current.end(id); });
	}
	[action fulfill];
}

- (void) provider:(CXProvider *)provider
		performSetMutedCallAction:(CXSetMutedCallAction *)action {
	using namespace Platform::SystemCalls;

	const auto id = FindId(action.callUUID);
	const auto entry = Find(id);
	if (!entry) {
		[action fail];
		return;
	}
	const auto muted = bool(action.muted);
	if (std::exchange(entry->muted, muted) != muted
		&& entry->attached
		&& Current.mute) {
		Platform::EnterFromSystem([&] { Current.mute(id, muted); });
	}
	[action fulfill];
}

- (void) provider:(CXProvider *)provider
		didActivateAudioSession:(AVAudioSession *)audioSession {
	Platform::EnterFromSystem([] {
		Platform::CallAudio::CallActivatedExternally(true);
	});
}

- (void) provider:(CXProvider *)provider
		didDeactivateAudioSession:(AVAudioSession *)audioSession {
	Platform::EnterFromSystem([] {
		Platform::CallAudio::CallActivatedExternally(false);
	});
}

@end // @implementation TeleCallsDelegate

namespace Platform::SystemCalls {
namespace {

#if TARGET_OS_SIMULATOR
[[nodiscard]] QByteArray Simulated() {
	const auto result = qgetenv("TELE_SIMULATOR_CALLKIT");
	return (result.startsWith("accept") || result.startsWith("refuse"))
		? result
		: QByteArray();
}

#endif // TARGET_OS_SIMULATOR

[[nodiscard]] CXProvider *Provider() {
#if TARGET_OS_SIMULATOR
	if (!Simulated().isEmpty()) {
		return nil;
	}
#endif // TARGET_OS_SIMULATOR
	static const auto result = [] {
		const auto configuration = [[[CXProviderConfiguration alloc] init]
			autorelease];
		configuration.supportsVideo = YES;
		configuration.maximumCallGroups = 1;
		configuration.maximumCallsPerCallGroup = 1;
		configuration.includesCallsInRecents = NO;
		configuration.supportedHandleTypes = [NSSet
			setWithObject:@(CXHandleTypeGeneric)];
		const auto provider = [[CXProvider alloc]
			initWithConfiguration:configuration];
		[provider
			setDelegate:[[TeleCallsDelegate alloc] init]
			queue:nil];
		return provider;
	}();
	return result;
}

[[nodiscard]] CXCallController *Controller() {
	static const auto result = [[CXCallController alloc]
		initWithQueue:dispatch_get_main_queue()];
	return result;
}

[[nodiscard]] CXCallUpdate *MakeUpdate(const CallInfo &call) {
	const auto result = [[[CXCallUpdate alloc] init] autorelease];
	result.remoteHandle = [[[CXHandle alloc]
		initWithType:CXHandleTypeGeneric
		value:Q2NSString(QString::number(call.peerId))] autorelease];
	result.localizedCallerName = Q2NSString(call.name);
	result.hasVideo = call.video;
	result.supportsHolding = NO;
	result.supportsGrouping = NO;
	result.supportsUngrouping = NO;
	result.supportsDTMF = NO;
	return result;
}

Entry &Create(const CallInfo &call) {
	auto &entry = Entries.emplace(call.id, Entry()).first->second;
	entry.uuid = [[NSUUID alloc] init];
	entry.video = call.video;
	return entry;
}

#if TARGET_OS_SIMULATOR
void SimulateRequest(CXAction *action, Fn<void(bool)> done) {
	[action retain];
	crl::on_main([=] {
		const auto delegate = [[TeleCallsDelegate alloc] init];
		if ([action isKindOfClass:[CXAnswerCallAction class]]) {
			[delegate
				provider:Provider()
				performAnswerCallAction:(CXAnswerCallAction*)action];
			CallAudio::CallActivatedExternally(true);
		} else if ([action isKindOfClass:[CXEndCallAction class]]) {
			CallAudio::CallActivatedExternally(false);
		}
		if (done) {
			done(true);
		}
		[delegate release];
		[action release];
	});
}
#endif // TARGET_OS_SIMULATOR

void Request(CXAction *action, Fn<void(bool)> done) {
#if TARGET_OS_SIMULATOR
	if (Simulated().startsWith("accept")) {
		SimulateRequest(action, std::move(done));
		return;
	}
#endif // TARGET_OS_SIMULATOR
	const auto transaction = [[[CXTransaction alloc]
		initWithAction:action] autorelease];
	[Controller()
		requestTransaction:transaction
		completion:^(NSError *error) {
			if (error) {
				LOG(("Calls Error: The system refused an action, %1."
					).arg(int(error.code)));
			}
			if (done) {
				EnterFromSystem([&] { done(!error); });
			}
		}];
}

void EndInSystem(NSUUID *uuid, CXCallEndedReason reason) {
	[Provider() reportCallWithUUID:uuid endedAtDate:nil reason:reason];
}

void Present(
		const CallInfo &call,
		NSUUID *uuid,
		Fn<void(bool)> done) {
	[uuid retain];
	const auto finish = [=](bool accepted) {
		const auto entry = Find(FindId(uuid));
		if (accepted && (!entry || entry->ended)) {
			LOG(("Calls Info: The call ended before the system showed it."));
			EndInSystem(uuid, CXCallEndedReasonRemoteEnded);
		}
		done(accepted);
		[uuid release];
	};
#if TARGET_OS_SIMULATOR
	const auto simulated = Simulated();
	if (!simulated.isEmpty()) {
		const auto accepted = simulated.startsWith("accept");
		base::call_delayed(
			simulated.endsWith("late") ? kSimulatedDelay : 0,
			[=] { finish(accepted); });
		return;
	}
#endif // TARGET_OS_SIMULATOR
	[Provider()
		reportNewIncomingCallWithUUID:uuid
		update:MakeUpdate(call)
		completion:^(NSError *error) {
			const auto code = error ? int(error.code) : 0;
			crl::on_main([=] {
				if (code) {
					LOG(("Calls Error: The system refused a call, %1."
						).arg(code));
				}
				finish(!code);
			});
		}];
}

void Resolve(uint64 id, NSUUID *uuid, bool accepted) {
	const auto entry = Find(id);
	if (!entry || ![entry->uuid isEqual:uuid]) {
		return;
	}
	entry->waiting = false;
	if (entry->ended) {
		return;
	}
	const auto started = base::take(entry->started);
	const auto answer = accepted && entry->attached && entry->answered;
	if (accepted) {
		entry->accepted = true;
	} else {
		Forget(id);
	}
	if (started) {
		started(accepted);
	}
	if (answer) {
		Current.answer(id);
	}
}

void EndUnattached(uint64 id) {
	const auto entry = Find(id);
	if (entry && !entry->attached && !entry->ended) {
		ReportEnded(id, EndReason::Failed);
	}
}

} // namespace

bool Supported() {
#if TARGET_OS_SIMULATOR
	return !qEnvironmentVariableIsEmpty("TELE_SIMULATOR_CALLKIT");
#else // TARGET_OS_SIMULATOR
	return true;
#endif // TARGET_OS_SIMULATOR
}

void SetHandlers(Handlers handlers) {
	Current = std::move(handlers);
}

void ReportPushedCall(const PushedCall &call, Fn<void()> done) {
	const auto id = call.callId;
	const auto info = CallInfo{
		.id = id,
		.peerId = call.peerId,
		.name = call.name,
		.video = call.video,
	};
	const auto known = (Find(id) != nullptr);
	auto &entry = known ? *Find(id) : Create(info);
	const auto uuid = entry.uuid;
	if (!known) {
		entry.waiting = true;
	}
	Present(info, uuid, [=](bool accepted) {
		if (!known) {
			Resolve(id, uuid, accepted);
		}
		if (done) {
			done();
		}
	});
	if (!known) {
		WatchPushedCall(call.selfId, [=] { EndUnattached(id); });
	}
}

void ReportIncoming(const CallInfo &call, Fn<void(bool accepted)> done) {
	const auto id = call.id;
	if (!Supported()) {
		done(false);
		return;
	} else if (const auto entry = Find(id)) {
		entry->attached = true;
		if (entry->ended) {
			Forget(id);
			Current.end(id);
			return;
		}
		[Provider() reportCallWithUUID:entry->uuid updated:MakeUpdate(call)];
		if (entry->waiting) {
			entry->started = std::move(done);
			return;
		}
		entry->accepted = true;
		const auto answered = entry->answered;
		done(true);
		if (answered) {
			Current.answer(id);
		}
		return;
	}
	auto &entry = Create(call);
	const auto uuid = entry.uuid;
	entry.waiting = true;
	entry.attached = true;
	entry.started = std::move(done);
	Present(call, uuid, [=](bool accepted) {
		Resolve(id, uuid, accepted);
	});
}

void ReportOutgoing(const CallInfo &call, Fn<void(bool accepted)> done) {
	const auto id = call.id;
	if (!Supported()) {
		done(false);
		return;
	}
	auto &entry = Create(call);
	entry.attached = true;
	entry.outgoing = true;
	entry.started = std::move(done);
	const auto handle = [[[CXHandle alloc]
		initWithType:CXHandleTypeGeneric
		value:Q2NSString(QString::number(call.peerId))] autorelease];
	const auto action = [[[CXStartCallAction alloc]
		initWithCallUUID:entry.uuid
		handle:handle] autorelease];
	action.video = call.video;
	action.contactIdentifier = nil;
	const auto update = MakeUpdate(call);
	[update retain];
	static_cast<void>(Provider());
	Request(action, [=](bool accepted) {
		const auto entry = Find(id);
		if (!entry) {
		} else if (accepted) {
			[Provider() reportCallWithUUID:entry->uuid updated:update];
		} else {
			const auto started = base::take(entry->started);
			Forget(id);
			if (started) {
				started(false);
			}
		}
		[update release];
	});
}

void ReportConnected(uint64 id) {
	const auto entry = Find(id);
	if (entry && entry->outgoing) {
		[Provider()
			reportOutgoingCallWithUUID:entry->uuid
			connectedAtDate:nil];
	}
}

void ReportVideo(uint64 id, bool video) {
	const auto entry = Find(id);
	if (entry && std::exchange(entry->video, video) != video) {
		const auto update = [[[CXCallUpdate alloc] init] autorelease];
		update.hasVideo = video;
		[Provider() reportCallWithUUID:entry->uuid updated:update];
	}
}

void ReportMuted(uint64 id, bool muted) {
	const auto entry = Find(id);
	if (entry
		&& entry->accepted
		&& std::exchange(entry->muted, muted) != muted) {
		Request([[[CXSetMutedCallAction alloc]
			initWithCallUUID:entry->uuid
			muted:muted] autorelease], nullptr);
	}
}

void ReportEnded(uint64 id, EndReason reason) {
	const auto entry = Find(id);
	if (!entry || entry->ended) {
		return;
	}
	const auto native = [&] {
		switch (reason) {
		case EndReason::Failed: return CXCallEndedReasonFailed;
		case EndReason::RemoteEnded: return CXCallEndedReasonRemoteEnded;
		case EndReason::Unanswered: return CXCallEndedReasonUnanswered;
		case EndReason::AnsweredElsewhere:
			return CXCallEndedReasonAnsweredElsewhere;
		}
		Unexpected("Reason in SystemCalls::ReportEnded.");
	}();
	EndInSystem(entry->uuid, native);
	Forget(id);
}

void RequestAnswer(uint64 id) {
	const auto entry = Find(id);
	if (entry && !std::exchange(entry->answered, true)) {
		Request([[[CXAnswerCallAction alloc]
			initWithCallUUID:entry->uuid] autorelease], nullptr);
	}
}

void RequestEnd(uint64 id) {
	const auto entry = Find(id);
	if (!entry || entry->ended) {
		return;
	}
	const auto uuid = [entry->uuid retain];
	Forget(id);
	Request([[[CXEndCallAction alloc]
		initWithCallUUID:uuid] autorelease], [=](bool accepted) {
		if (!accepted) {
			EndInSystem(uuid, CXCallEndedReasonRemoteEnded);
		}
		[uuid release];
	});
}

} // namespace Platform::SystemCalls
