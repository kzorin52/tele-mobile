#pragma once

#include "base/platform/base_platform_info.h"
#include "tele/scripting/tele_script_engine.h"

#include <string_view>

namespace Tele::Scripting {

inline constexpr auto kReadLimit = qint64(::Platform::IsMobile() ? 64 : 256)
	* 1024
	* 1024;

void AddFsNatives(JSContext *ctx, JSValueConst natives);
[[nodiscard]] std::string_view FsTypings();
[[nodiscard]] QString FsAreaFolder(const QString &scriptId);
[[nodiscard]] bool ShortcutName(const QString &path);

struct SaveTarget {
	QString path;
	bool folder = false;
	const char *code = nullptr;
	QString error;
};
[[nodiscard]] Fn<SaveTarget()> PrepareSaveTarget(
	JSContext *ctx,
	const QString &path,
	qint64 size,
	const QString &method);

} // namespace Tele::Scripting
