/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

namespace Platform {

void PrepareWorkingDir(const QString &path);
void WaitForUnlockedFiles(Fn<void()> failed);
void StartLifecycle(rpl::lifetime &lifetime);
void ExplainRestart();
void SetScriptsOffShortcut(const QString &title);
void WakeInBackground(
	Fn<void()> done,
	crl::time duration = 15 * crl::time(1000));

} // namespace Platform
