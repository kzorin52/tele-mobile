/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "platform/mobile/video_pip_mobile.h"

#include "base/qt_signal_producer.h"
#include "media/audio/media_audio.h"
#include "media/streaming/media_streaming_common.h"
#include "media/streaming/media_streaming_document.h"
#include "media/streaming/media_streaming_player.h"
#include "platform/platform_system_pip.h"
#include "ui/ui_utility.h"

#include <QtGui/QGuiApplication>

namespace Platform {
namespace {

constexpr auto kPauseDelay = 2 * crl::time(1000);
constexpr auto kVisiblePushInterval = crl::time(1000);

} // namespace

VideoPip::VideoPip(VideoPipDescriptor &&descriptor)
: _descriptor(std::move(descriptor))
, _instance(_descriptor.shared, nullptr)
, _system(_descriptor.screenshotProtected ? nullptr : CreateSystemPip({
	.window = _descriptor.window,
	.play = [=](bool playing) {
		if (_playing != playing) {
			_descriptor.playPause();
		}
	},
	.skip = [=](crl::time shift) {
		if (_length > 0) {
			_descriptor.seek(std::clamp(
				_position + shift,
				crl::time(),
				_length - 1));
		}
	},
	.started = [=] { refresh(); },
	.closed = [=] {
		if (hidden()) {
			pause();
		}
	},
}))
, _pauseTimer([=] {
	if (!_system || !_system->active()) {
		pause();
	}
}) {
	base::qt_signal_producer(
		qGuiApp,
		&QGuiApplication::applicationStateChanged
	) | rpl::on_next([=](Qt::ApplicationState state) {
		applicationStateChanged(state);
	}, _lifetime);
	refresh();
}

VideoPip::~VideoPip() = default;

bool VideoPip::hidden() const {
	return QGuiApplication::applicationState() != Qt::ApplicationActive;
}

void VideoPip::applicationStateChanged(Qt::ApplicationState state) {
	if (state == Qt::ApplicationActive) {
		_pauseTimer.cancel();
		if (_system) {
			_system->stop();
		}
		const auto window = _descriptor.window;
		crl::on_main(window.get(), [=] {
			Ui::ForceFullRepaint(window->window());
		});
	} else if (state == Qt::ApplicationSuspended) {
		_pauseTimer.callOnce(kPauseDelay);
	}
	refresh();
}

void VideoPip::pause() {
	if (_playing) {
		_descriptor.playPause();
	}
}

void VideoPip::refresh() {
	const auto &player = _instance.player();
	const auto state = player.prepareLegacyState();
	if (state.position != Media::kTimeUnknown
		&& state.length != Media::kTimeUnknown
		&& state.frequency > 0) {
		_position = (state.position * crl::time(1000)) / state.frequency;
		_length = (state.length * crl::time(1000)) / state.frequency;
	}
	_playing = !Media::Player::IsPausedOrPausing(state.state)
		&& !Media::Player::IsStoppedOrStopping(state.state);
	if (!_system) {
		return;
	}
	_system->setState({
		.position = _position,
		.length = _length,
		.speed = player.speed(),
		.playing = _playing,
	});
	if (!player.ready() || _instance.info().video.cover.isNull()) {
		return;
	}
	const auto shown = !hidden() && !_system->active();
	const auto frame = _instance.frameWithInfo();
	if (frame.index != _index) {
		const auto now = crl::now();
		const auto copies = (frame.format
			!= Media::Streaming::FrameFormat::NativeTexture);
		if (!shown || !copies || now - _pushed >= kVisiblePushInterval) {
			_index = frame.index;
			_pushed = now;
			const auto rotation = _descriptor.rotation
				+ _instance.info().video.rotation;
			_system->push(frame, rotation % 360);
		}
	}
	if (!shown) {
		_instance.markFrameShown();
	}
}

} // namespace Platform
