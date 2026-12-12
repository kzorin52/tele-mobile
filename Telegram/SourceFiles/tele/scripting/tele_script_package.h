#pragma once

namespace Tele::Scripting {

inline constexpr auto kScriptPackageDownloadLimit = qint64(5 * 1024 * 1024);

struct ScriptPackageFile {
	QString path;
	QByteArray content;
};

struct ScriptPackage {
	QString folder;
	QString entry;
	std::vector<ScriptPackageFile> files;
	QString error;
};

[[nodiscard]] bool IsScriptPackage(const QByteArray &content);
[[nodiscard]] ScriptPackage ReadScriptPackage(const QByteArray &zip);
[[nodiscard]] QString ScriptPackageId(
	const ScriptPackage &package,
	const QString &fileName);
[[nodiscard]] QByteArray ScriptPackageEntry(const ScriptPackage &package);
[[nodiscard]] bool SameScriptPackage(
	const QString &root,
	const ScriptPackage &package);
[[nodiscard]] QString InstallScriptPackage(
	const QString &id,
	const ScriptPackage &package);

} // namespace Tele::Scripting
