/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

namespace Platform::SystemCalls {

struct PushedCall {
	uint64 callId = 0;
	uint64 peerId = 0;
	uint64 selfId = 0;
	QString name;
	bool video = false;
};

struct CallInfo {
	uint64 id = 0;
	uint64 peerId = 0;
	QString name;
	bool video = false;
};

enum class EndReason : uchar {
	Failed,
	RemoteEnded,
	Unanswered,
	AnsweredElsewhere,
};

struct Handlers {
	Fn<void(uint64 id)> answer;
	Fn<void(uint64 id)> end;
	Fn<void(uint64 id, bool muted)> mute;
};

[[nodiscard]] bool Supported();
void SetHandlers(Handlers handlers);

void ReportPushedCall(const PushedCall &call, Fn<void()> done);
void ReportIncoming(const CallInfo &call, Fn<void(bool accepted)> done);
void ReportOutgoing(const CallInfo &call, Fn<void(bool accepted)> done);
void ReportConnected(uint64 id);
void ReportVideo(uint64 id, bool video);
void ReportMuted(uint64 id, bool muted);
void ReportEnded(uint64 id, EndReason reason);
void RequestAnswer(uint64 id);
void RequestEnd(uint64 id);

} // namespace Platform::SystemCalls
