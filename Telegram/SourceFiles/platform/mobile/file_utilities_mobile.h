/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

#include "platform/platform_file_utilities.h"

namespace Platform {
namespace File {
namespace Unfused {

inline void UnsafeOpenUrl(const QString &url) {
	return ::File::internal::UnsafeOpenUrlDefault(url);
}

inline void UnsafeOpenEmailLink(const QString &email) {
	return ::File::internal::UnsafeOpenEmailLinkDefault(email);
}

} // namespace Unfused

void Start();
void ShowInFolder(const QString &filepath);
void TrackExport(const QString &filepath);

} // namespace File

namespace FileDialog {

inline void InitLastPath() {
	::FileDialog::internal::InitLastPathDefault();
}

void Open(
	QPointer<QWidget> parent,
	const QString &filter,
	bool multiple,
	Fn<void(::FileDialog::OpenResult &&result)> callback,
	Fn<void()> failed);
[[nodiscard]] QString DownloadsFolder();

} // namespace FileDialog
} // namespace Platform
