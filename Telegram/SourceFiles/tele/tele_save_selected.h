#pragma once

#include "ui/controls/download_bar.h"

class HistoryItem;
class HistoryInner;

namespace HistoryView {
struct SelectedItem;
class ListWidget;
} // namespace HistoryView

namespace Info {
struct SelectedItem;
} // namespace Info

namespace Main {
class Session;
} // namespace Main

namespace Ui {
class PopupMenu;
} // namespace Ui

namespace Window {
class SessionController;
class SessionNavigation;
} // namespace Window

namespace Tele {

[[nodiscard]] bool CanSaveSelected(not_null<HistoryItem*> item);
[[nodiscard]] int CountSaveSelected(
	not_null<Main::Session*> session,
	const std::vector<HistoryView::SelectedItem> &items);

bool AddSaveSelectedActions(
	not_null<Ui::PopupMenu*> menu,
	not_null<Window::SessionController*> controller,
	const std::vector<HistoryView::SelectedItem> &items,
	not_null<HistoryView::ListWidget*> list);
bool AddSaveSelectedActions(
	not_null<Ui::PopupMenu*> menu,
	not_null<Window::SessionController*> controller,
	const std::vector<not_null<HistoryItem*>> &items,
	not_null<HistoryInner*> list);

void ShowSaveSelectedMenu(
	not_null<QWidget*> button,
	not_null<Window::SessionController*> controller,
	const MessageIdsList &ids,
	Fn<void()> done);

[[nodiscard]] bool CanSaveSelectedInfoItems(
	not_null<Main::Session*> session,
	const std::vector<Info::SelectedItem> &items);
void ShowSaveSelectedInfoItemsMenu(
	not_null<QWidget*> button,
	not_null<Window::SessionController*> controller,
	const std::vector<Info::SelectedItem> &items,
	Fn<void()> done);
[[nodiscard]] bool CanSaveSelectedInInfo(
	not_null<Window::SessionNavigation*> navigation,
	const std::vector<Info::SelectedItem> &items);
bool AddSaveSelectedInInfoActions(
	not_null<Ui::PopupMenu*> menu,
	not_null<Window::SessionNavigation*> navigation,
	MessageIdsList ids,
	Fn<void()> done);
void ShowSaveSelectedInInfoMenu(
	not_null<QWidget*> button,
	not_null<Window::SessionNavigation*> navigation,
	const std::vector<Info::SelectedItem> &items,
	Fn<void()> done);

[[nodiscard]] rpl::producer<Ui::DownloadBarContent> WithSaveSelectedBarContent(
	rpl::producer<Ui::DownloadBarContent> upstream);
[[nodiscard]] rpl::producer<Ui::DownloadBarProgress> WithSaveSelectedBarProgress(
	rpl::producer<Ui::DownloadBarProgress> upstream);
[[nodiscard]] bool SaveSelectedBarClicked(
	not_null<Window::SessionController*> controller);

} // namespace Tele
