/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

namespace Platform {

void OpenStartUrl(const QUrl &url);
void TakeEarlyStartUrls();

[[nodiscard]] bool IsStartUrlScheme(const QString &scheme);

} // namespace Platform
