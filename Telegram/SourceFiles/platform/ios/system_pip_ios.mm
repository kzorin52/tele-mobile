/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "platform/platform_system_pip.h"

#include "base/platform/ios/base_utilities_ios.h"
#include "media/streaming/media_streaming_common.h"
#include "platform/mobile/helpers_mobile.h"

#include <QtWidgets/QWidget>

#include <AVFoundation/AVFoundation.h>
#include <AVKit/AVKit.h>
#include <UIKit/UIKit.h>
#include <VideoToolbox/VideoToolbox.h>

using namespace Platform;

namespace {

constexpr auto kTimescale = int32_t(1000);
constexpr auto kAllowedDrift = crl::time(500);

} // namespace

@interface TeleSystemPipView : UIView

@end

@implementation TeleSystemPipView

+ (Class)layerClass {
	return [AVSampleBufferDisplayLayer class];
}

@end

@interface TeleSystemPip : NSObject<
	AVPictureInPictureControllerDelegate,
	AVPictureInPictureSampleBufferPlaybackDelegate>

@property (nonatomic, readonly) BOOL active;

- (instancetype)initWithDescriptor:(SystemPip::Descriptor&&)descriptor;
- (void)setState:(SystemPip::State)state;
- (void)push:(CVPixelBufferRef)pixels;
- (void)stop;
- (void)destroy;

@end

@implementation TeleSystemPip {
	std::unique_ptr<SystemPip::Descriptor> _descriptor;
	SystemPip::State _state;
	TeleSystemPipView *_view;
	AVPictureInPictureController *_controller;
	CMTimebaseRef _timebase;
	CMVideoFormatDescriptionRef _format;
	BOOL _restoring;
}

- (instancetype)initWithDescriptor:(SystemPip::Descriptor&&)descriptor {
	if (self = [super init]) {
		_descriptor = std::make_unique<SystemPip::Descriptor>(
			std::move(descriptor));
		CMTimebaseCreateWithSourceClock(
			kCFAllocatorDefault,
			CMClockGetHostTimeClock(),
			&_timebase);
		_view = [[TeleSystemPipView alloc] initWithFrame:CGRectZero];
		_view.userInteractionEnabled = NO;
		[self layer].videoGravity = AVLayerVideoGravityResizeAspect;
		[self layer].controlTimebase = _timebase;
		[self place];

		AVPictureInPictureControllerContentSource *source
			= [[[AVPictureInPictureControllerContentSource alloc]
				initWithSampleBufferDisplayLayer:[self layer]
				playbackDelegate:self] autorelease];
		_controller = [[AVPictureInPictureController alloc]
			initWithContentSource:source];
		_controller.delegate = self;
	}
	return self;
}

- (void)dealloc {
	[self destroy];
	[super dealloc];
}

- (void)destroy {
	_descriptor = nullptr;
	_controller.delegate = nil;
	if (_controller.pictureInPictureActive) {
		[_controller stopPictureInPicture];
	}
	_controller.contentSource = nil;
	[std::exchange(_controller, nil) release];
	[_view removeFromSuperview];
	[std::exchange(_view, nil) release];
	if (const auto format = base::take(_format)) {
		CFRelease(format);
	}
	if (const auto timebase = base::take(_timebase)) {
		CFRelease(timebase);
	}
}

- (AVSampleBufferDisplayLayer*)layer {
	return (AVSampleBufferDisplayLayer*)_view.layer;
}

- (void)place {
	UIView *host = reinterpret_cast<UIView*>(
		_descriptor->window->window()->internalWinId());
	UIView *parent = host.superview;
	if (!parent) {
		return;
	} else if (_view.superview != parent) {
		[parent insertSubview:_view atIndex:0];
	} else if (parent.subviews.firstObject != _view) {
		[parent sendSubviewToBack:_view];
	}
	if (!CGRectEqualToRect(_view.frame, parent.bounds)) {
		_view.frame = parent.bounds;
	}
}

