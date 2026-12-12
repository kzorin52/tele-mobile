#pragma once

#include "tele/scripting/tele_script_engine.h"

#include <string_view>

class QJsonObject;

namespace InlineBots {
class WebViewInstance;
struct WebViewResultData;
} // namespace InlineBots

namespace Ui::BotWebView {
class Panel;
} // namespace Ui::BotWebView

namespace Tele::Scripting {

void AddMiniAppsNatives(JSContext *ctx, JSValueConst natives);
[[nodiscard]] std::string_view MiniAppsTypings();

void WebAppShown(
	not_null<InlineBots::WebViewInstance*> instance,
	not_null<Ui::BotWebView::Panel*> panel,
	const InlineBots::WebViewResultData &result);
void WebAppEvent(
	not_null<InlineBots::WebViewInstance*> instance,
	const QString &name,
	const QJsonObject &data);
void WebAppClosed(not_null<InlineBots::WebViewInstance*> instance);

} // namespace Tele::Scripting
