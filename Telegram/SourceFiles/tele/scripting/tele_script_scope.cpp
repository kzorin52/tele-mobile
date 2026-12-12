#include "tele/scripting/tele_script_scope.h"

#include "core/version.h"
#include "tele/scripting/tele_script_crypto.h"
#include "tele/scripting/tele_script_data.h"
#include "tele/scripting/tele_script_intl.h"
#include "tele/scripting/tele_script_native.h"
#include "tele/scripting/tele_script_web.h"
#include "tele/scripting/tele_script_websocket.h"
#include "tele/scripting/tele_script_worker.h"
#include "tele/tele_build.h"
#include "tele/tele_lowercase.h"
#include "tele/tele_translations.h"

namespace Tele::Scripting {
namespace {

constexpr auto kAppNatives = std::array<std::string_view, 45>{
	"page",
	"invalidatePage",
	"disposePage",
	"openPage",
	"registerSettings",
	"unregisterSettings",
	"abort",
	"openSettings",
	"openFile",
	"saveFile",
	"optionsList",
	"optionsGet",
	"optionsSet",
	"optionsOnChange",
	"onWake",
	"themeGet",
	"themeSetDark",
	"themeColor",
	"themeSetColors",
	"themeOnChange",
	"windowSetTitle",
	"windowSetBadge",
	"windowFlash",
	"playerCurrent",
	"playerControl",
	"playerOnChange",
	"accountsList",
	"accountsSwitch",
	"accountsOnChange",
	"exec",
	"registerMenuItem",
	"registerSettingsEntry",
	"openSection",
	"widgetRoots",
	"widgetInfo",
	"widgetChildren",
	"widgetParent",
	"widgetsFind",
	"widgetsObserve",
	"widgetSetVisible",
	"widgetSetText",
	"widgetInsert",
	"widgetInsertRow",
	"widgetClick",
	"widgetAddMenuItem",
};

constexpr auto kAppMembers = std::array<std::string_view, 18>{
	"version",
	"scriptName",
	"storage",
	"toast",
	"ui",
	"openUrl",
	"clipboard",
	"randomId",
	"app",
	"options",
	"unsafe",
	"accounts",
	"account",
	"onWake",
	"schedule",
	"registerSettings",
	"onUnload",
	"Message",
};

constexpr auto kAppProxy = R"js((tg, allowed) => new Proxy(tg, {
	get(target, key, receiver) {
		if (typeof key === 'string' && !allowed.includes(key) && Object.hasOwn(target, key)) {
			throw new TeleError('unsupported', 'app scripts use tg.account(id) for this');
		}
		return Reflect.get(target, key, receiver);
	},
}))js";

int Building = 0;

[[nodiscard]] std::vector<std::string> PropertyNames(
		JSContext *ctx,
		JSValueConst object) {
	auto result = std::vector<std::string>();
	auto properties = (JSPropertyEnum*)nullptr;
	auto count = uint32_t();
	if (JS_GetOwnPropertyNames(
			ctx,
			&properties,
			&count,
			object,
			JS_GPN_STRING_MASK) < 0) {
		return result;
	}
	result.reserve(count);
	for (auto i = uint32_t(); i != count; ++i) {
		if (const auto name = JS_AtomToCString(ctx, properties[i].atom)) {
			result.emplace_back(name);
			JS_FreeCString(ctx, name);
		}
	}
	JS_FreePropertyEnum(ctx, properties, count);
	return result;
}

JSValue AppOnly(
		JSContext *ctx,
		JSValueConst self,
		int argc,
		JSValueConst *argv) {
	return Building ? JS_UNDEFINED : ThrowAppScope(ctx);
}

} // namespace

QString PickLocalized(const LocalizedText &list, const QString &fallback) {
	if (list.empty()) {
		return fallback;
	}
	const auto find = [&](const QString &language) {
		return ranges::find_if(list, [&](const auto &pair) {
			return !pair.first.compare(language, Qt::CaseInsensitive);
		});
	};
	auto languages = UiLanguages();
	languages.push_back(u"en"_q);
	for (const auto &language : languages) {
		if (const auto i = find(language); i != end(list)) {
			return i->second;
		}
	}
	return list.front().second;
}