- (void)setState:(SystemPip::State)state {
	const auto was = std::exchange(_state, state);
	const auto now = crl::time(
		CMTimeGetSeconds(CMTimebaseGetTime(_timebase)) * 1000);
	const auto changed = (was.playing != state.playing)
		|| (was.speed != state.speed);
	if (changed || std::abs(now - state.position) > kAllowedDrift) {
		CMTimebaseSetTime(
			_timebase,
			CMTimeMake(state.position, kTimescale));
		CMTimebaseSetRate(_timebase, state.playing ? state.speed : 0.);
	}
	if (changed || was.length != state.length) {
		_controller.canStartPictureInPictureAutomaticallyFromInline
			= state.playing;
		[_controller invalidatePlaybackState];
	}
	if (!self.active) {
		[self place];
	}
}

- (void)push:(CVPixelBufferRef)pixels {
	if (!_format
		|| !CMVideoFormatDescriptionMatchesImageBuffer(_format, pixels)) {
		if (const auto format = base::take(_format)) {
			CFRelease(format);
		}
		if (CMVideoFormatDescriptionCreateForImageBuffer(
				kCFAllocatorDefault,
				pixels,
				&_format) != noErr) {
			return;
		}
	}
	const auto timing = CMSampleTimingInfo{
		.duration = kCMTimeInvalid,
		.presentationTimeStamp = CMTimebaseGetTime(_timebase),
		.decodeTimeStamp = kCMTimeInvalid,
	};
	auto sample = CMSampleBufferRef();
	if (CMSampleBufferCreateReadyWithImageBuffer(
			kCFAllocatorDefault,
			pixels,
			_format,
			&timing,
			&sample) != noErr) {
		return;
	}
	const auto attachments = CMSampleBufferGetSampleAttachmentsArray(
		sample,
		true);
	CFDictionarySetValue(
		(CFMutableDictionaryRef)CFArrayGetValueAtIndex(attachments, 0),
		kCMSampleAttachmentKey_DisplayImmediately,
		kCFBooleanTrue);
	AVSampleBufferVideoRenderer *renderer = [self layer].sampleBufferRenderer;
	if (renderer.status == AVQueuedSampleBufferRenderingStatusFailed
		|| renderer.requiresFlushToResumeDecoding) {
		[renderer flush];
	}
	[renderer enqueueSampleBuffer:sample];
	CFRelease(sample);
}

- (void)stop {
	if (self.active) {
		_restoring = YES;
		[_controller stopPictureInPicture];
	}
}

- (void)pictureInPictureControllerWillStartPictureInPicture:
		(AVPictureInPictureController*)controller {
	_active = YES;
	_restoring = NO;
	EnterFromSystem([&] {
		if (_descriptor) {
			_descriptor->started();
		}
	});
}

- (void)pictureInPictureController:(AVPictureInPictureController*)controller
		failedToStartPictureInPictureWithError:(NSError*)error {
	_active = NO;
	LOG(("System PiP Error: %1").arg(NS2QString([error description])));
}

- (void)pictureInPictureControllerDidStopPictureInPicture:
		(AVPictureInPictureController*)controller {
	_active = NO;
	if (std::exchange(_restoring, NO)) {
		return;
	}
	EnterFromSystem([&] {
		if (_descriptor) {
			_descriptor->closed();
		}
	});
}

- (void)pictureInPictureController:(AVPictureInPictureController*)controller
		restoreUserInterfaceForPictureInPictureStopWithCompletionHandler:
			(void(^)(BOOL restored))completionHandler {
	_restoring = YES;
	completionHandler(YES);
}

- (void)pictureInPictureController:(AVPictureInPictureController*)controller
		setPlaying:(BOOL)playing {
	EnterFromSystem([&] {
		if (_descriptor) {
			_descriptor->play(playing);
		}
	});
}

- (CMTimeRange)pictureInPictureControllerTimeRangeForPlayback:
		(AVPictureInPictureController*)controller {
	return CMTimeRangeMake(
		kCMTimeZero,
		CMTimeMake(std::max(_state.length, crl::time(1)), kTimescale));
}

