#pragma once

#include "base/object_ptr.h"
#include "base/unique_qptr.h"

namespace Ui {
class GenericBox;
class RpWidget;
} // namespace Ui

namespace Tele::Scripting {

struct ScriptEditorArgs {
	QString path;
	Fn<void(const QString &text)> toast;
	Fn<void()> saved;
};

struct ScriptEditor {
	base::unique_qptr<Ui::RpWidget> widget;
	Fn<bool()> changed;
	Fn<bool()> save;
};

[[nodiscard]] ScriptEditor MakeScriptEditor(
	not_null<QWidget*> parent,
	ScriptEditorArgs &&args);

[[nodiscard]] QStringList ScriptEditorFiles(
	const QString &root,
	const QString &entry);

void NewScriptBox(
	not_null<Ui::GenericBox*> box,
	Fn<void(const QString &path)> created);

} // namespace Tele::Scripting
