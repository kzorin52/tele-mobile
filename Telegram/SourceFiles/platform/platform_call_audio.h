/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

#include <rpl/producer.h>

namespace Platform::CallAudio {

inline const auto kSpeakerRouteId = u"speaker"_q;
inline const auto kEarpieceRouteId = u"earpiece"_q;

struct CallOptions {
	bool video = false;
	bool microphone = false;
	bool systemActivates = false;
};

struct CallRoute {
	enum class Kind {
		Earpiece,
		Speaker,
		Bluetooth,
		Headset,
		Other,
	};

	QString id;
	QString name;
	Kind kind = Kind::Other;
	bool current = false;

	friend inline bool operator==(
		const CallRoute &,
		const CallRoute &) = default;
};

[[nodiscard]] bool StartCall(CallOptions options);
void StopCall();
void SetCallVideo(bool video);
void CallActivatedExternally(bool active);

[[nodiscard]] rpl::producer<bool> CallReadyValue();
[[nodiscard]] rpl::producer<std::vector<CallRoute>> CallRoutesValue();
void SelectCallRoute(const QString &id);

} // namespace Platform::CallAudio
