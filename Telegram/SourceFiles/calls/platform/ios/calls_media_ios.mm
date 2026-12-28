/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "webrtc/platform/webrtc_platform_call_audio.h"

#include "VideoCapturerInterface.h"
#include "VideoCaptureInterface.h"
#include "FakeAudioDeviceModule.h"
#include "platform/PlatformInterface.h"
#include "platform/darwin/DarwinInterface.h"
#include "platform/darwin/DarwinVideoSource.h"
#include "platform/darwin/TGRTCCVPixelBuffer.h"
#include "platform/darwin/iOS/RTCAudioSession.h"
#include "platform/darwin/iOS/RTCAudioSession+Private.h"
#include "platform/darwin/iOS/RTCAudioSessionConfiguration.h"
#include "platform/darwin/iOS/tgcalls_audio_device_module_ios.h"

#include <api/make_ref_counted.h>
#include <api/video/video_frame.h>
#include <api/video/video_sink_interface.h>
#include <pc/video_track_source_proxy.h>
#include <rtc_base/time_utils.h>
#include <sdk/objc/native/src/objc_frame_buffer.h>

#import <ReplayKit/ReplayKit.h>
#import <UIKit/UIKit.h>
#include <TargetConditionals.h>
#include <objc/runtime.h>

#include <array>
#include <atomic>
#include <cmath>
#include <mutex>

@implementation RTCAudioSession (Configuration)

- (BOOL)setConfiguration:(RTCAudioSessionConfiguration*)configuration
		error:(NSError**)outError {
	return YES;
}

- (BOOL)setConfiguration:(RTCAudioSessionConfiguration*)configuration
		active:(BOOL)active
		error:(NSError**)outError {
	return YES;
}

- (BOOL)setConfiguration:(RTCAudioSessionConfiguration*)configuration
		active:(BOOL)active
		error:(NSError**)outError
		disableRecording:(BOOL)disableRecording {
	return YES;
}

@end

#if !TARGET_OS_SIMULATOR
@interface TeleScreenWatcher : NSObject<RPScreenRecorderDelegate>

@property (atomic) BOOL started;

- (instancetype) initWithFail:(std::function<void()>)fail;

@end // @interface TeleScreenWatcher

@implementation TeleScreenWatcher {
	std::function<void()> _fail;
}

- (instancetype) initWithFail:(std::function<void()>)fail {
	if (self = [super init]) {
		_fail = std::move(fail);
		[[NSNotificationCenter defaultCenter]
			addObserver:self
			selector:@selector(becameActive)
			name:UIApplicationDidBecomeActiveNotification
			object:nil];
	}
	return self;
}

- (void) becameActive {
	if (self.started && ![RPScreenRecorder sharedRecorder].isRecording) {
		_fail();
	}
}

- (void) screenRecorder:(RPScreenRecorder *)screenRecorder
		didStopRecordingWithPreviewViewController:(RPPreviewViewController *)controller
		error:(NSError *)error {
	_fail();
}

- (void) screenRecorderDidChangeAvailability:(RPScreenRecorder *)recorder {
	if (!recorder.available) {
		_fail();
	}
}

@end // @implementation TeleScreenWatcher

static TeleScreenWatcher *ScreenWatcher = nil;
#endif // !TARGET_OS_SIMULATOR

namespace tgcalls {
namespace {

constexpr auto kScreenFps = 60;

[[nodiscard]] DarwinVideoTrackSource *NativeSource(
		const webrtc::scoped_refptr<
			webrtc::VideoTrackSourceInterface> &source) {
	const auto proxy = static_cast<webrtc::VideoTrackSourceProxy*>(
		source.get());
	return static_cast<DarwinVideoTrackSource*>(
		const_cast<webrtc::VideoTrackSourceInterface*>(proxy->internal()));
}

class FrameTarget final {
public:
	FrameTarget(
		webrtc::scoped_refptr<webrtc::VideoTrackSourceInterface> source,
		bool screen);

	void setSink(
		std::shared_ptr<webrtc::VideoSinkInterface<webrtc::VideoFrame>> sink);
	void setOnFatalError(std::function<void()> error);
	void setActive(bool active);
	void close();

