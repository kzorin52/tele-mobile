/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

#include "platform/platform_audio_session.h"
#include "platform/platform_call_audio.h"

namespace Platform::AudioSession {

enum class Mode {
	None,
	Ambient,
	Playback,
	Record,
	Call,
	VideoCall,
};

void SystemInterruptionBegan();
void SystemInterruptionEnded(bool resume);
void SystemBecameActive();
void SystemRouteChanged(bool outputLost);
void SystemServicesReset();
void SystemBackgroundTimeExpired();

namespace Native {

void Observe();
[[nodiscard]] bool Configure(Mode mode, bool activate);
void Deactivate();
[[nodiscard]] QString Route();
[[nodiscard]] std::vector<CallAudio::CallRoute> CallRoutes();
void SelectCallRoute(const QString &id);
void SetProximityMonitoring(bool enabled);
[[nodiscard]] bool InBackground();
void BeginBackgroundTime();
void EndBackgroundTime();

} // namespace Native
} // namespace Platform::AudioSession

namespace Platform::AudioCapture {

void Push(not_null<Device*> device, const int16 *samples, int count);

namespace Native {

struct Unit;

[[nodiscard]] Unit *Start(not_null<Device*> device, int frequency);
void Stop(Unit *unit);

} // namespace Native
} // namespace Platform::AudioCapture
