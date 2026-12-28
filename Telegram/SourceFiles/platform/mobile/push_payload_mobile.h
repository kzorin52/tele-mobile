/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

#include "data/data_peer_id.h"
#include "window/notifications_manager.h"

class QJsonObject;

namespace Platform {

struct PushCall {
	uint64 id = 0;
	QString name;
	QByteArray updates;
	bool video = false;
};

struct PushPayload {
	QString type;
	Window::Notifications::Manager::NotificationId id;
	std::vector<MsgId> messages;
	MsgId readTill = 0;
	PushCall call;
};

[[nodiscard]] PushPayload ParsePushPayload(const QJsonObject &data);

} // namespace Platform
