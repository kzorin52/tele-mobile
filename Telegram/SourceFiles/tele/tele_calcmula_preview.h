#pragma once

struct FullReplyTo;

namespace Main {
class Session;
} // namespace Main

namespace Ui {
class InputField;
} // namespace Ui

namespace SendMenu {
struct Details;
} // namespace SendMenu

namespace Tele {

struct CalcmulaPreviewDescriptor {
	not_null<QWidget*> parent;
	not_null<Ui::InputField*> field;
	not_null<Main::Session*> session;
	rpl::producer<QPoint> bottomLeft;
	Fn<bool()> blocked;
	Fn<FullReplyTo()> replyTo;
	Fn<void()> send;
};

void SetupCalcmulaPreview(CalcmulaPreviewDescriptor &&descriptor);
void CalcmulaMenu(
	not_null<Ui::InputField*> field,
	SendMenu::Details &details);

} // namespace Tele
