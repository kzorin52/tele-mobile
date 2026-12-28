/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "platform/ios/audio_session_ios.h"

#include "base/platform/ios/base_utilities_ios.h"
#include "platform/platform_specific.h"

#include <alc.h>

#include <AudioToolbox/AudioToolbox.h>
#include <AVFAudio/AVFAudio.h>
#include <UIKit/UIKit.h>

#include <array>
#include <atomic>

namespace Platform {
namespace AudioSession {
namespace {

constexpr auto kDeactivateDelay = crl::time(1000);
constexpr auto kDeactivateInBackgroundDelay = crl::time(20'000);
constexpr auto kReopenDelay = crl::time(150);

enum class Mode {
	None,
	Ambient,
	Playback,
	Record,
};

struct QueueState {
	bool deviceOpen = false;
	bool playbackRequired = false;
	bool capturing = false;
	Mode active = Mode::None;
	int deactivation = 0;
	UIBackgroundTaskIdentifier task = UIBackgroundTaskInvalid;
	NSString *route = nil;
};

struct MainState {
	Fn<void()> reopenDevice;
	rpl::event_stream<Interruption> interruptions;
	rpl::event_stream<> recordingInterruptions;
	bool interrupted = false;
	bool captureOpen = false;
	bool reopenScheduled = false;
};

std::atomic<bool> InBackground = false;

[[nodiscard]] dispatch_queue_t Queue() {
	static const auto result = dispatch_queue_create(
		"tele.audio.session",
		DISPATCH_QUEUE_SERIAL);
	return result;
}

[[nodiscard]] QueueState &OnQueue() {
	static auto result = QueueState();
	return result;
}

[[nodiscard]] MainState &OnMain() {
	static const auto result = new MainState();
	return *result;
}

void LogError(const char *action, NSError *error) {
	LOG(("Audio Session Error: %1, %2").arg(
		QString::fromLatin1(action),
		NS2QString([error description])));
}

[[nodiscard]] Mode Needed(const QueueState &state) {
	return state.capturing
		? Mode::Record
		: !state.deviceOpen
		? Mode::None
		: state.playbackRequired
		? Mode::Playback
		: Mode::Ambient;
}

[[nodiscard]] NSString *CurrentRoute() {
	AVAudioSession *session = [AVAudioSession sharedInstance];
	NSMutableString *result = [NSMutableString
		stringWithFormat:@"%.0f", session.sampleRate];
	for (AVAudioSessionPortDescription *port in session.currentRoute.outputs) {
		[result appendFormat:@"|%@", port.UID];
	}
	return result;
}

void RememberRoute(QueueState &state) {
	[state.route release];
	state.route = [CurrentRoute() copy];
}

void FinishBackgroundTask(QueueState &state) {
	if (state.task != UIBackgroundTaskInvalid) {
		[[UIApplication sharedApplication] endBackgroundTask:state.task];
		state.task = UIBackgroundTaskInvalid;
	}
}

void Deactivate(QueueState &state) {
	if (Needed(state) == Mode::None && state.active != Mode::None) {
		NSError *error = nil;
		if (![[AVAudioSession sharedInstance]
				setActive:NO
				withOptions:(AVAudioSessionSetActiveOptionNotifyOthersOnDeactivation)
				error:&error]) {
			LogError("deactivate", error);
		}
		state.active = Mode::None;
		state.playbackRequired = false;
	}
	FinishBackgroundTask(state);
}

void ScheduleDeactivate(QueueState &state) {
	const auto id = ++state.deactivation;
	const auto background = InBackground
		&& (state.active == Mode::Playback);
	if (background && state.task == UIBackgroundTaskInvalid) {
		state.task = [[UIApplication sharedApplication]
			beginBackgroundTaskWithExpirationHandler:^{
				dispatch_sync(Queue(), ^{
					Deactivate(OnQueue());
				});
			}];
	}
	const auto delay = background
		? kDeactivateInBackgroundDelay
		: kDeactivateDelay;
	dispatch_after(
		dispatch_time(DISPATCH_TIME_NOW, delay * NSEC_PER_MSEC),
		Queue(),
		^{
			auto &state = OnQueue();
			if (state.deactivation == id) {
				Deactivate(state);
			}
		});
}

[[nodiscard]] bool Activate(Mode mode) {
	AVAudioSession *session = [AVAudioSession sharedInstance];
	const auto category = (mode == Mode::Record)
		? AVAudioSessionCategoryPlayAndRecord
		: (mode == Mode::Playback)
		? AVAudioSessionCategoryPlayback
		: AVAudioSessionCategoryAmbient;
	const auto options = (mode == Mode::Record)
		? (AVAudioSessionCategoryOptionDefaultToSpeaker
			| AVAudioSessionCategoryOptionAllowBluetoothHFP
			| AVAudioSessionCategoryOptionAllowBluetoothA2DP)
		: AVAudioSessionCategoryOptions(0);
	NSError *error = nil;
	if (![session
			setCategory:category
			mode:AVAudioSessionModeDefault
			options:options
			error:&error]) {
		LogError("category", error);
		return false;
	} else if (![session setActive:YES error:&error]) {
		LogError("activate", error);
		return false;
	}
	if (mode == Mode::Record) {
		[session
			setAllowHapticsAndSystemSoundsDuringRecording:YES
			error:nil];
	}
	return true;
}

[[nodiscard]] bool Apply(QueueState &state) {
	const auto mode = Needed(state);
	if (mode == Mode::None) {
		ScheduleDeactivate(state);
		return true;
	}
	++state.deactivation;
	FinishBackgroundTask(state);
	if (state.active == mode) {
		return true;
	} else if (!Activate(mode)) {
		return false;
	}
	state.active = mode;
	if (mode != Mode::Ambient) {
		crl::on_main([] {
			OnMain().interrupted = false;
		});
	}
	return true;
}

[[nodiscard]] bool SetCapturing(bool capturing) {
	__block auto result = true;
	dispatch_sync(Queue(), ^{
		@autoreleasepool {
			auto &state = OnQueue();
			if (state.capturing == capturing) {
				return;
			}
			state.capturing = capturing;
			result = Apply(state);
			if (!result) {
				state.capturing = false;
			}
		}
	});
	return result;
}

void CaptureOpened() {
	crl::on_main([] {
		auto &state = OnMain();
		state.captureOpen = true;
		state.interruptions.fire(Interruption::Began);
	});
}

void CaptureClosed() {
	crl::on_main([] {
		auto &state = OnMain();
		state.captureOpen = false;
		if (!state.interrupted) {
			state.interruptions.fire(Interruption::Resume);
		}
	});
}

void Reopen() {
	auto &state = OnMain();
	if (const auto callback = state.reopenDevice) {
		callback();
	}
}

void SessionLost(bool keepPlayback) {
	__block auto capturing = false;
	dispatch_sync(Queue(), ^{
		auto &state = OnQueue();
		state.active = Mode::None;
		if (!keepPlayback) {
			state.playbackRequired = false;
		}
		capturing = state.capturing;
	});
	if (capturing) {
		OnMain().recordingInterruptions.fire({});
	}
}

void InterruptionBegan() {
	auto &state = OnMain();
	state.interrupted = true;
	SessionLost(false);
	state.interruptions.fire(Interruption::Began);
	Reopen();
}

void InterruptionEnded(bool resume) {
	auto &state = OnMain();
	state.interrupted = false;
	if (!resume) {
		state.interruptions.fire(Interruption::Ended);
	} else if (!state.captureOpen) {
		state.interruptions.fire(Interruption::Resume);
	}
}

void ReopenIfRouteChanged() {
	OnMain().reopenScheduled = false;
	__block auto changed = false;
	dispatch_sync(Queue(), ^{
		@autoreleasepool {
			auto &state = OnQueue();
			changed = state.deviceOpen
				&& ![CurrentRoute() isEqualToString:state.route];
		}
	});
	if (changed) {
		Reopen();
	}
}

void RouteChanged(bool outputLost) {
	auto &state = OnMain();
	if (outputLost) {
		state.interruptions.fire(Interruption::Began);
		state.interruptions.fire(Interruption::Ended);
	}
	if (!state.reopenScheduled) {
		state.reopenScheduled = true;
		dispatch_after(
			dispatch_time(DISPATCH_TIME_NOW, kReopenDelay * NSEC_PER_MSEC),
			dispatch_get_main_queue(),
			^{
				crl::on_main([] { ReopenIfRouteChanged(); });
			});
	}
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

void Observe(NSNotificationName name, void(^handler)(NSDictionary*)) {
	[[NSNotificationCenter defaultCenter]
		addObserverForName:name
		object:nil
		queue:nil
		usingBlock:^(NSNotification *notification) {
			handler(notification.userInfo);
		}];
}

} // namespace

void Start(Fn<void()> reopenDevice) {
	OnMain().reopenDevice = std::move(reopenDevice);

	static auto Observing = false;
	if (Observing) {
		return;
	}
	Observing = true;

	@autoreleasepool {

	InBackground = ([UIApplication sharedApplication].applicationState
		== UIApplicationStateBackground);
	Observe(UIApplicationDidEnterBackgroundNotification, ^(NSDictionary*) {
		InBackground = true;
	});
	Observe(UIApplicationWillEnterForegroundNotification, ^(NSDictionary*) {
		InBackground = false;
	});
	Observe(AVAudioSessionInterruptionNotification, ^(NSDictionary *info) {
		const auto type = [info[AVAudioSessionInterruptionTypeKey]
			unsignedIntegerValue];
		const auto options = [info[AVAudioSessionInterruptionOptionKey]
			unsignedIntegerValue];
		if (type == AVAudioSessionInterruptionTypeBegan) {
			crl::on_main([] { InterruptionBegan(); });
		} else {
			const auto resume = (options
				& AVAudioSessionInterruptionOptionShouldResume) != 0;
			crl::on_main([=] { InterruptionEnded(resume); });
		}
	});
	Observe(AVAudioSessionRouteChangeNotification, ^(NSDictionary *info) {
		const auto outputLost = OutputLost(info);
		crl::on_main([=] { RouteChanged(outputLost); });
	});
	Observe(
		AVAudioSessionMediaServicesWereResetNotification,
		^(NSDictionary*) {
			crl::on_main([] {
				SessionLost(true);
				Reopen();
			});
		});

	}
}

rpl::producer<Interruption> Interruptions() {
	return OnMain().interruptions.events();
}

rpl::producer<> RecordingInterruptions() {
	return OnMain().recordingInterruptions.events();
}

bool Open() {
	__block auto result = false;
	dispatch_sync(Queue(), ^{
		@autoreleasepool {
			auto &state = OnQueue();
			state.deviceOpen = true;
			result = Apply(state);
			if (result) {
				RememberRoute(state);
			} else {
				state.deviceOpen = false;
				state.playbackRequired = false;
			}
		}
	});
	return result;
}

void Close() {
	dispatch_async(Queue(), ^{
		@autoreleasepool {
			auto &state = OnQueue();
			if (state.deviceOpen) {
				state.deviceOpen = false;
				[[maybe_unused]] const auto applied = Apply(state);
			}
		}
	});
}

void RequirePlayback() {
	dispatch_sync(Queue(), ^{
		@autoreleasepool {
			auto &state = OnQueue();
			state.playbackRequired = true;
			if (state.deviceOpen) {
				[[maybe_unused]] const auto applied = Apply(state);
			}
		}
	});
}

} // namespace AudioSession

namespace AudioCapture {
namespace {

constexpr auto kMaxFrames = UInt32(4096);
constexpr auto kRingSize = uint32(1 << 17);
constexpr auto kInputBus = AudioUnitElement(1);
constexpr auto kOutputBus = AudioUnitElement(0);

} // namespace

struct Device {
	int frequency = 0;
	AudioUnit unit = nullptr;
	std::atomic<uint32> written = 0;
	std::atomic<uint32> taken = 0;
	std::atomic<bool> failed = false;
	std::array<int16, kMaxFrames> rendered;
	std::array<int16, kRingSize> ring;
};

namespace {

OSStatus Render(
		void *context,
		AudioUnitRenderActionFlags *flags,
		const AudioTimeStamp *time,
		UInt32 bus,
		UInt32 frames,
		AudioBufferList *) {
	const auto device = static_cast<Device*>(context);
	if (frames > kMaxFrames) {
		return kAudioUnitErr_TooManyFramesToProcess;
	}
	auto list = AudioBufferList{
		.mNumberBuffers = 1,
		.mBuffers = { {
			.mNumberChannels = 1,
			.mDataByteSize = UInt32(frames * sizeof(int16)),
			.mData = device->rendered.data(),
		} },
	};
	const auto status = AudioUnitRender(
		device->unit,
		flags,
		time,
		bus,
		frames,
		&list);
	if (status != noErr) {
		return status;
	}
	const auto written = device->written.load(std::memory_order_relaxed);
	const auto taken = device->taken.load(std::memory_order_acquire);
	const auto count = std::min(
		uint32(frames),
		kRingSize - (written - taken));
	const auto offset = written % kRingSize;
	const auto first = std::min(count, kRingSize - offset);
	const auto from = device->rendered.data();
	std::copy(from, from + first, device->ring.data() + offset);
	std::copy(from + first, from + count, device->ring.data());
	device->written.store(written + count, std::memory_order_release);
	return noErr;
}

void DestroyUnit(Device *device) {
	if (const auto unit = base::take(device->unit)) {
		AudioOutputUnitStop(unit);
		AudioUnitUninitialize(unit);
		AudioComponentInstanceDispose(unit);
	}
}

[[nodiscard]] bool CreateUnit(Device *device) {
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
			&device->unit))) {
		device->unit = nullptr;
		return false;
	}
	const auto set = [&](
			const char *action,
			AudioUnitPropertyID property,
			AudioUnitScope scope,
			AudioUnitElement bus,
			const auto &value) {
		return check(action, AudioUnitSetProperty(
			device->unit,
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
		.mSampleRate = Float64(device->frequency),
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
		.inputProcRefCon = device,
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
	) && check("initialize", AudioUnitInitialize(device->unit)
	) && check("start", AudioOutputUnitStart(device->unit));
	if (!created) {
		DestroyUnit(device);
	}
	return created;
}

} // namespace

Device *Open(int frequency) {
	if (GetPermissionStatus(PermissionType::Microphone)
		!= PermissionStatus::Granted) {
		LOG(("Audio Capture Error: no microphone permission."));
		return nullptr;
	}
	const auto result = new Device();
	result->frequency = frequency;
	AudioSession::CaptureOpened();
	return result;
}

bool ErrorHappened(Device *device) {
	return device->failed;
}

void alcCaptureStart(Device *device) {
	if (device->unit) {
		return;
	}
	device->failed = !AudioSession::SetCapturing(true) || !CreateUnit(device);
}

void alcCaptureStop(Device *device) {
	DestroyUnit(device);
	[[maybe_unused]] const auto restored = AudioSession::SetCapturing(false);
}

void alcCaptureCloseDevice(Device *device) {
	alcCaptureStop(device);
	delete device;
	AudioSession::CaptureClosed();
}

void alcCaptureSamples(Device *device, void *buffer, int samples) {
	const auto written = device->written.load(std::memory_order_acquire);
	const auto taken = device->taken.load(std::memory_order_relaxed);
	const auto count = std::min(uint32(samples), written - taken);
	const auto offset = taken % kRingSize;
	const auto first = std::min(count, kRingSize - offset);
	const auto from = device->ring.data();
	const auto to = static_cast<int16*>(buffer);
	std::copy(from + offset, from + offset + first, to);
	std::copy(from, from + (count - first), to + first);
	device->taken.store(taken + count, std::memory_order_release);
}

void alcGetIntegerv(Device *device, int param, int size, int *values) {
	Expects(param == ALC_CAPTURE_SAMPLES);
	Expects(size == 1);

	*values = int(device->written.load(std::memory_order_acquire)
		- device->taken.load(std::memory_order_relaxed));
}

} // namespace AudioCapture
} // namespace Platform
