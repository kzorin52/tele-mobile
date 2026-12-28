/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "platform/mobile/audio_session_mobile.h"

#include "base/call_delayed.h"
#include "core/application.h"
#include "platform/platform_specific.h"

#include <crl/crl_queue.h>

#include <alc.h>

#include <array>
#include <atomic>

namespace Platform {
namespace AudioSession {
namespace {

using namespace CallAudio;

constexpr auto kDeactivateDelay = crl::time(1000);
constexpr auto kDeactivateInBackgroundDelay = crl::time(20'000);
constexpr auto kReopenDelay = crl::time(150);

struct QueueState {
	bool deviceOpen = false;
	bool playbackRequired = false;
	bool capturing = false;
	bool call = false;
	CallOptions options;
	bool earpiece = false;
	Mode active = Mode::None;
	int deactivation = 0;
	bool backgroundTime = false;
	QString route;
};

struct MainState {
	Fn<void()> reopenDevice;
	rpl::event_stream<Interruption> interruptions;
	rpl::event_stream<> recordingInterruptions;
	rpl::variable<std::vector<CallRoute>> routes;
	rpl::variable<bool> ready = false;
	QString selectedRoute;
	CallOptions options;
	int holds = 0;
	bool call = false;
	bool callHold = false;
	bool externallyActive = false;
	bool interrupted = false;
	bool reopenScheduled = false;
};

[[nodiscard]] crl::queue &Queue() {
	static const auto result = new crl::queue();
	return *result;
}

[[nodiscard]] QueueState &OnQueue() {
	static const auto result = new QueueState();
	return *result;
}

[[nodiscard]] MainState &OnMain() {
	static const auto result = new MainState();
	return *result;
}

[[nodiscard]] Mode Needed(const QueueState &state) {
	return state.call
		? (!state.options.microphone
			? Mode::Playback
			: (state.options.video && !state.earpiece)
			? Mode::VideoCall
			: Mode::Call)
		: state.capturing
		? Mode::Record
		: !state.deviceOpen
		? Mode::None
		: state.playbackRequired
		? Mode::Playback
		: Mode::Ambient;
}

void EndBackgroundTime(QueueState &state) {
	if (base::take(state.backgroundTime)) {
		Native::EndBackgroundTime();
	}
}

void Deactivate(QueueState &state) {
	if (Needed(state) == Mode::None && state.active != Mode::None) {
		Native::Deactivate();
		state.active = Mode::None;
		state.playbackRequired = false;
	}
	EndBackgroundTime(state);
}

void ScheduleDeactivate(QueueState &state) {
	const auto id = ++state.deactivation;
	const auto background = (state.active == Mode::Playback)
		&& Native::InBackground();
	if (background && !std::exchange(state.backgroundTime, true)) {
		Native::BeginBackgroundTime();
	}
	const auto delay = background
		? kDeactivateInBackgroundDelay
		: kDeactivateDelay;
	crl::on_main([=] {
		base::call_delayed(delay, [=] {
			Queue().async([=] {
				auto &state = OnQueue();
				if (state.deactivation == id) {
					Deactivate(state);
				}
			});
		});
	});
}

[[nodiscard]] bool Apply(QueueState &state) {
	const auto mode = Needed(state);
	if (mode == Mode::None) {
		ScheduleDeactivate(state);
		return true;
	}
	++state.deactivation;
	EndBackgroundTime(state);
	if (state.active == mode) {
		return true;
	}
	const auto activate = !state.call || !state.options.systemActivates;
	if (!Native::Configure(mode, activate)) {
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
	auto result = true;
	Queue().sync([&] {
		auto &state = OnQueue();
		if (state.capturing == capturing) {
			return;
		} else if (capturing && state.call) {
			result = false;
			return;
		}
		state.capturing = capturing;
		result = Apply(state);
		if (!result) {
			state.capturing = false;
		}
	});
	return result;
}

void Hold() {
	auto &state = OnMain();
	++state.holds;
	state.interruptions.fire(Interruption::Began);
}

void Release() {
	auto &state = OnMain();
	Expects(state.holds > 0);

	if (!--state.holds && !state.interrupted) {
		state.interruptions.fire(Interruption::Resume);
	}
}

void CaptureOpened() {
	crl::on_main([] { Hold(); });
}

void CaptureClosed() {
	crl::on_main([] { Release(); });
}

void Reopen() {
	if (const auto callback = OnMain().reopenDevice) {
		callback();
	}
}

void StopRecording() {
	auto capturing = false;
	Queue().sync([&] {
		capturing = OnQueue().capturing;
	});
	if (capturing) {
		OnMain().recordingInterruptions.fire({});
	}
}

void SessionLost(bool keepPlayback) {
	Queue().sync([&] {
		auto &state = OnQueue();
		state.active = Mode::None;
		if (!keepPlayback) {
			state.playbackRequired = false;
		}
	});
	OnMain().ready = false;
	StopRecording();
}

void RefreshRoutes() {
	auto &state = OnMain();
	if (state.call) {
		state.routes = Native::CallRoutes();
	}
	const auto &list = state.routes.current();
	const auto i = ranges::find(list, true, &CallRoute::current);
	Native::SetProximityMonitoring(state.call
		&& state.options.microphone
		&& (i != end(list))
		&& (i->kind == CallRoute::Kind::Earpiece));
}

[[nodiscard]] bool ApplyCall() {
	const auto &main = OnMain();
	auto result = false;
	Queue().sync([&] {
		auto &state = OnQueue();
		state.call = main.call;
		state.options = main.options;
		state.earpiece = (main.selectedRoute == kEarpieceRouteId);
		result = Apply(state);
	});
	return result;
}

[[nodiscard]] bool ConfigureCall() {
	auto &state = OnMain();
	const auto result = ApplyCall();
	if (result && !state.selectedRoute.isEmpty()) {
		Native::SelectCallRoute(state.selectedRoute);
	}
	RefreshRoutes();
	return result;
}

void RestoreCall() {
	auto &state = OnMain();
	if (state.call) {
		state.ready = ConfigureCall()
			&& (!state.options.systemActivates || state.externallyActive);
	}
}

void ReleaseCall() {
	if (base::take(OnMain().callHold)) {
		Release();
	}
}

void ReopenIfRouteChanged() {
	OnMain().reopenScheduled = false;
	auto changed = false;
	Queue().sync([&] {
		auto &state = OnQueue();
		changed = state.deviceOpen && (Native::Route() != state.route);
	});
	if (changed) {
		Reopen();
	}
}

} // namespace

void SystemInterruptionBegan() {
	crl::on_main([] {
		auto &state = OnMain();
		state.interrupted = true;
		SessionLost(false);
		state.interruptions.fire(Interruption::Began);
		Reopen();
	});
}

void SystemInterruptionEnded(bool resume) {
	crl::on_main([=] {
		auto &state = OnMain();
		state.interrupted = false;
		RestoreCall();
		if (!resume) {
			state.interruptions.fire(Interruption::Ended);
		} else if (!state.holds) {
			state.interruptions.fire(Interruption::Resume);
		}
	});
}

void SystemBecameActive() {
	crl::on_main([] {
		if (OnMain().interrupted) {
			RestoreCall();
		}
	});
}

void SystemRouteChanged(bool outputLost) {
	crl::on_main([=] {
		auto &state = OnMain();
		RefreshRoutes();
		const auto &list = state.routes.current();
		const auto now = ranges::find(list, true, &CallRoute::current);
		const auto builtin = [](const QString &id) {
			return (id == kSpeakerRouteId) || (id == kEarpieceRouteId);
		};
		const auto replaced = (now != end(list))
			&& builtin(state.selectedRoute)
			&& !builtin(now->id);
		if (outputLost || replaced) {
			state.selectedRoute = QString();
		}
		if (outputLost) {
			state.interruptions.fire(Interruption::Began);
			state.interruptions.fire(Interruption::Ended);
		}
		if (!state.reopenScheduled) {
			state.reopenScheduled = true;
			base::call_delayed(kReopenDelay, ReopenIfRouteChanged);
		}
	});
}

void SystemServicesReset() {
	crl::on_main([] {
		SessionLost(true);
		RestoreCall();
		Reopen();
	});
}

void SystemBackgroundTimeExpired() {
	Queue().sync([] {
		Deactivate(OnQueue());
	});
}

void Start(Fn<void()> reopenDevice) {
	OnMain().reopenDevice = std::move(reopenDevice);

	static auto Observing = false;
	if (!std::exchange(Observing, true)) {
		Native::Observe();
	}
}

rpl::producer<Interruption> Interruptions() {
	return OnMain().interruptions.events();
}

rpl::producer<> RecordingInterruptions() {
	return OnMain().recordingInterruptions.events();
}

bool PrepareRecording() {
	return SetCapturing(true);
}

void InterruptRecording() {
	OnMain().recordingInterruptions.fire({});
}

bool Open() {
	auto result = false;
	Queue().sync([&] {
		auto &state = OnQueue();
		state.deviceOpen = true;
		result = Apply(state);
		if (result) {
			state.route = Native::Route();
		} else {
			state.deviceOpen = false;
			state.playbackRequired = false;
		}
	});
	return result;
}

void Close() {
	Queue().async([] {
		auto &state = OnQueue();
		if (state.deviceOpen) {
			state.deviceOpen = false;
			[[maybe_unused]] const auto applied = Apply(state);
		}
	});
}

void RequirePlayback() {
	Queue().sync([] {
		auto &state = OnQueue();
		state.playbackRequired = true;
		if (state.deviceOpen) {
			[[maybe_unused]] const auto applied = Apply(state);
		}
	});
}

} // namespace AudioSession

namespace CallAudio {

using namespace AudioSession;

bool StartCall(CallOptions options) {
	auto &state = OnMain();
	if (!state.call) {
		state.call = true;
		state.selectedRoute = QString();
		if (!std::exchange(state.callHold, true)) {
			Hold();
		}
		StopRecording();
	}
	state.options = options;
	if (!ConfigureCall()) {
		StopCall();
		return false;
	}
	state.ready = !options.systemActivates || state.externallyActive;
	return true;
}

void StopCall() {
	auto &state = OnMain();
	if (!base::take(state.call)) {
		return;
	}
	state.ready = false;
	if (!state.selectedRoute.isEmpty()) {
		Native::SelectCallRoute(QString());
	}
	[[maybe_unused]] const auto applied = ApplyCall();
	state.routes = std::vector<CallRoute>();
	RefreshRoutes();
	if (!state.externallyActive) {
		ReleaseCall();
	}
}

void SetCallVideo(bool video) {
	auto &state = OnMain();
	if (state.call && state.options.video != video) {
		state.options.video = video;
		[[maybe_unused]] const auto applied = ConfigureCall();
	}
}

void CallActivatedExternally(bool active) {
	auto &state = OnMain();
	const auto was = std::exchange(state.externallyActive, active);
	if (state.call) {
		if (state.options.systemActivates) {
			state.ready = active;
			RefreshRoutes();
		} else if (was && !active) {
			SessionLost(true);
			RestoreCall();
		}
	} else if (!active) {
		Queue().sync([] {
			auto &state = OnQueue();
			state.active = Mode::None;
			if (Needed(state) != Mode::None) {
				[[maybe_unused]] const auto applied = Apply(state);
			}
		});
		ReleaseCall();
	}
}

rpl::producer<bool> CallReadyValue() {
	return OnMain().ready.value();
}

rpl::producer<std::vector<CallRoute>> CallRoutesValue() {
	return OnMain().routes.value();
}

void SelectCallRoute(const QString &id) {
	auto &state = OnMain();
	if (state.call) {
		state.selectedRoute = id;
		[[maybe_unused]] const auto applied = ConfigureCall();
	}
}

} // namespace CallAudio

namespace AudioCapture {
namespace {

constexpr auto kRingSize = uint32(1 << 17);

} // namespace

struct Device {
	int frequency = 0;
	Native::Unit *unit = nullptr;
	std::atomic<uint32> written = 0;
	std::atomic<uint32> taken = 0;
	std::atomic<bool> failed = false;
	std::array<int16, kRingSize> ring;
};

void Push(not_null<Device*> device, const int16 *samples, int count) {
	const auto written = device->written.load(std::memory_order_relaxed);
	const auto taken = device->taken.load(std::memory_order_acquire);
	const auto size = std::min(
		uint32(count),
		kRingSize - (written - taken));
	const auto offset = written % kRingSize;
	const auto first = std::min(size, kRingSize - offset);
	std::copy(samples, samples + first, device->ring.data() + offset);
	std::copy(samples + first, samples + size, device->ring.data());
	device->written.store(written + size, std::memory_order_release);
}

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
	if (AudioSession::SetCapturing(true)) {
		device->unit = Native::Start(device, device->frequency);
	}
	device->failed = !device->unit;
}

void alcCaptureStop(Device *device) {
	if (const auto unit = base::take(device->unit)) {
		Native::Stop(unit);
	}
	device->failed = false;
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
