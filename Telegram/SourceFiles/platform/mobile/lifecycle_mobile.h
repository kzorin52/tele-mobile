/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

#include "platform/platform_lifecycle.h"

namespace Platform {

class BackgroundTask {
public:
	virtual ~BackgroundTask() = default;

};

[[nodiscard]] std::unique_ptr<BackgroundTask> StartBackgroundTask(
	Fn<void()> expired);
void WatchMemoryWarnings(Fn<void()> callback, rpl::lifetime &lifetime);
void WatchDeviceLock(Fn<void(bool locked)> callback, rpl::lifetime &lifetime);
void WatchNetwork(Fn<void()> changed, rpl::lifetime &lifetime);
void WatchScreenshots(Fn<void()> callback, rpl::lifetime &lifetime);
[[nodiscard]] rpl::producer<bool> ScreenRecordedValue();
void ReleaseSystemMemory();
void ShowSwitcherCover(not_null<QWidget*> window, QColor color);
void HideSwitcherCover();
[[nodiscard]] bool SystemViewShown();
void CloseSystemViews();
[[nodiscard]] bool SecretWindowShown();

} // namespace Platform
