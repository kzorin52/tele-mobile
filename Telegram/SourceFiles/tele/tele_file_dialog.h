#pragma once

namespace FileDialog {
struct OpenResult;
} // namespace FileDialog

namespace Tele {

[[nodiscard]] bool GetOpenPathSheet(
	QPointer<QWidget> parent,
	const QString &caption,
	const QString &filter,
	Fn<void(FileDialog::OpenResult &&result)> callback,
	Fn<void()> failed);
[[nodiscard]] bool GetOpenPathsSheet(
	QPointer<QWidget> parent,
	const QString &caption,
	const QString &filter,
	Fn<void(FileDialog::OpenResult &&result)> callback,
	Fn<void()> failed);
[[nodiscard]] bool GetWritePathSheet(
	QPointer<QWidget> parent,
	const QString &caption,
	const QString &filter,
	const QString &initialPath,
	Fn<void(QString &&result)> callback,
	Fn<void()> failed);
[[nodiscard]] bool GetFolderSheet(
	QPointer<QWidget> parent,
	const QString &caption,
	const QString &initialPath,
	Fn<void(QString &&result)> callback,
	Fn<void()> failed);

} // namespace Tele