- (BOOL)pictureInPictureControllerIsPlaybackPaused:
		(AVPictureInPictureController*)controller {
	return !_state.playing;
}

- (void)pictureInPictureController:(AVPictureInPictureController*)controller
		didTransitionToRenderSize:(CMVideoDimensions)size {
}

- (void)pictureInPictureController:(AVPictureInPictureController*)controller
		skipByInterval:(CMTime)interval
		completionHandler:(void(^)(void))completionHandler {
	const auto shift = crl::time(CMTimeGetSeconds(interval) * 1000);
	EnterFromSystem([&] {
		if (_descriptor) {
			_descriptor->skip(shift);
		}
	});
	completionHandler();
}

@end

namespace Platform {
namespace {

using Media::Streaming::FrameFormat;
using Media::Streaming::FrameWithInfo;

class Pixels final {
public:
	Pixels() = default;
	explicit Pixels(CVPixelBufferRef buffer) : _buffer(buffer) {
	}
	Pixels(Pixels &&other) : _buffer(base::take(other._buffer)) {
	}
	Pixels &operator=(Pixels &&other) {
		std::swap(_buffer, other._buffer);
		return *this;
	}
	~Pixels() {
		CVPixelBufferRelease(_buffer);
	}

	[[nodiscard]] CVPixelBufferRef get() const {
		return _buffer;
	}

private:
	CVPixelBufferRef _buffer = nullptr;

};

class Pool final {
public:
	~Pool() {
		CVPixelBufferPoolRelease(_pool);
	}

	[[nodiscard]] Pixels create(QSize size, OSType format) {
		if (_size != size || _format != format) {
			CVPixelBufferPoolRelease(base::take(_pool));
			_size = size;
			_format = format;
			CVPixelBufferPoolCreate(
				kCFAllocatorDefault,
				nullptr,
				(CFDictionaryRef)@{
					(id)kCVPixelBufferPixelFormatTypeKey: @(format),
					(id)kCVPixelBufferWidthKey: @(size.width()),
					(id)kCVPixelBufferHeightKey: @(size.height()),
					(id)kCVPixelBufferIOSurfacePropertiesKey: @{},
				},
				&_pool);
		}
		auto result = CVPixelBufferRef();
		if (_pool) {
			CVPixelBufferPoolCreatePixelBuffer(
				kCFAllocatorDefault,
				_pool,
				&result);
		}
		return Pixels(result);
	}

private:
	CVPixelBufferPoolRef _pool = nullptr;
	QSize _size;
	OSType _format = 0;

};

void CopyPlane(
		CVPixelBufferRef to,
		int plane,
		const void *from,
		int stride,
		int line,
		int height) {
	auto source = static_cast<const uchar*>(from);
	auto target = static_cast<uchar*>(
		CVPixelBufferGetBaseAddressOfPlane(to, plane));
	const auto skip = CVPixelBufferGetBytesPerRowOfPlane(to, plane);
	for (auto y = 0; y != height; ++y) {
		memcpy(target, source, line);
		source += stride;
		target += skip;
	}
}

void InterleaveChroma(
		CVPixelBufferRef to,
		const Media::Streaming::FrameYUV &yuv) {
	auto u = static_cast<const uchar*>(yuv.u.data);
	auto v = static_cast<const uchar*>(yuv.v.data);
	auto target = static_cast<uchar*>(
		CVPixelBufferGetBaseAddressOfPlane(to, 1));
	const auto skip = CVPixelBufferGetBytesPerRowOfPlane(to, 1);
	for (auto y = 0; y != yuv.chromaSize.height(); ++y) {
		for (auto x = 0; x != yuv.chromaSize.width(); ++x) {
			target[2 * x] = u[x];
			target[2 * x + 1] = v[x];
		}
		u += yuv.u.stride;
		v += yuv.v.stride;
		target += skip;
	}
}

class SystemPipIos final : public SystemPip {
public:
	explicit SystemPipIos(Descriptor &&descriptor)
	: _native([[TeleSystemPip alloc]
		initWithDescriptor:std::move(descriptor)]) {
	}
	~SystemPipIos() {
		[_native destroy];
		[_native release];
		if (_rotation) {
			VTPixelRotationSessionInvalidate(_rotation);
			CFRelease(_rotation);
		}
	}

