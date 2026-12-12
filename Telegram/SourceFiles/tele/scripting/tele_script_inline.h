#pragma once

#include "data/data_msg_id.h"
#include "tele/scripting/tele_script_engine.h"

#include <rpl/producer.h>

#include <memory>
#include <string_view>

class PeerData;
struct InlineBotQuery;

namespace Api {
struct SendOptions;
} // namespace Api

namespace InlineBots {
class Result;
} // namespace InlineBots

namespace SendMenu {
struct Details;
} // namespace SendMenu

namespace Ui {
class InputField;
} // namespace Ui

namespace Window {
class SessionController;
} // namespace Window

namespace Tele::Scripting {

void AddInlineNatives(JSContext *ctx, JSValueConst natives);
[[nodiscard]] std::string_view InlineTypings();

struct InlineAccess;

struct InlineScriptsDescriptor {
	not_null<QWidget*> parent;
	not_null<Ui::InputField*> field;
	Window::SessionController *controller = nullptr;
	Fn<PeerData*()> peer;
	Fn<FullReplyTo()> replyTo;
	Fn<SendMenu::Details()> sendMenuDetails;
	rpl::producer<int> bottom;
	Fn<void(bool)> loading;
	Fn<void()> placeholder;
	Fn<void()> sent;
};
void SetupInlineScripts(InlineScriptsDescriptor &&descriptor);

[[nodiscard]] InlineBotQuery InlineScriptQuery(
	not_null<Ui::InputField*> field,
	InlineBotQuery query);

[[nodiscard]] bool IsInlineScriptPanel(not_null<const QWidget*> inner);
[[nodiscard]] bool ChooseInlineScriptResult(
	not_null<const QWidget*> inner,
	const std::shared_ptr<InlineBots::Result> &result,
	const Api::SendOptions &options);
[[nodiscard]] QString InlineEmptyText(
	not_null<const QWidget*> inner,
	const QString &fallback);

} // namespace Tele::Scripting