std::optional<LocalizedText> ReadLocalized(
		JSContext *ctx,
		JSValueConst value) {
	if (!JS_IsObject(value)
		|| JS_IsArray(value)
		|| JS_IsFunction(ctx, value)) {
		return std::nullopt;
	}
	auto result = LocalizedText();
	for (const auto &name : PropertyNames(ctx, value)) {
		auto text = JS_GetPropertyStr(ctx, value, name.c_str());
		if (JS_IsString(text)) {
			result.emplace_back(
				QString::fromStdString(name),
				FromStd(ToStd(ctx, text)));
		}
		JS_FreeValue(ctx, text);
	}
	return result;
}

QString TeleRequirementError(int tele) {
	const auto build = BuildNumber();
	return (build > 0 && tele > build)
		? Lower(u"Needs tele %1 or newer."_q).arg(tele)
		: QString();
}

JSValue MakeVersion(JSContext *ctx) {
	const auto telegram = u"%1.%2.%3"_q.arg(
		AppVersion / 1000000).arg(
		(AppVersion / 1000) % 1000).arg(
		AppVersion % 1000);
	auto result = JS_NewObject(ctx);
	JS_SetPropertyStr(ctx, result, "tele", JS_NewInt32(ctx, BuildNumber()));
	JS_SetPropertyStr(ctx, result, "telegram", NewString(ctx, telegram));
	JS_SetPropertyStr(
		ctx,
		result,
		"layer",
		JS_NewInt32(ctx, int(MTP::details::kCurrentLayer)));
	JS_FreezeObject(ctx, result);
	return result;
}

JSValue ThrowAppScope(JSContext *ctx) {
	return ThrowTeleError(
		ctx,
		"unsupported",
		u"app scripts use tg.account(id) for this"_q);
}

void RestrictToApp(JSContext *ctx, JSValueConst natives) {
	auto allowed = std::vector<std::string>(
		begin(kAppNatives),
		end(kAppNatives));
	auto safe = JS_NewObject(ctx);
	AddWebNatives(ctx, safe);
	AddIntlNatives(ctx, safe);
	AddWebSocketNatives(ctx, safe);
	AddDataNatives(ctx, safe);
	AddCryptoNatives(ctx, safe);
	AddWorkerNatives(ctx, safe);
	for (auto &name : PropertyNames(ctx, safe)) {
		allowed.push_back(std::move(name));
	}
	JS_FreeValue(ctx, safe);
	for (const auto &name : PropertyNames(ctx, natives)) {
		if (!ranges::contains(allowed, name)) {
			JS_SetPropertyStr(
				ctx,
				natives,
				name.c_str(),
				JS_NewCFunction(ctx, AppOnly, name.c_str(), 0));
		}
	}
}

void DefineAppScopeGetter(
		JSContext *ctx,
		JSValueConst object,
		const char *name) {
	const auto atom = JS_NewAtom(ctx, name);
	JS_DefinePropertyGetSet(
		ctx,
		object,
		atom,
		JS_NewCFunction(ctx, AppOnly, name, 0),
		JS_UNDEFINED,
		JS_PROP_CONFIGURABLE);
	JS_FreeAtom(ctx, atom);
}

JSValue MakeAppTg(JSContext *ctx, JSValue tg) {
	auto factory = JS_Eval(
		ctx,
		kAppProxy,
		std::strlen(kAppProxy),
		"<tele app scope>",
		JS_EVAL_TYPE_GLOBAL);
	if (JS_IsException(factory)) {
		JS_FreeValue(ctx, JS_GetException(ctx));
		return tg;
	}
	auto allowed = JS_NewArray(ctx);
	auto index = uint32_t();
	for (const auto &name : kAppMembers) {
		JS_SetPropertyUint32(
			ctx,
			allowed,
			index++,
			JS_NewStringLen(ctx, name.data(), name.size()));
	}
	JSValueConst args[] = { tg, allowed };
	auto result = JS_Call(ctx, factory, JS_UNDEFINED, 2, args);
	JS_FreeValue(ctx, allowed);
	JS_FreeValue(ctx, factory);
	if (JS_IsException(result)) {
		JS_FreeValue(ctx, JS_GetException(ctx));
		return tg;
	}
	JS_FreeValue(ctx, tg);
	return result;
}

AppScopeBuild::AppScopeBuild() {
	++Building;
}

AppScopeBuild::~AppScopeBuild() {
	--Building;
}

} // namespace Tele::Scripting
