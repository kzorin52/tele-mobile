#pragma once

#include <quickjs.h>

namespace Tele::Scripting {

using LocalizedText = std::vector<std::pair<QString, QString>>;

[[nodiscard]] QString PickLocalized(
	const LocalizedText &list,
	const QString &fallback);
[[nodiscard]] std::optional<LocalizedText> ReadLocalized(
	JSContext *ctx,
	JSValueConst value);
[[nodiscard]] QString TeleRequirementError(int tele);
[[nodiscard]] JSValue MakeVersion(JSContext *ctx);
JSValue ThrowAppScope(JSContext *ctx);
void RestrictToApp(JSContext *ctx, JSValueConst natives);
void DefineAppScopeGetter(
	JSContext *ctx,
	JSValueConst object,
	const char *name);
[[nodiscard]] JSValue MakeAppTg(JSContext *ctx, JSValue tg);

class AppScopeBuild final {
public:
	AppScopeBuild();
	~AppScopeBuild();

	AppScopeBuild(const AppScopeBuild &) = delete;
	AppScopeBuild &operator=(const AppScopeBuild &) = delete;

};

} // namespace Tele::Scripting
