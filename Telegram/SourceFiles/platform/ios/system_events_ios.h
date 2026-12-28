/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

@class NSData;
@class NSDictionary;
@class NSError;

class QJsonObject;

namespace Platform::SystemEvents {

[[nodiscard]] QJsonObject ParseDictionary(NSDictionary *data);

[[nodiscard]] Fn<void()> LimitWait(Fn<void()> done);

void StartNotifications();
void StartPush();
void PushTokenReceived(NSData *token);
void PushTokenFailed(NSError *error);
void PushReceived(const QJsonObject &data, Fn<void()> done);
[[nodiscard]] bool PushReady();

} // namespace Platform::SystemEvents