	[[nodiscard]] bool active();
	void push(CVPixelBufferRef buffer, webrtc::VideoRotation rotation);
	void fail();

private:
	std::mutex _mutex;
	webrtc::scoped_refptr<webrtc::VideoTrackSourceInterface> _source;
	std::shared_ptr<webrtc::VideoSinkInterface<webrtc::VideoFrame>> _sink;
	std::function<void()> _error;
	const bool _screen = false;
	int _width = 0;
	int _height = 0;
	bool _active = false;

};

FrameTarget::FrameTarget(
	webrtc::scoped_refptr<webrtc::VideoTrackSourceInterface> source,
	bool screen)
: _source(std::move(source))
, _screen(screen) {
}

void FrameTarget::setSink(
		std::shared_ptr<
			webrtc::VideoSinkInterface<webrtc::VideoFrame>> sink) {
	const auto lock = std::lock_guard(_mutex);
	_sink = std::move(sink);
}

void FrameTarget::setOnFatalError(std::function<void()> error) {
	const auto lock = std::lock_guard(_mutex);
	_error = std::move(error);
}

void FrameTarget::setActive(bool active) {
	const auto lock = std::lock_guard(_mutex);
	_active = active && _source;
}

void FrameTarget::close() {
	const auto lock = std::lock_guard(_mutex);
	_active = false;
	_source = nullptr;
	_sink = nullptr;
	_error = nullptr;
}

bool FrameTarget::active() {
	const auto lock = std::lock_guard(_mutex);
	return _active;
}

void FrameTarget::push(
		CVPixelBufferRef buffer,
		webrtc::VideoRotation rotation) {
	const auto lock = std::lock_guard(_mutex);
	if (!_active) {
		return;
	}
	const auto wrapped = [[TGRTCCVPixelBuffer alloc]
		initWithPixelBuffer:buffer];
	auto native = webrtc::scoped_refptr<webrtc::VideoFrameBuffer>(
		webrtc::make_ref_counted<webrtc::ObjCFrameBuffer>(wrapped)->ToI420());
	if (!native) {
		return;
	}
	const auto width = native->width() & ~3;
	const auto height = native->height() & ~3;
	if (width != native->width() || height != native->height()) {
		native = native->CropAndScale(0, 0, width, height, width, height);
	}
	if (_screen && (_width != width || _height != height)) {
		_width = width;
		_height = height;
		NativeSource(_source)->OnOutputFormatRequest(
			width,
			height,
			kScreenFps);
	}
	const auto frame = webrtc::VideoFrame::Builder()
		.set_video_frame_buffer(native)
		.set_rotation(rotation)
		.set_timestamp_us(webrtc::TimeMicros())
		.build();
	auto captured = frame;
	captured.set_timestamp_us(webrtc::TimeNanos());
	NativeSource(_source)->OnCapturedFrame(captured);
	if (_sink) {
		_sink->OnFrame(frame);
	}
}

void FrameTarget::fail() {
	auto error = std::function<void()>();
	{
		const auto lock = std::lock_guard(_mutex);
		_active = false;
		error = _error;
	}
	if (error) {
		error();
	}
}

[[nodiscard]] webrtc::VideoRotation ScreenRotation(CMSampleBufferRef buffer) {
	const auto value = (__bridge NSNumber*)CMGetAttachment(
		buffer,
		(__bridge CFStringRef)RPVideoSampleOrientationKey,
		nullptr);
	switch (value.unsignedIntValue) {
	case kCGImagePropertyOrientationLeft: return webrtc::kVideoRotation_90;
	case kCGImagePropertyOrientationDown: return webrtc::kVideoRotation_180;
	case kCGImagePropertyOrientationRight: return webrtc::kVideoRotation_270;
	}
	return webrtc::kVideoRotation_0;
}

#if TARGET_OS_SIMULATOR
constexpr auto kSyntheticWidth = 720;
constexpr auto kSyntheticHeight = 1280;
constexpr auto kSyntheticFps = 20;
constexpr auto kSyntheticScreenWidth = 1320;
constexpr auto kSyntheticScreenHeight = 2868;
constexpr auto kSyntheticFailFrame = 60;

struct Synthetic {
	const char *name = nullptr;
	int width = 0;
	int height = 0;
	std::array<bool, 3> shaded = {};
	int failFrame = 0;
};

void PushSynthetic(
		std::shared_ptr<FrameTarget> target,
		Synthetic from,
		int index) {
	if (!target->active()) {
		NSLog(@"Calls: %s stopped after %d frames.", from.name, index);
		return;
	} else if (!index) {
		NSLog(@"Calls: %s started.", from.name);
	} else if (index == from.failFrame) {
		target->fail();
	}
	CVPixelBufferRef buffer = nullptr;
	CVPixelBufferCreate(
		nullptr,
		from.width,
		from.height,
		kCVPixelFormatType_32BGRA,
		nullptr,
		&buffer);
	if (buffer) {
		CVPixelBufferLockBaseAddress(buffer, 0);
		const auto bytes = static_cast<uint8_t*>(
			CVPixelBufferGetBaseAddress(buffer));
		const auto perLine = CVPixelBufferGetBytesPerRow(buffer);
		const auto bar = (index * 16) % from.height;
		for (auto y = 0; y != from.height; ++y) {
			auto pixel = bytes + y * perLine;
			const auto lit = (y >= bar) && (y < bar + 64);
			const auto shade = uint8_t(60 + (y * 120) / from.height);
			for (auto x = 0; x != from.width; ++x) {
				for (const auto shaded : from.shaded) {
					*pixel++ = lit ? 255 : shaded ? shade : 60;
				}
				*pixel++ = 255;
			}
		}
		CVPixelBufferUnlockBaseAddress(buffer, 0);
		target->push(buffer, webrtc::kVideoRotation_0);
		CVPixelBufferRelease(buffer);
	}
	dispatch_after(
		dispatch_time(DISPATCH_TIME_NOW, NSEC_PER_SEC / kSyntheticFps),
		dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0),
		^{ PushSynthetic(target, from, index + 1); });
}

void ToggleScreen(std::shared_ptr<FrameTarget> target, bool active) {
	if (active) {
		const auto mode = getenv("TELE_SIMULATOR_SCREEN");
		const auto fail = mode && !strcmp(mode, "fail");
		PushSynthetic(std::move(target), {
			.name = "screen",
			.width = kSyntheticScreenWidth,
			.height = kSyntheticScreenHeight,
			.shaded = { true, false, true },
			.failFrame = fail ? kSyntheticFailFrame : 0,
		}, 0);
	}
}

#else // TARGET_OS_SIMULATOR

void ToggleScreen(std::shared_ptr<FrameTarget> target, bool active) {
	dispatch_async(dispatch_get_main_queue(), ^{
		RPScreenRecorder *recorder = [RPScreenRecorder sharedRecorder];
		if (!active) {
			recorder.delegate = nil;
			ScreenWatcher = nil;
			if (recorder.isRecording) {
				[recorder stopCaptureWithHandler:nil];
			}
			return;
		}
		recorder.microphoneEnabled = NO;
		TeleScreenWatcher *watcher = [[TeleScreenWatcher alloc]
			initWithFail:[=] { target->fail(); }];
		ScreenWatcher = watcher;
		recorder.delegate = watcher;
		[recorder startCaptureWithHandler:^(
				CMSampleBufferRef sample,
				RPSampleBufferType type,
				NSError *error) {
			if (error) {
				target->fail();
			} else if (type == RPSampleBufferTypeVideo) {
				if (const auto image = CMSampleBufferGetImageBuffer(sample)) {
					target->push(image, ScreenRotation(sample));
				}
			}
		} completionHandler:^(NSError *error) {
			if (error) {
				target->fail();
			} else if (!target->active()) {
				ToggleScreen(target, false);
			} else {
				watcher.started = YES;
			}
		}];
	});
}

#endif // TARGET_OS_SIMULATOR

class FrameCapturer final : public VideoCapturerInterface {
public:
	using Toggle = std::function<void(std::shared_ptr<FrameTarget>, bool)>;

