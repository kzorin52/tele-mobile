/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

#include <QtCore/QJsonObject>

namespace Platform::MobilePush {

enum class TokenType : uchar {
	Apns = 1,
	Fcm = 2,
	ApnsVoip = 9,
};

struct Token {
	TokenType type = TokenType::Apns;
	QString value;
	bool sandbox = false;

	friend inline bool operator==(const Token &, const Token &) = default;
};

enum class State : uchar {
	Unknown,
	Ready,
	Unavailable,
};

struct Payload {
	QJsonObject data;
	Fn<void()> done;
};

void Request();
[[nodiscard]] rpl::producer<State> StateValue();
[[nodiscard]] rpl::producer<std::vector<Token>> TokensValue();

void SetPayloadHandler(Fn<void(Payload &&)> handler);

} // namespace Platform::MobilePush
