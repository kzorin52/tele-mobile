/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

#include "platform/platform_specific.h"

namespace Platform {

inline bool CheckAppTranslocation() {
	return true;
}

inline void SetApplicationIcon(const QIcon &icon) {
}

inline void IgnoreApplicationActivationRightNow() {
}

inline bool AutostartSupported() {
	return false;
}

inline void AutostartRequestStateFromSystem(Fn<void(bool)> callback) {
}

inline void AutostartToggle(bool enabled, Fn<void(bool)> done) {
	if (done) {
		done(false);
	}
}

inline bool AutostartSkip() {
	return !cAutoStart();
}

inline bool TrayIconSupported() {
	return false;
}

inline bool SkipTaskbarSupported() {
	return false;
}

inline bool ScreenshotProtectionSupported() {
	return false;
}

inline bool AmbientScreenshotProtectionSupported() {
	return false;
}

inline void SetWindowScreenshotProtection(
		not_null<QWidget*> window,
		bool enabled) {
}

inline void WriteCrashDumpDetails() {
}

inline void NewVersionLaunched(int oldVersion) {
}

inline QString ApplicationIconName() {
	return {};
}

inline bool PreventsQuit(Core::QuitReason reason) {
	return false;
}

inline QString ExecutablePathForShortcuts() {
	return cExeDir() + cExeName();
}

inline void ActivateThisProcess() {
}

inline uint64 ActivationWindowId(not_null<QWidget*> window) {
	return 1;
}

inline void ActivateOtherProcess(uint64 processId, uint64 windowId) {
}

inline bool WaitForProcessExit(uint64 processId, crl::time timeout) {
	return true;
}

namespace ThirdParty {

inline void start() {
}

inline void finish() {
}

} // namespace ThirdParty
} // namespace Platform

inline void psCheckLocalSocket(const QString &serverName) {
	QFile address(serverName);
	if (address.exists()) {
		address.remove();
	}
}

QString psAppDataPath();

inline void psSendToMenu(bool send, bool silent = false) {
}

inline int psCleanup() {
	return 0;
}

inline int psFixPrevious() {
	return 0;
}

inline void psDownloadPathEnableAccess() {
}

inline QByteArray psDownloadPathBookmark(const QString &path) {
	return QByteArray();
}