	FrameCapturer(
		webrtc::scoped_refptr<webrtc::VideoTrackSourceInterface> source,
		std::function<void(VideoState)> stateUpdated,
		Toggle toggle,
		bool screen);
	~FrameCapturer();

	void setState(VideoState state) override;
	void setPreferredCaptureAspectRatio(float aspectRatio) override;
	void setUncroppedOutput(
		std::shared_ptr<
			webrtc::VideoSinkInterface<webrtc::VideoFrame>> sink) override;
	int getRotation() override;
	void setOnFatalError(std::function<void()> error) override;

private:
	const std::shared_ptr<FrameTarget> _target;
	const std::function<void(VideoState)> _stateUpdated;
	const Toggle _toggle;
	bool _active = false;

};

FrameCapturer::FrameCapturer(
	webrtc::scoped_refptr<webrtc::VideoTrackSourceInterface> source,
	std::function<void(VideoState)> stateUpdated,
	Toggle toggle,
	bool screen)
: _target(std::make_shared<FrameTarget>(std::move(source), screen))
, _stateUpdated(std::move(stateUpdated))
, _toggle(std::move(toggle)) {
}

FrameCapturer::~FrameCapturer() {
	_target->close();
	if (_active) {
		_toggle(_target, false);
	}
}

void FrameCapturer::setState(VideoState state) {
	const auto active = (state == VideoState::Active);
	if (_active == active) {
		return;
	}
	_active = active;
	_target->setActive(active);
	_toggle(_target, active);
	if (_stateUpdated) {
		_stateUpdated(state);
	}
}

void FrameCapturer::setPreferredCaptureAspectRatio(float aspectRatio) {
}

void FrameCapturer::setUncroppedOutput(
		std::shared_ptr<
			webrtc::VideoSinkInterface<webrtc::VideoFrame>> sink) {
	_target->setSink(std::move(sink));
}

int FrameCapturer::getRotation() {
	return 0;
}

void FrameCapturer::setOnFatalError(std::function<void()> error) {
	_target->setOnFatalError(std::move(error));
}

class CameraCapturer final : public VideoCapturerInterface {
public:
	using Make = std::function<std::unique_ptr<VideoCapturerInterface>(
		std::pair<int, int> &resolution)>;

