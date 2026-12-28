#pragma once

#include "base/weak_ptr.h"
#include "tele/scripting/tele_script_engine.h"
#include "tele/scripting/tele_script_permissions.h"

namespace Main {
class Session;
} // namespace Main

namespace Tele::Scripting {

class Instance;

[[nodiscard]] QString FromStd(std::string_view text);
[[nodiscard]] std::string ToStd(JSContext *ctx, JSValueConst value);
[[nodiscard]] JSValue NewString(JSContext *ctx, const QString &text);
[[nodiscard]] JSValue NewBytes(JSContext *ctx, const QByteArray &bytes);
[[nodiscard]] std::optional<QByteArray> BytesFrom(
	JSContext *ctx,
	JSValueConst value);
[[nodiscard]] QString StringProperty(
	JSContext *ctx,
	JSValueConst object,
	const char *name);
[[nodiscard]] bool BoolProperty(
	JSContext *ctx,
	JSValueConst object,
	const char *name);
[[nodiscard]] std::optional<double> NumberProperty(
	JSContext *ctx,
	JSValueConst object,
	const char *name);

JSValue MakeTeleError(
	JSContext *ctx,
	const char *code,
	const QString &message,
	const QString &grant = QString());
JSValue ThrowTeleError(
	JSContext *ctx,
	const char *code,
	const QString &message,
	const QString &grant = QString());
JSValue ThrowNotGranted(
	JSContext *ctx,
	const QString &what,
	const QString &grant);
[[nodiscard]] Instance *Permitted(
	JSContext *ctx,
	Capability capability,
	std::string_view scope,
	const char *what);

struct NativeFunction {
	const char *name = nullptr;
	JSCFunctionMagic *function = nullptr;
	int length = 0;
	int magic = 0;
};
void AddNatives(
	JSContext *ctx,
	JSValueConst natives,
	std::initializer_list<NativeFunction> list);

struct Pending {
	base::weak_ptr<Instance> instance;
	int key = 0;
};
[[nodiscard]] std::pair<Pending, JSValue> NewPending(JSContext *ctx);
void Resolve(const Pending &pending, Fn<JSValue(JSContext*)> value);
void Reject(
	const Pending &pending,
	const char *code,
	const QString &message);
void RejectWith(const Pending &pending, Fn<JSValue(JSContext*)> error);

[[nodiscard]] int KeepFunction(
	not_null<Instance*> instance,
	JSValueConst function);
void CallKept(
	const base::weak_ptr<Instance> &instance,
	int id,
	Fn<JSValue(JSContext*)> payload,
	const QString &where);
void PostKept(
	const base::weak_ptr<Instance> &instance,
	int id,
	Fn<JSValue(JSContext*)> payload,
	const QString &where);
void ForgetKept(const base::weak_ptr<Instance> &instance, int id);

[[nodiscard]] rpl::lifetime &ScriptLifetime(not_null<Instance*> instance);
[[nodiscard]] QString ScriptId(not_null<Instance*> instance);
[[nodiscard]] not_null<Main::Session*> ScriptSession(
	not_null<Instance*> instance);

} // namespace Tele::Scripting
