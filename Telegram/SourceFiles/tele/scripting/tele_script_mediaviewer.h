#pragma once

#include "tele/scripting/tele_script_engine.h"

class DocumentData;
class HistoryItem;
class PhotoData;

namespace Main {
class Session;
} // namespace Main

namespace Ui::Menu {
struct MenuCallback;
} // namespace Ui::Menu

namespace Tele::Scripting {

void AddMediaViewerNatives(JSContext *ctx, JSValueConst natives);
[[nodiscard]] std::string_view MediaViewerTypings();

void MediaViewerShown(
	Main::Session *session,
	HistoryItem *item,
	PhotoData *photo,
	DocumentData *document);
void MediaViewerHidden();
void AddMediaActions(
	const Ui::Menu::MenuCallback &addAction,
	HistoryItem *item);

} // namespace Tele::Scripting