	CameraCapturer(
		Make make,
		std::function<void(VideoState)> stateUpdated,
		std::pair<int, int> &outResolution);
	~CameraCapturer();

	void setState(VideoState state) override;
	void setPreferredCaptureAspectRatio(float aspectRatio) override;
	void setUncroppedOutput(
		std::shared_ptr<
			webrtc::VideoSinkInterface<webrtc::VideoFrame>> sink) override;
	int getRotation() override;
	void setOnFatalError(std::function<void()> error) override;
	void setOnPause(std::function<void(bool)> pause) override;
	void withNativeImplementation(
		std::function<void(void *)> completion) override;

private:
	void start();
	void stop();

	const Make _make;
	const std::function<void(VideoState)> _stateUpdated;
	std::unique_ptr<VideoCapturerInterface> _capturer;
	std::shared_ptr<webrtc::VideoSinkInterface<webrtc::VideoFrame>> _sink;
	std::function<void()> _error;
	std::function<void(bool)> _pause;
	float _aspectRatio = 0.;

};

CameraCapturer::CameraCapturer(
	Make make,
	std::function<void(VideoState)> stateUpdated,
	std::pair<int, int> &outResolution)
: _make(std::move(make))
, _stateUpdated(std::move(stateUpdated))
, _capturer(_make(outResolution)) {
}

CameraCapturer::~CameraCapturer() {
	stop();
}

void CameraCapturer::start() {
	auto resolution = std::pair<int, int>();
	_capturer = _make(resolution);
	if (_aspectRatio > 0) {
		_capturer->setPreferredCaptureAspectRatio(_aspectRatio);
	}
	_capturer->setUncroppedOutput(_sink);
	if (_error) {
		_capturer->setOnFatalError(_error);
	}
	if (_pause) {
		_capturer->setOnPause(_pause);
	}
}

void CameraCapturer::stop() {
	if (_capturer) {
		_capturer->setUncroppedOutput(nullptr);
		_capturer = nullptr;
	}
}

void CameraCapturer::setState(VideoState state) {
	if (state == VideoState::Inactive) {
		if (_capturer) {
			stop();
			if (_stateUpdated) {
				_stateUpdated(VideoState::Paused);
			}
		}
		return;
	} else if (!_capturer) {
		start();
		if (_stateUpdated) {
			_stateUpdated(state);
		}
	}
	_capturer->setState(state);
}

void CameraCapturer::setPreferredCaptureAspectRatio(float aspectRatio) {
	_aspectRatio = aspectRatio;
	if (_capturer) {
		_capturer->setPreferredCaptureAspectRatio(aspectRatio);
	}
}

void CameraCapturer::setUncroppedOutput(
		std::shared_ptr<
			webrtc::VideoSinkInterface<webrtc::VideoFrame>> sink) {
	_sink = std::move(sink);
	if (_capturer) {
		_capturer->setUncroppedOutput(_sink);
	}
}

int CameraCapturer::getRotation() {
	return _capturer ? _capturer->getRotation() : 0;
}

void CameraCapturer::setOnFatalError(std::function<void()> error) {
	_error = std::move(error);
	if (_capturer) {
		_capturer->setOnFatalError(_error);
	}
}

void CameraCapturer::setOnPause(std::function<void(bool)> pause) {
	_pause = std::move(pause);
	if (_capturer) {
		_capturer->setOnPause(_pause);
	}
}

void CameraCapturer::withNativeImplementation(
		std::function<void(void *)> completion) {
	if (_capturer) {
		_capturer->withNativeImplementation(std::move(completion));
	} else {
		completion(nullptr);
	}
}

class PhoneInterface final : public DarwinInterface {
public:
	std::unique_ptr<VideoCapturerInterface> makeVideoCapturer(
		webrtc::scoped_refptr<webrtc::VideoTrackSourceInterface> source,
		std::string deviceId,
		std::function<void(VideoState)> stateUpdated,
		std::function<void(PlatformCaptureInfo)> captureInfoUpdated,
		std::shared_ptr<PlatformContext> platformContext,
		std::pair<int, int> &outResolution) override;

};

std::unique_ptr<VideoCapturerInterface> PhoneInterface::makeVideoCapturer(
		webrtc::scoped_refptr<webrtc::VideoTrackSourceInterface> source,
		std::string deviceId,
		std::function<void(VideoState)> stateUpdated,
		std::function<void(PlatformCaptureInfo)> captureInfoUpdated,
		std::shared_ptr<PlatformContext> platformContext,
		std::pair<int, int> &outResolution) {
	if (deviceId == Webrtc::Platform::kPhoneScreenId) {
		outResolution = { 0, 0 };
		return std::make_unique<FrameCapturer>(
			std::move(source),
			std::move(stateUpdated),
			ToggleScreen,
			true);
	}
	return std::make_unique<CameraCapturer>([=](
			std::pair<int, int> &resolution)
	-> std::unique_ptr<VideoCapturerInterface> {
#if TARGET_OS_SIMULATOR
		resolution = { kSyntheticWidth, kSyntheticHeight };
		const auto back = deviceId.starts_with(
			Webrtc::Platform::kPhoneBackCameraId);
		return std::make_unique<FrameCapturer>(
			source,
			nullptr,
			[=](std::shared_ptr<FrameTarget> target, bool active) {
				if (active) {
					captureInfoUpdated({
						.shouldBeAdaptedToReceiverAspectRate = true,
					});
					PushSynthetic(std::move(target), {
						.name = "camera",
						.width = kSyntheticWidth,
						.height = kSyntheticHeight,
						.shaded = { !back, true, back },
					}, 0);
				}
			},
			false);
#else // TARGET_OS_SIMULATOR
		return DarwinInterface::makeVideoCapturer(
			source,
			deviceId,
			stateUpdated,
			captureInfoUpdated,
			platformContext,
			resolution);
#endif // TARGET_OS_SIMULATOR
	}, stateUpdated, outResolution);
}

} // namespace

