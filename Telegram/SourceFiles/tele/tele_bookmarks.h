#pragma once

#include "data/data_msg_id.h"

class HistoryItem;

namespace Api {
struct SendAction;
} // namespace Api

namespace Data {
class Thread;
} // namespace Data

namespace HistoryView {
class CornerButtonsDelegate;
class Element;
} // namespace HistoryView

namespace Main {
class Session;
class SessionShow;
} // namespace Main

namespace Ui {
class ChatStyle;
class PopupMenu;
class RpWidget;
struct ChatPaintContext;
} // namespace Ui

namespace Ui::Menu {
struct MenuCallback;
} // namespace Ui::Menu

namespace Window {
class SessionController;
struct SectionShow;
} // namespace Window

namespace Tele {

struct Bookmark {
	FullMsgId id;
	MsgId topicRootId = 0;
	QString name;
	QString preview;
	TimeId date = 0;
};

void SetupBookmarks(not_null<Main::Session*> session);

[[nodiscard]] std::vector<Bookmark> ThreadBookmarks(
	not_null<Data::Thread*> thread);
[[nodiscard]] rpl::producer<> BookmarksChanges();
void RemoveBookmark(not_null<Main::Session*> session, FullMsgId id);
[[nodiscard]] std::vector<Bookmark> AllBookmarks(
	not_null<Main::Session*> session);
[[nodiscard]] bool AddBookmark(
	not_null<HistoryItem*> item,
	const QString &name);
[[nodiscard]] QString BookmarkTitle(
	not_null<Main::Session*> session,
	const Bookmark &bookmark);
void JumpToBookmark(
	not_null<Window::SessionController*> controller,
	not_null<Data::Thread*> thread,
	FullMsgId id);

void AddBookmarkActions(
	not_null<Ui::PopupMenu*> menu,
	std::shared_ptr<Main::SessionShow> show,
	HistoryItem *item);
void AddBookmarksAction(
	not_null<Window::SessionController*> controller,
	Data::Thread *thread,
	const Ui::Menu::MenuCallback &addAction);

[[nodiscard]] bool BookmarkIconShown(not_null<const HistoryItem*> item);
[[nodiscard]] int BookmarkIconWidth();
int PaintBookmarkIcon(QPainter &p, int right, int top);
void PaintBookmarkServiceIcon(
	QPainter &p,
	const Ui::ChatPaintContext &context,
	not_null<const HistoryView::Element*> view,
	QRect geometry);

void BeforeSendAction(const Api::SendAction &action);
[[nodiscard]] FullMsgId ReturnOriginBeforeJump(not_null<Data::Thread*> thread);
void AddReturnOrigin(
	Window::SectionShow &params,
	Data::Thread *thread);

void SetupCornerBookmarks(
	not_null<Ui::RpWidget*> column,
	not_null<QWidget*> scroll,
	Fn<bool(QEvent*)> scrollViewportEvent,
	not_null<const Ui::ChatStyle*> st,
	not_null<HistoryView::CornerButtonsDelegate*> delegate,
	Fn<void()> updatePositions);
void UpdateCornerBookmarks(not_null<Ui::RpWidget*> column);
[[nodiscard]] QRegion PlaceCornerBookmarks(
	not_null<Ui::RpWidget*> column,
	QRect below,
	float64 belowShown);

} // namespace Tele
