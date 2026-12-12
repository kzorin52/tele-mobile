#pragma once

#include "data/data_msg_id.h"
#include "tele/scripting/tele_script_engine.h"
#include "ui/widgets/fields/input_field.h"

#include <rpl/never.h>
#include <rpl/producer.h>

#include <string_view>
#include <vector>

class PeerData;

namespace Data {
class Thread;
} // namespace Data

namespace Main {
class Session;
} // namespace Main

namespace Ui {
class RpWidget;
struct PreparedList;
} // namespace Ui

namespace Tele::Scripting {

void AddChatUiNatives(JSContext *ctx, JSValueConst natives);
[[nodiscard]] std::string_view ChatUiTypings();

[[nodiscard]] std::unique_ptr<Ui::RpWidget> MakeChatBanners(
	not_null<QWidget*> parent,
	not_null<PeerData*> peer,
	Fn<void()> relayout);

void ReportSelection(
	not_null<Ui::RpWidget*> source,
	not_null<Main::Session*> session,
	PeerData *peer,
	const std::vector<FullMsgId> &ids);

struct ComposeSurface {
	Fn<PeerData*()> peer;
	Fn<Data::Thread*()> thread;
	Fn<FullMsgId()> replyTo;
	Fn<MsgId()> editing;
	Fn<int()> attached;
	Fn<void(MsgId)> setReply;
	Fn<bool(Ui::PreparedList&&)> attach;
	rpl::producer<> changes = rpl::never<>();
	bool scheduled = false;
};
void TrackComposeSurface(
	not_null<Ui::RpWidget*> owner,
	not_null<Main::Session*> session,
	ComposeSurface surface);
void ComposeSurfaceChanged(not_null<Ui::RpWidget*> owner);
[[nodiscard]] Data::Thread *ComposeThreadOf(not_null<QWidget*> field);

[[nodiscard]] Ui::InputField::MimeDataHook WithPasteInterceptor(
	not_null<Ui::InputField*> field,
	Fn<PeerData*()> peer,
	Ui::InputField::MimeDataHook hook);

} // namespace Tele::Scripting