std::unique_ptr<PlatformInterface> CreatePlatformInterface() {
	return std::make_unique<PhoneInterface>();
}

} // namespace tgcalls

namespace Webrtc::Platform {
namespace {

void KeepSessionUntouched() {
	static const auto once = [] {
		const auto selector = @selector(
			configureWebRTCSession:disableRecording:);
		const auto method = class_getInstanceMethod(
			[RTCAudioSession class],
			selector);
		method_setImplementation(method, imp_implementationWithBlock(^BOOL(
				RTCAudioSession *session,
				NSError **error,
				BOOL disableRecording) {
			return YES;
		}));
		return true;
	}();
	static_cast<void>(once);
}

#if TARGET_OS_SIMULATOR

constexpr auto kToneRate = 48000;
constexpr auto kTonePart = kToneRate / 100;
constexpr auto kToneAmplitude = 700.;
constexpr auto kToneFrequency = 392.;

class ToneRecorder final : public tgcalls::FakeAudioDeviceModule::Recorder {
public:
	tgcalls::AudioFrame Record() override;

private:
	std::array<int16_t, kTonePart> _samples = {};
	int64_t _position = 0;

};

tgcalls::AudioFrame ToneRecorder::Record() {
	for (auto &sample : _samples) {
		sample = int16_t(kToneAmplitude * std::sin(
			2. * M_PI * kToneFrequency * _position++ / kToneRate));
	}
	return {
		.audio_samples = _samples.data(),
		.num_samples = kTonePart,
		.bytes_per_sample = sizeof(int16_t),
		.num_channels = 1,
		.samples_per_sec = kToneRate,
		.elapsed_time_ms = 0,
		.ntp_time_ms = 0,
	};
}

class PlayoutMeter final : public webrtc::AudioTransport {
public:
	void setTransport(webrtc::AudioTransport *transport);

