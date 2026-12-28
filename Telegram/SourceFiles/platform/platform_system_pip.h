/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

namespace Media::Streaming {
struct FrameWithInfo;
} // namespace Media::Streaming

namespace Platform {

class SystemPip {
public:
	struct Descriptor {
		not_null<QWidget*> window;
		Fn<void(bool playing)> play;
		Fn<void(crl::time shift)> skip;
		Fn<void()> started;
		Fn<void()> closed;
	};
	struct State {
		crl::time position = 0;
		crl::time length = 0;
		float64 speed = 1.;
		bool playing = false;
	};

	virtual ~SystemPip() = default;

	[[nodiscard]] virtual bool active() const = 0;
	virtual void setState(State state) = 0;
	virtual void push(
		const Media::Streaming::FrameWithInfo &frame,
		int rotation) = 0;
	virtual void stop() = 0;

};

[[nodiscard]] std::unique_ptr<SystemPip> CreateSystemPip(
	SystemPip::Descriptor &&descriptor);

} // namespace Platform
