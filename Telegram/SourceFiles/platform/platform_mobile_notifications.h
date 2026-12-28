/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

#include "media/audio/media_audio_local_cache.h"
#include "window/notifications_manager.h"

namespace Platform::MobileNotifications {

using NotificationId = Window::Notifications::Manager::NotificationId;

enum class Permission : uchar {
	Unknown,
	Allowed,
	Denied,
};

struct Message {
	NotificationId id;
	QString title;
	QString subtitle;
	QString text;
	QImage userpic;
	Media::Audio::LocalSound sound;
	QString tag;
	QString draft;
	crl::time delay = 0;
	bool quiet = false;
	bool reply = false;
	bool markAsRead = false;
};

struct Response {
	enum class Type : uchar {
		Open,
		Reply,
		MarkAsRead,
	};

	Type type = Type::Open;
	NotificationId id;
	QString text;
	QString tag;
	Fn<void()> done;
};

void Show(Message &&message);
void Cancel(const QString &tag);
void Remove(Fn<bool(const NotificationId &)> filter);
void SetBadge(int count);

[[nodiscard]] rpl::producer<Permission> PermissionValue();
void RequestPermission();
void OpenSettings();

void SetResponseHandler(Fn<void(Response &&)> handler);

} // namespace Platform::MobileNotifications