	int32_t RecordedDataIsAvailable(
		const void *samples,
		size_t count,
		size_t bytesPerSample,
		size_t channels,
		uint32_t rate,
		uint32_t delay,
		int32_t drift,
		uint32_t level,
		bool keyPressed,
		uint32_t &newLevel) override;
	int32_t NeedMorePlayData(
		size_t count,
		size_t bytesPerSample,
		size_t channels,
		uint32_t rate,
		void *samples,
		size_t &filled,
		int64_t *elapsed,
		int64_t *ntp) override;
	void PullRenderData(
		int bitsPerSample,
		int rate,
		size_t channels,
		size_t frames,
		void *data,
		int64_t *elapsed,
		int64_t *ntp) override;

private:
	std::atomic<webrtc::AudioTransport*> _transport = nullptr;
	double _sum = 0.;
	size_t _count = 0;

};

void PlayoutMeter::setTransport(webrtc::AudioTransport *transport) {
	_transport = transport;
}

int32_t PlayoutMeter::RecordedDataIsAvailable(
		const void *samples,
		size_t count,
		size_t bytesPerSample,
		size_t channels,
		uint32_t rate,
		uint32_t delay,
		int32_t drift,
		uint32_t level,
		bool keyPressed,
		uint32_t &newLevel) {
	const auto transport = _transport.load();
	return transport
		? transport->RecordedDataIsAvailable(
			samples,
			count,
			bytesPerSample,
			channels,
			rate,
			delay,
			drift,
			level,
			keyPressed,
			newLevel)
		: 0;
}

int32_t PlayoutMeter::NeedMorePlayData(
		size_t count,
		size_t bytesPerSample,
		size_t channels,
		uint32_t rate,
		void *samples,
		size_t &filled,
		int64_t *elapsed,
		int64_t *ntp) {
	const auto transport = _transport.load();
	if (!transport) {
		filled = 0;
		return 0;
	}
	const auto result = transport->NeedMorePlayData(
		count,
		bytesPerSample,
		channels,
		rate,
		samples,
		filled,
		elapsed,
		ntp);
	const auto values = static_cast<const int16_t*>(samples);
	for (auto i = size_t(); i != count * channels; ++i) {
		_sum += double(values[i]) * values[i];
	}
	_count += count * channels;
	if (_count >= 2 * size_t(rate) * channels) {
		NSLog(@"Calls: playing level %d.", int(std::sqrt(_sum / _count)));
		_sum = 0.;
		_count = 0;
	}
	return result;
}

void PlayoutMeter::PullRenderData(
		int bitsPerSample,
		int rate,
		size_t channels,
		size_t frames,
		void *data,
		int64_t *elapsed,
		int64_t *ntp) {
	if (const auto transport = _transport.load()) {
		transport->PullRenderData(
			bitsPerSample,
			rate,
			channels,
			frames,
			data,
			elapsed,
			ntp);
	}
}

class SimulatorDevice : public tgcalls::DefaultWrappedAudioDeviceModule {
public:
	explicit SimulatorDevice(
		webrtc::scoped_refptr<webrtc::AudioDeviceModule> output);

