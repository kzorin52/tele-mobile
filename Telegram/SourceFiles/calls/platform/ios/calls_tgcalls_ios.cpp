/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include <tgcalls/Instance.h>
#include <tgcalls/StaticThreads.h>
#include <tgcalls/VideoCaptureInterface.h>
#include <tgcalls/desktop_capturer/DesktopCaptureSourceHelper.h>
#include <tgcalls/desktop_capturer/DesktopCaptureSourceManager.h>
#include <macos/Sources/BroadcastAudio/BroadcastAudioCore.h>
#include <macos/Sources/BroadcastMedia/BroadcastListenerAudio.h>

namespace webrtc {

class DesktopCapturer {
};

} // namespace webrtc

namespace tgcalls {

class InstanceV2Impl;
class InstanceV2ReferenceImpl;

template <>
bool Register<InstanceV2Impl>() {
	return false;
}

template <>
bool Register<InstanceV2ReferenceImpl>() {
	return false;
}

std::shared_ptr<Threads> &StaticThreads::getThreads() {
	static auto result = std::shared_ptr<Threads>();
	return result;
}

std::unique_ptr<VideoCaptureInterface> VideoCaptureInterface::Create(
		std::shared_ptr<Threads> threads,
		std::string deviceId,
		bool isScreenCapture,
		std::shared_ptr<PlatformContext> platformContext) {
	return nullptr;
}

VideoCaptureInterface::~VideoCaptureInterface() = default;

DesktopCaptureSourceHelper::DesktopCaptureSourceHelper(
	DesktopCaptureSource source,
	DesktopCaptureSourceData data) {
}

DesktopCaptureSourceHelper::~DesktopCaptureSourceHelper() = default;

void DesktopCaptureSourceHelper::setOutput(
	std::shared_ptr<
		webrtc::VideoSinkInterface<webrtc::VideoFrame>> sink) const {
}

void DesktopCaptureSourceHelper::start() const {
}

DesktopCaptureSourceManager::DesktopCaptureSourceManager(
	DesktopCaptureType type) {
}

DesktopCaptureSourceManager::~DesktopCaptureSourceManager() = default;

std::vector<DesktopCaptureSource> DesktopCaptureSourceManager::sources() {
	return {};
}

} // namespace tgcalls

namespace broadcast_audio {

class CoreDevice {
};

Core::Core(Clock clock) {
}

Core::~Core() = default;

bool Core::play(int64_t timestampMs, int64_t startUs, int32_t offsetMs) {
	return false;
}

void Core::setActive(bool active) {
}

bool Core::isActive() const {
	return false;
}

void Core::setVolume(uint32_t ssrc, float gain) {
}

bool Core::reset() {
	return true;
}

std::vector<Level> Core::takeLevels() {
	return {};
}

bool Core::render(
		int16_t *samples,
		size_t frames,
		size_t channels,
		uint32_t sampleRate) {
	return false;
}

} // namespace broadcast_audio

namespace broadcast_media {

std::optional<DecodedListenerAudio> decodeListenerAudio(
		const uint8_t *data,
		size_t size) {
	return {};
}

bool enqueueListenerAudio(
		broadcast_audio::Core &core,
		int64_t timestampMs,
		DecodedListenerAudio const &audio) {
	return false;
}

} // namespace broadcast_media
