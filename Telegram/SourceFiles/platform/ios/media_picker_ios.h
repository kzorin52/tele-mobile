/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

#include "tele/mobile/mobile_media_ui.h"

namespace Platform::MediaPicker {

using Source = Tele::Mobile::MediaSource;

struct Request {
	bool photos = false;
	bool videos = false;
	bool multiple = false;
	QStringList extensions;
};

// Thread: Main.
[[nodiscard]] bool CameraAvailable();
void Show(
	const Request &request,
	Source source,
	Fn<void(QStringList &&paths)> done,
	Fn<void()> failed);
void Share(const QString &path);
void Share(const QStringList &paths);
void Preview(const QString &path);
void SaveToPhotos(const QString &path, bool video, Fn<void(bool)> done);

[[nodiscard]] QString CreateTemporaryFolder();
void ClearTemporary();

} // namespace Platform::MediaPicker
