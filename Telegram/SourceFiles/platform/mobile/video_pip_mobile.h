/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

#include "base/timer.h"
#include "media/streaming/media_streaming_instance.h"

namespace Platform {

class SystemPip;

struct VideoPipDescriptor {
	not_null<QWidget*> window;
	std::shared_ptr<Media::Streaming::Document> shared;
	int rotation = 0;
	bool screenshotProtected = false;
	Fn<void()> playPause;
	Fn<void(crl::time position)> seek;
};

class VideoPip final {
public:
	explicit VideoPip(VideoPipDescriptor &&descriptor);
	~VideoPip();

	void refresh();

private:
	[[nodiscard]] bool hidden() const;
	void applicationStateChanged(Qt::ApplicationState state);
	void pause();

	const VideoPipDescriptor _descriptor;
	Media::Streaming::Instance _instance;
	std::unique_ptr<SystemPip> _system;
	base::Timer _pauseTimer;
	crl::time _position = 0;
	crl::time _length = 0;
	crl::time _pushed = 0;
	int _index = -1;
	bool _playing = false;
	rpl::lifetime _lifetime;

};

} // namespace Platform