	bool active() const override {
		return _native.active;
	}
	void setState(State state) override {
		[_native setState:state];
	}
	void push(const FrameWithInfo &frame, int rotation) override {
		@autoreleasepool {

		auto pixels = prepare(frame);
		if (pixels.get() && rotation) {
			pixels = rotate(std::move(pixels), rotation);
		}
		if (pixels.get()) {
			[_native push:pixels.get()];
		}

		}
	}
	void stop() override {
		[_native stop];
	}

private:
	[[nodiscard]] Pixels prepare(const FrameWithInfo &frame);
	[[nodiscard]] Pixels rotate(Pixels &&pixels, int rotation);

	TeleSystemPip *_native = nil;
	Pool _frames;
	Pool _rotated;
	VTPixelRotationSessionRef _rotation = nullptr;

};

Pixels SystemPipIos::prepare(const FrameWithInfo &frame) {
	if (frame.format == FrameFormat::NativeTexture) {
		return Pixels(CVPixelBufferRetain(
			static_cast<CVPixelBufferRef>(frame.nativeFrame->pixelBuffer)));
	}
	const auto image = (frame.format == FrameFormat::ARGB32);
	const auto planar = (frame.format == FrameFormat::YUV420);
	if (!image && !planar && frame.format != FrameFormat::NV12) {
		return {};
	}
	const auto size = image ? frame.image.size() : frame.yuv->size;
	if (size.isEmpty()) {
		return {};
	}
	auto result = _frames.create(size, image
		? kCVPixelFormatType_32BGRA
		: kCVPixelFormatType_420YpCbCr8BiPlanarVideoRange);
	const auto buffer = result.get();
	if (!buffer
		|| CVPixelBufferLockBaseAddress(buffer, 0) != kCVReturnSuccess) {
		return {};
	}
	if (image) {
		CopyPlane(
			buffer,
			0,
			frame.image.constBits(),
			frame.image.bytesPerLine(),
			size.width() * 4,
			size.height());
	} else {
		const auto &yuv = *frame.yuv;
		CopyPlane(
			buffer,
			0,
			yuv.y.data,
			yuv.y.stride,
			size.width(),
			size.height());
		if (planar) {
			InterleaveChroma(buffer, yuv);
		} else {
			CopyPlane(
				buffer,
				1,
				yuv.u.data,
				yuv.u.stride,
				yuv.chromaSize.width() * 2,
				yuv.chromaSize.height());
		}
	}
	CVPixelBufferUnlockBaseAddress(buffer, 0);
	return result;
}

Pixels SystemPipIos::rotate(Pixels &&pixels, int rotation) {
	if (!_rotation && VTPixelRotationSessionCreate(
			kCFAllocatorDefault,
			&_rotation) != noErr) {
		return std::move(pixels);
	}
	VTSessionSetProperty(
		_rotation,
		kVTPixelRotationPropertyKey_Rotation,
		((rotation == 90)
			? kVTRotation_CW90
			: (rotation == 180)
			? kVTRotation_180
			: kVTRotation_CCW90));
	const auto from = pixels.get();
	const auto size = QSize(
		int(CVPixelBufferGetWidth(from)),
		int(CVPixelBufferGetHeight(from)));
	auto result = _rotated.create(
		(rotation == 180) ? size : size.transposed(),
		CVPixelBufferGetPixelFormatType(from));
	return (result.get()
		&& (VTPixelRotationSessionRotateImage(_rotation, from, result.get())
			== noErr))
		? std::move(result)
		: std::move(pixels);
}

} // namespace

std::unique_ptr<SystemPip> CreateSystemPip(
		SystemPip::Descriptor &&descriptor) {
	return [AVPictureInPictureController isPictureInPictureSupported]
		? std::make_unique<SystemPipIos>(std::move(descriptor))
		: nullptr;
}

} // namespace Platform
