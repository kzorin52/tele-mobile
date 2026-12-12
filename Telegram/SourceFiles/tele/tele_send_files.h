#pragma once

namespace Api {
struct SendAction;
} // namespace Api

class HistoryItem;

namespace Data {
class Thread;
} // namespace Data

namespace Ui {
struct PreparedList;
class SendFilesWay;
} // namespace Ui

namespace Window {
class SessionController;
} // namespace Window

namespace Tele {

[[nodiscard]] Data::Thread *SendThread(
	not_null<Window::SessionController*> controller,
	not_null<HistoryItem*> item);
void ShowSendFilesBox(
	not_null<Window::SessionController*> controller,
	not_null<Data::Thread*> thread,
	Ui::PreparedList &&list,
	Fn<void()> sent = nullptr);

[[nodiscard]] Ui::SendFilesWay DefaultSendFilesWay();
void SendVenue(Api::SendAction action, MTPInputMedia venue);
[[nodiscard]] int PhotoJpegQuality(int quality);

} // namespace Tele