	int32_t RegisterAudioCallback(webrtc::AudioTransport *transport) override;
	int32_t InitRecording() override;
	bool RecordingIsInitialized() const override;
	int32_t StartRecording() override;
	int32_t StopRecording() override;
	bool Recording() const override;

private:
	const webrtc::scoped_refptr<webrtc::AudioDeviceModule> _input;
	PlayoutMeter _meter;

};

SimulatorDevice::SimulatorDevice(
	webrtc::scoped_refptr<webrtc::AudioDeviceModule> output)
: DefaultWrappedAudioDeviceModule(std::move(output))
, _input(tgcalls::FakeAudioDeviceModule::Creator(
	nullptr,
	std::make_shared<ToneRecorder>(),
	{ .samples_per_sec = kToneRate, .num_channels = 1 })(nullptr)) {
}

int32_t SimulatorDevice::RegisterAudioCallback(
		webrtc::AudioTransport *transport) {
	_meter.setTransport(transport);
	_input->RegisterAudioCallback(transport);
	return WrappedInstance()->RegisterAudioCallback(
		transport ? &_meter : nullptr);
}

int32_t SimulatorDevice::InitRecording() {
	return _input->InitRecording();
}

bool SimulatorDevice::RecordingIsInitialized() const {
	return _input->RecordingIsInitialized();
}

int32_t SimulatorDevice::StartRecording() {
	return _input->StartRecording();
}

int32_t SimulatorDevice::StopRecording() {
	return _input->StopRecording();
}

bool SimulatorDevice::Recording() const {
	return _input->Recording();
}

#endif // TARGET_OS_SIMULATOR
} // namespace

auto CreateCallAudioDeviceModule(bool recording)
-> webrtc::scoped_refptr<webrtc::AudioDeviceModule> {
	KeepSessionUntouched();
	[RTCAudioSession sharedInstance].useManualAudio = YES;
	auto result = webrtc::make_ref_counted<
		webrtc::tgcalls_ios_adm::AudioDeviceModuleIOS>(
			false,
			(!recording || (TARGET_OS_SIMULATOR != 0)),
			false,
			1);
#if TARGET_OS_SIMULATOR
	if (recording) {
		return webrtc::make_ref_counted<SimulatorDevice>(std::move(result));
	}
#endif // TARGET_OS_SIMULATOR
	return result;
}

void SetCallAudioReady(bool ready) {
	RTCAudioSession *session = [RTCAudioSession sharedInstance];
	session.useManualAudio = YES;
	if (ready) {
		RTCAudioSessionConfiguration *now
			= [RTCAudioSessionConfiguration currentConfiguration];
		now.inputNumberOfChannels = 1;
		now.outputNumberOfChannels = 1;
		[RTCAudioSessionConfiguration setWebRTCConfiguration:now];
		if (session.isInterrupted) {
			session.isInterrupted = NO;
			[session notifyDidEndInterruptionWithShouldResumeSession:YES];
		}
	}
	session.isAudioEnabled = ready;
}

} // namespace Webrtc::Platform
