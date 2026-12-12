#pragma once

#include "tele/scripting/tele_script_engine.h"
#include "tele/tele_menu_icon.h"

namespace Tele::Scripting {

class Instance;

struct ScriptIcon {
	const style::icon *builtin = nullptr;
	std::shared_ptr<const MenuIcon> custom;

	[[nodiscard]] bool empty() const {
		return !builtin && !custom;
	}
	[[nodiscard]] std::shared_ptr<const MenuIcon> painter() const;
};

[[nodiscard]] std::optional<ScriptIcon> ReadScriptIcon(
	JSContext *ctx,
	JSValueConst value,
	not_null<Instance*> instance,
	const char *api);

[[nodiscard]] std::string MenuIconTypings();
[[nodiscard]] const style::icon *MenuIconByName(const QString &name);
[[nodiscard]] std::vector<QString> MenuIconNames();

} // namespace Tele::Scripting
