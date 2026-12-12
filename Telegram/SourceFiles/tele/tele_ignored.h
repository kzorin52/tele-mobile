#pragma once

#include "base/unique_qptr.h"

class HistoryItem;
class PeerData;

namespace Data {
class Thread;
} // namespace Data

namespace Dialogs {
class Entry;
} // namespace Dialogs

namespace Main {
class Session;
} // namespace Main

namespace HistoryView {
class Element;
} // namespace HistoryView

namespace Ui {
class PopupMenu;
} // namespace Ui

namespace Ui::Menu {
struct MenuCallback;
} // namespace Ui::Menu

namespace Tele {

[[nodiscard]] bool IsIgnored(not_null<PeerData*> peer);
void SetIgnored(not_null<PeerData*> peer, bool ignored);
void SetIgnoredUsers(
	not_null<Main::Session*> session,
	const std::vector<not_null<PeerData*>> &peers);
[[nodiscard]] rpl::producer<> IgnoredChanges();
[[nodiscard]] std::vector<UserId> IgnoredUsers(
	not_null<Main::Session*> session);
[[nodiscard]] rpl::producer<int> IgnoredCountValue(
	not_null<Main::Session*> session);

void RegisterView(not_null<HistoryView::Element*> view);
void UnregisterView(not_null<HistoryView::Element*> view);
void EnumerateViews(Fn<void(not_null<HistoryView::Element*>)> callback);
[[nodiscard]] bool IgnoredHidden(not_null<const HistoryView::Element*> view);
[[nodiscard]] bool IgnoredItem(const HistoryItem *item);
[[nodiscard]] bool MutedIgnored(not_null<const HistoryItem*> item);
[[nodiscard]] HistoryItem *ShownChatListMessage(
	not_null<Dialogs::Entry*> entry,
	HistoryItem *item);
[[nodiscard]] MsgId FirstShownUnread(
	not_null<Data::Thread*> thread,
	const base::flat_set<MsgId> &ids);

class IgnoredFade final {
public:
	IgnoredFade(QPainter &p, not_null<const HistoryView::Element*> view);
	IgnoredFade(const IgnoredFade &) = delete;
	IgnoredFade &operator=(const IgnoredFade &) = delete;
	~IgnoredFade();

private:
	QPainter *_painter = nullptr;
	float64 _opacity = 1.;

};

void AddIgnoreAction(
	not_null<PeerData*> peer,
	const Ui::Menu::MenuCallback &addAction);
[[nodiscard]] base::unique_qptr<Ui::PopupMenu> IgnoreMenu(
	not_null<QWidget*> parent,
	not_null<PeerData*> peer);
[[nodiscard]] QString NormalizeIgnoredUsers(const QString &value);

} // namespace Tele
