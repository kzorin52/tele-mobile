/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "platform/mobile/audio_session_mobile.h"

#include "base/platform/ios/base_utilities_ios.h"
#include "tele/tele_lowercase.h"

#include <AudioToolbox/AudioToolbox.h>
#include <AVFAudio/AVFAudio.h>
#include <UIKit/UIKit.h>

#include <array>
#include <atomic>

namespace Platform {
namespace AudioSession {
namespace {

using CallAudio::CallRoute;
using CallAudio::kEarpieceRouteId;
using CallAudio::kSpeakerRouteId;

std::atomic<bool> Background = false;
UIBackgroundTaskIdentifier BackgroundTask = UIBackgroundTaskInvalid;

bool Check(const char *action, BOOL success, NSError *error) {
	if (!success) {
		LOG(("Audio Session Error: %1, %2").arg(
			QString::fromLatin1(action),
			NS2QString([error description])));
	}
	return success;
}

[[nodiscard]] bool OutputLost(NSDictionary *info) {
	const auto reason = [info[AVAudioSessionRouteChangeReasonKey]
		unsignedIntegerValue];
	if (reason != AVAudioSessionRouteChangeReasonOldDeviceUnavailable) {
		return false;
	}
	AVAudioSessionRouteDescription *previous
		= info[AVAudioSessionRouteChangePreviousRouteKey];
	NSArray *now = [[AVAudioSession sharedInstance].currentRoute.outputs
		valueForKey:@"UID"];
	for (AVAudioSessionPortDescription *port in previous.outputs) {
		if (![now containsObject:port.UID]) {
			return true;
		}
	}
	return false;
}

[[nodiscard]] CallRoute::Kind RouteKind(AVAudioSessionPort type) {
	using Kind = CallRoute::Kind;
	if ([type isEqualToString:AVAudioSessionPortBuiltInSpeaker]) {
		return Kind::Speaker;
	} else if ([type isEqualToString:AVAudioSessionPortBuiltInReceiver]) {
		return Kind::Earpiece;
	} else if ([type isEqualToString:AVAudioSessionPortBluetoothHFP]
		|| [type isEqualToString:AVAudioSessionPortBluetoothA2DP]
		|| [type isEqualToString:AVAudioSessionPortBluetoothLE]) {
		return Kind::Bluetooth;
	} else if ([type isEqualToString:AVAudioSessionPortHeadphones]
		|| [type isEqualToString:AVAudioSessionPortHeadsetMic]
		|| [type isEqualToString:AVAudioSessionPortUSBAudio]) {
		return Kind::Headset;
	}
	return Kind::Other;
}

void Subscribe(NSNotificationName name, void(^handler)(NSDictionary*)) {
	[[NSNotificationCenter defaultCenter]
		addObserverForName:name
		object:nil
		queue:nil
		usingBlock:^(NSNotification *notification) {
			handler(notification.userInfo);
		}];
}

} // namespace

namespace Native {

void Observe() {
	@autoreleasepool {

	Background = ([UIApplication sharedApplication].applicationState
		== UIApplicationStateBackground);
	Subscribe(UIApplicationDidEnterBackgroundNotification, ^(NSDictionary*) {
		Background = true;
	});
	Subscribe(UIApplicationWillEnterForegroundNotification, ^(NSDictionary*) {
		Background = false;
	});
	Subscribe(UIApplicationDidBecomeActiveNotification, ^(NSDictionary*) {
		SystemBecameActive();
	});
	Subscribe(AVAudioSessionInterruptionNotification, ^(NSDictionary *info) {
		const auto type = [info[AVAudioSessionInterruptionTypeKey]
			unsignedIntegerValue];
		const auto options = [info[AVAudioSessionInterruptionOptionKey]
			unsignedIntegerValue];
		if (type == AVAudioSessionInterruptionTypeBegan) {
			SystemInterruptionBegan();
		} else {
			SystemInterruptionEnded((options
				& AVAudioSessionInterruptionOptionShouldResume) != 0);
		}
	});
	Subscribe(AVAudioSessionRouteChangeNotification, ^(NSDictionary *info) {
		SystemRouteChanged(OutputLost(info));
	});
	Subscribe(
		AVAudioSessionMediaServicesWereResetNotification,
		^(NSDictionary*) { SystemServicesReset(); });

	}
}

bool Configure(Mode mode, bool activate) {
	@autoreleasepool {

	const auto call = (mode == Mode::Call) || (mode == Mode::VideoCall);
#if TARGET_OS_SIMULATOR
	const auto record = false;
	if (mode == Mode::Record) {
		mode = Mode::Playback;
	}
#else // TARGET_OS_SIMULATOR
	const auto record = (mode == Mode::Record);
#endif // TARGET_OS_SIMULATOR
	const auto category = (call || record)
		? AVAudioSessionCategoryPlayAndRecord
		: (mode == Mode::Playback)
		? AVAudioSessionCategoryPlayback
		: AVAudioSessionCategoryAmbient;
	const auto options = record
		? (AVAudioSessionCategoryOptionDefaultToSpeaker
			| AVAudioSessionCategoryOptionAllowBluetoothHFP
			| AVAudioSessionCategoryOptionAllowBluetoothA2DP)
		: call
		? AVAudioSessionCategoryOptionAllowBluetoothHFP
		: AVAudioSessionCategoryOptions(0);
	const auto kind = (mode == Mode::Call)
		? AVAudioSessionModeVoiceChat
		: (mode == Mode::VideoCall)
		? AVAudioSessionModeVideoChat
		: AVAudioSessionModeDefault;
	AVAudioSession *session = [AVAudioSession sharedInstance];
	NSError *error = nil;
	const auto configured = [session
		setCategory:category
		mode:kind
		options:options
		error:&error];
	if (!Check("category", configured, error)) {
		return false;
	} else if (!activate) {
		return true;
	}
	const auto activated = [session setActive:YES error:&error];
	if (!Check("activate", activated, error)) {
		return false;
	}
	if (record) {
		[session
			setAllowHapticsAndSystemSoundsDuringRecording:YES
			error:nil];
	}
	return true;

	}
}

void Deactivate() {
	@autoreleasepool {

	NSError *error = nil;
	const auto deactivated = [[AVAudioSession sharedInstance]
		setActive:NO
		withOptions:(
			AVAudioSessionSetActiveOptionNotifyOthersOnDeactivation)
		error:&error];
	Check("deactivate", deactivated, error);

	}
}

QString Route() {
	@autoreleasepool {

	AVAudioSession *session = [AVAudioSession sharedInstance];
	auto result = QString::number(int(session.sampleRate));
	for (AVAudioSessionPortDescription *port in session.currentRoute.outputs) {
		result += '|' + NS2QString(port.UID);
	}
	return result;

	}
}

std::vector<CallRoute> CallRoutes() {
	@autoreleasepool {

	using Kind = CallRoute::Kind;
	AVAudioSession *session = [AVAudioSession sharedInstance];
	AVAudioSessionPortDescription *output
		= session.currentRoute.outputs.firstObject;
	const auto now = RouteKind(output.portType);
	auto result = std::vector<CallRoute>();
	for (AVAudioSessionPortDescription *port in session.availableInputs) {
		if ([port.portType isEqualToString:AVAudioSessionPortBuiltInMic]) {
			continue;
		}
		const auto kind = RouteKind(port.portType);
		result.push_back({
			.id = NS2QString(port.UID),
			.name = NS2QString(port.portName),
			.kind = kind,
			.current = output && (kind == now) && ((kind != Kind::Bluetooth)
				|| [port.portName isEqualToString:output.portName]),
		});
	}
	const auto builtin = (now == Kind::Speaker) || (now == Kind::Earpiece);
	if (output
		&& !builtin
		&& !ranges::contains(result, true, &CallRoute::current)) {
		result.push_back({
			.id = NS2QString(output.UID),
			.name = NS2QString(output.portName),
			.kind = now,
			.current = true,
		});
	}
	result.insert(begin(result), {
		.id = kSpeakerRouteId,
		.name = Tele::Lower(u"Speaker"_q),
		.kind = Kind::Speaker,
		.current = (now == Kind::Speaker),
	});
	const auto phone = ([UIDevice currentDevice].userInterfaceIdiom
		== UIUserInterfaceIdiomPhone);
	if (phone && !ranges::contains(result, Kind::Headset, &CallRoute::kind)) {
		result.insert(begin(result), {
			.id = kEarpieceRouteId,
			.name = Tele::Lower(u"Phone"_q),
			.kind = Kind::Earpiece,
			.current = (now == Kind::Earpiece),
		});
	}
	return result;

	}
}

void SelectCallRoute(const QString &id) {
	@autoreleasepool {

	AVAudioSession *session = [AVAudioSession sharedInstance];
	NSString *identifier = Q2NSString(id);
	const auto speaker = (id == kSpeakerRouteId);
	NSError *error = nil;
	const auto overridden = [session
		overrideOutputAudioPort:(speaker
			? AVAudioSessionPortOverrideSpeaker
			: AVAudioSessionPortOverrideNone)
		error:&error];
	Check("speaker", overridden, error);
	if (speaker) {
		return;
	}
	AVAudioSessionPortDescription *input = nil;
	const auto earpiece = (id == kEarpieceRouteId);
	for (AVAudioSessionPortDescription *port in session.availableInputs) {
		if (earpiece
			? [port.portType isEqualToString:AVAudioSessionPortBuiltInMic]
			: [port.UID isEqualToString:identifier]) {
			input = port;
			break;
		}
	}
	const auto preferred = [session setPreferredInput:input error:&error];
	Check("input", preferred, error);

	}
}

void SetProximityMonitoring(bool enabled) {
	[UIDevice currentDevice].proximityMonitoringEnabled = enabled;
}

bool InBackground() {
	return Background;
}

void BeginBackgroundTime() {
	BackgroundTask = [[UIApplication sharedApplication]
		beginBackgroundTaskWithExpirationHandler:^{
			SystemBackgroundTimeExpired();
		}];
}

void EndBackgroundTime() {
	const auto task = std::exchange(BackgroundTask, UIBackgroundTaskInvalid);
	if (task != UIBackgroundTaskInvalid) {
		[[UIApplication sharedApplication] endBackgroundTask:task];
	}
}

} // namespace Native
} // namespace AudioSession

namespace AudioCapture::Native {
#if TARGET_OS_SIMULATOR
namespace {

constexpr auto kChunksPerSecond = 50;
constexpr auto kToneFrequency = 330.;
constexpr auto kToneWave = 1.5;
constexpr auto kToneVolume = 12000.;

} // namespace

struct Unit {
	dispatch_source_t timer = nullptr;
	dispatch_queue_t queue = nullptr;
};

Unit *Start(not_null<Device*> device, int frequency) {
	const auto result = new Unit();
	result->queue = dispatch_queue_create("tele.tone", nullptr);
	result->timer = dispatch_source_create(
		DISPATCH_SOURCE_TYPE_TIMER,
		0,
		0,
		result->queue);
	const auto count = frequency / kChunksPerSecond;
	__block auto position = int64();
	dispatch_source_set_timer(
		result->timer,
		DISPATCH_TIME_NOW,
		NSEC_PER_SEC / kChunksPerSecond,
		0);
	dispatch_source_set_event_handler(result->timer, ^{
		auto samples = std::vector<int16>(count);
		for (auto &sample : samples) {
			const auto time = (position++) * 2. * M_PI / frequency;
			sample = int16(kToneVolume
				* std::sin(time * kToneFrequency)
				* std::abs(std::sin(time * kToneWave)));
		}
		Push(device, samples.data(), count);
	});
	dispatch_resume(result->timer);
	return result;
}

void Stop(Unit *unit) {
	dispatch_source_cancel(unit->timer);
	dispatch_sync(unit->queue, ^{});
	dispatch_release(unit->timer);
	dispatch_release(unit->queue);
	delete unit;
}

#else // TARGET_OS_SIMULATOR
namespace {

constexpr auto kMaxFrames = UInt32(4096);
constexpr auto kInputBus = AudioUnitElement(1);
constexpr auto kOutputBus = AudioUnitElement(0);

} // namespace

struct Unit {
	not_null<Device*> device;
	AudioUnit audio = nullptr;
	std::array<int16, kMaxFrames> rendered;
};

namespace {

OSStatus Render(
		void *context,
		AudioUnitRenderActionFlags *flags,
		const AudioTimeStamp *time,
		UInt32 bus,
		UInt32 frames,
		AudioBufferList *) {
	const auto unit = static_cast<Unit*>(context);
	if (frames > kMaxFrames) {
		return kAudioUnitErr_TooManyFramesToProcess;
	}
	auto list = AudioBufferList{
		.mNumberBuffers = 1,
		.mBuffers = { {
			.mNumberChannels = 1,
			.mDataByteSize = UInt32(frames * sizeof(int16)),
			.mData = unit->rendered.data(),
		} },
	};
	const auto status = AudioUnitRender(
		unit->audio,
		flags,
		time,
		bus,
		frames,
		&list);
	if (status == noErr) {
		Push(unit->device, unit->rendered.data(), int(frames));
	}
	return status;
}

[[nodiscard]] bool Create(not_null<Unit*> unit, int frequency) {
	const auto check = [](const char *action, OSStatus status) {
		if (status != noErr) {
			LOG(("Audio Capture Error: %1, %2").arg(
				QString::fromLatin1(action)).arg(int(status)));
		}
		return (status == noErr);
	};
	const auto description = AudioComponentDescription{
		.componentType = kAudioUnitType_Output,
		.componentSubType = kAudioUnitSubType_RemoteIO,
		.componentManufacturer = kAudioUnitManufacturer_Apple,
	};
	const auto component = AudioComponentFindNext(nullptr, &description);
	if (!component
		|| !check("create", AudioComponentInstanceNew(
			component,
			&unit->audio))) {
		unit->audio = nullptr;
		return false;
	}
	const auto set = [&](
			const char *action,
			AudioUnitPropertyID property,
			AudioUnitScope scope,
			AudioUnitElement bus,
			const auto &value) {
		return check(action, AudioUnitSetProperty(
			unit->audio,
			property,
			scope,
			bus,
			&value,
			sizeof(value)));
	};
	const auto enabled = UInt32(1);
	const auto disabled = UInt32(0);
	const auto maxFrames = kMaxFrames;
	const auto format = AudioStreamBasicDescription{
		.mSampleRate = Float64(frequency),
		.mFormatID = kAudioFormatLinearPCM,
		.mFormatFlags = (AudioFormatFlags(kAudioFormatFlagIsSignedInteger)
			| AudioFormatFlags(kAudioFormatFlagsNativeEndian)
			| AudioFormatFlags(kAudioFormatFlagIsPacked)),
		.mBytesPerPacket = sizeof(int16),
		.mFramesPerPacket = 1,
		.mBytesPerFrame = sizeof(int16),
		.mChannelsPerFrame = 1,
		.mBitsPerChannel = 16,
	};
	const auto callback = AURenderCallbackStruct{
		.inputProc = &Render,
		.inputProcRefCon = unit.get(),
	};
	const auto created = set(
		"enable input",
		kAudioOutputUnitProperty_EnableIO,
		kAudioUnitScope_Input,
		kInputBus,
		enabled
	) && set(
		"disable output",
		kAudioOutputUnitProperty_EnableIO,
		kAudioUnitScope_Output,
		kOutputBus,
		disabled
	) && set(
		"format",
		kAudioUnitProperty_StreamFormat,
		kAudioUnitScope_Output,
		kInputBus,
		format
	) && set(
		"max frames",
		kAudioUnitProperty_MaximumFramesPerSlice,
		kAudioUnitScope_Global,
		kOutputBus,
		maxFrames
	) && set(
		"callback",
		kAudioOutputUnitProperty_SetInputCallback,
		kAudioUnitScope_Global,
		kInputBus,
		callback
	) && check("initialize", AudioUnitInitialize(unit->audio)
	) && check("start", AudioOutputUnitStart(unit->audio));
	return created;
}

} // namespace

Unit *Start(not_null<Device*> device, int frequency) {
	const auto result = new Unit{ .device = device };
	if (!Create(result, frequency)) {
		Stop(result);
		return nullptr;
	}
	return result;
}

void Stop(Unit *unit) {
	if (unit->audio) {
		AudioOutputUnitStop(unit->audio);
		AudioUnitUninitialize(unit->audio);
		AudioComponentInstanceDispose(unit->audio);
	}
	delete unit;
}

#endif // TARGET_OS_SIMULATOR

} // namespace AudioCapture::Native
} // namespace Platform
