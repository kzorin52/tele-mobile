/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

#include <rpl/producer.h>

namespace Platform::AudioSession {

enum class Interruption {
	Began,
	Ended,
	Resume,
};

void Start(Fn<void()> reopenDevice);
[[nodiscard]] rpl::producer<Interruption> Interruptions();
[[nodiscard]] rpl::producer<> RecordingInterruptions();
[[nodiscard]] bool PrepareRecording();
void InterruptRecording();

[[nodiscard]] bool Open();
void Close();
void RequirePlayback();

} // namespace Platform::AudioSession

namespace Platform::AudioCapture {

struct Device;

[[nodiscard]] Device *Open(int frequency);
[[nodiscard]] bool ErrorHappened(Device *device);

void alcCaptureStart(Device *device);
void alcCaptureStop(Device *device);
void alcCaptureCloseDevice(Device *device);
void alcCaptureSamples(Device *device, void *buffer, int samples);
void alcGetIntegerv(Device *device, int param, int size, int *values);

} // namespace Platform::AudioCapture
