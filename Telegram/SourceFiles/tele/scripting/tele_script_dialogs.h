#pragma once

#include "tele/scripting/tele_script_engine.h"

class HistoryItem;
class PeerData;

namespace Main {
class Session;
} // namespace Main

namespace Ui {
class RpWidget;
class VerticalLayout;
} // namespace Ui

namespace Window {
class SessionController;
} // namespace Window

namespace Tele::Scripting {

void AddDialogsNatives(JSContext *ctx, JSValueConst natives);
[[nodiscard]] std::string_view DialogsTypings();

struct DialogsDescriptor {
	not_null<Ui::RpWidget*> widget;
	not_null<Window::SessionController*> controller;
	not_null<Ui::VerticalLayout*> list;
	not_null<Ui::RpWidget*> inner;
	bool banners = false;
};
void SetupDialogs(DialogsDescriptor &&descriptor);

void DialogsSearchChanged(
	not_null<QWidget*> widget,
	const QString &query,
	PeerData *inChat);

void InterceptDialogsSearch(
	not_null<Main::Session*> session,
	const QString &query,
	PeerData *inChat,
	std::vector<not_null<HistoryItem*>> items,
	HistoryItem *inject,
	Fn<void(std::vector<not_null<HistoryItem*>>, HistoryItem*)> done);

} // namespace Tele::Scripting
