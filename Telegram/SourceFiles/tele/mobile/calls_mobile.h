#pragma once

namespace Calls {
class Call;
class GroupCall;
class Instance;
} // namespace Calls

namespace Ui {
class PopupMenu;
class RpWidget;
} // namespace Ui

namespace style {
struct PopupMenu;
} // namespace style

namespace Tele::Mobile {

void SetupCalls(not_null<Calls::Instance*> calls);
void SetupGroupCallAudio(not_null<Calls::GroupCall*> call);
void CallUpdateSkipped(uint64 callId);
[[nodiscard]] bool RingsInSystem(not_null<Calls::Call*> call);

[[nodiscard]] rpl::producer<bool> CallSpeakerValue();
[[nodiscard]] rpl::producer<QString> CallRouteNameValue();
void ChooseCallRoute(not_null<Ui::RpWidget*> button);
void ShowCallRoutes(
	not_null<Ui::RpWidget*> button,
	const style::PopupMenu &st);

void SwitchCallCamera();
[[nodiscard]] bool CallCameraMirrored();

} // namespace Tele::Mobile
