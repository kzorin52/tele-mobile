#include "tele/tele_deleted_section.h"

#include "data/data_peer_values.h"
#include "data/data_session.h"
#include "history/history.h"
#include "history/history_item.h"
#include "history/history_view_swipe_back_session.h"
#include "history/view/history_view_top_bar_widget.h"
#include "main/main_session.h"
#include "tele/tele_deleted.h"
#include "tele/tele_lowercase.h"
#include "tele/tele_options.h"
#include "tele/tele_translations.h"
#include "ui/boxes/confirm_box.h"
#include "ui/chat/chat_style.h"
#include "ui/widgets/buttons.h"
#include "ui/widgets/elastic_scroll.h"
#include "ui/widgets/menu/menu_add_action_callback.h"
#include "ui/widgets/shadow.h"
#include "ui/ui_utility.h"
#include "window/window_adaptive.h"
#include "window/window_session_controller.h"
#include "styles/style_chat.h"
#include "styles/style_chat_helpers.h"
#include "styles/style_layers.h"
#include "styles/style_menu_icons.h"
#include "styles/style_window.h"

namespace Tele {
namespace {

using namespace HistoryView;

[[nodiscard]] QString CountText(int count) {
	return Lower(Plural(
		u"%1 deleted message"_q,
		u"%1 deleted messages"_q,
		count)).arg(count);
}

void ConfirmClear(
		not_null<Window::SessionController*> controller,
		not_null<History*> history) {
	const auto count = ListedDeletedCount(history);
	if (!count) {
		return;
	}
	const auto weak = base::make_weak(history.get());
	controller->show(Ui::MakeConfirmBox({
		.text = Lower(Plural(
			u"Clear %1 deleted message from this chat? "
			"They were kept only on this device."_q,
			u"Clear %1 deleted messages from this chat? "
			"They were kept only on this device."_q,
			count)).arg(count),
		.confirmed = [=](Fn<void()> &&close) {
			close();
			if (const auto strong = weak.get()) {
				ClearListedDeleted(strong);
			}
		},
		.confirmText = Lower(u"Clear"_q),
		.confirmStyle = &st::attentionBoxButton,
	}));
}

class DeletedWidget final
	: public Window::SectionWidget
	, private HistoryView::WindowListDelegate {
public:
	DeletedWidget(
		QWidget *parent,
		not_null<Window::SessionController*> controller,
		not_null<History*> history);

	Dialogs::RowDescriptor activeChat() const override;

	bool hasTopBarShadow() const override {
		return true;
	}

	QPixmap grabForShowAnimation(
		const Window::SectionSlideParams &params) override;

	bool showInternal(
		not_null<Window::SectionMemento*> memento,
		const Window::SectionShow &params) override;
	std::shared_ptr<Window::SectionMemento> createMemento() override;

	void setInternalState(
		const QRect &geometry,
		not_null<DeletedMemento*> memento);

	bool floatPlayerHandleWheelEvent(QEvent *e) override;
	QRect floatPlayerAvailableRect() override;

	Context listContext() override;
	bool listScrollTo(int top, bool syntetic = true) override;
	void listCancelRequest() override;
	void listDeleteRequest() override;
	void listTryProcessKeyInput(not_null<QKeyEvent*> e) override;
	rpl::producer<Data::MessagesSlice> listSource(
		Data::MessagePosition aroundId,
		int limitBefore,
		int limitAfter) override;
	bool listAllowsMultiSelect() override;
	bool listIsItemGoodForSelection(not_null<HistoryItem*> item) override;
	bool listIsLessInOrder(
		not_null<HistoryItem*> first,
		not_null<HistoryItem*> second) override;
	void listSelectionChanged(SelectedItems &&items) override;
	void listMarkReadTill(not_null<HistoryItem*> item) override;
	void listMarkContentsRead(
		const base::flat_set<not_null<HistoryItem*>> &items) override;
	MessagesBarData listMessagesBar(
		const std::vector<not_null<Element*>> &elements,
		bool markLastAsRead) override;
	void listContentRefreshed() override;
	void listUpdateDateLink(
		ClickHandlerPtr &link,
		not_null<Element*> view) override;
	bool listElementHideReply(not_null<const Element*> view) override;
	bool listElementShownUnread(not_null<const Element*> view) override;
	bool listIsGoodForAroundPosition(
		not_null<const Element*> view) override;
	void listSendBotCommand(
		const QString &command,
		const FullMsgId &context) override;
	void listSearch(
		const QString &query,
		const FullMsgId &context) override;
	void listHandleViaClick(not_null<UserData*> bot) override;
	not_null<Ui::ChatTheme*> listChatTheme() override;
	CopyRestrictionType listCopyRestrictionType(HistoryItem *item) override;
	CopyRestrictionType listCopyMediaRestrictionType(
		not_null<HistoryItem*> item) override;
	CopyRestrictionType listSelectRestrictionType() override;
	auto listAllowedReactionsValue()
		-> rpl::producer<Data::AllowedReactions> override;
	void listShowPremiumToast(not_null<DocumentData*> document) override;
	void listOpenPhoto(
		not_null<PhotoData*> photo,
		FullMsgId context) override;
	void listOpenDocument(
		not_null<DocumentData*> document,
		FullMsgId context,
		bool showInMediaView) override;
	void listPaintEmpty(
		QPainter &p,
		const Ui::ChatPaintContext &context) override;
	QString listElementAuthorRank(not_null<const Element*> view) override;
	bool listElementHideTopicButton(not_null<const Element*> view) override;
	History *listTranslateHistory() override;
	void listAddTranslatedItems(
		not_null<TranslateTracker*> tracker) override;
	Ui::ElasticScroll *listScrollArea() const override;
	bool listThanosEffectEnabled() const override;

private:
	void resizeEvent(QResizeEvent *e) override;
	void paintEvent(QPaintEvent *e) override;

	void showAnimatedHook(
		const Window::SectionSlideParams &params) override;
	void showFinishedHook() override;
	void doSetInnerFocus() override;
	void checkActivation() override;

	void onScroll();
	void updateInnerVisibleArea();
	void updateControlsGeometry();
	void updateAdaptiveLayout();
	void saveState(not_null<DeletedMemento*> memento);
	void restoreState(not_null<DeletedMemento*> memento);

	void setupSearch();
	void cancelSearch();
	void scheduleRefresh();
	void refresh();
	void setMessagesCount(int count);
	[[nodiscard]] Data::MessagesSlice buildSlice(
		Data::MessagePosition aroundId) const;

	void confirmDeleteSelected();
	void clearSelected();
	void recountChatWidth();

	const not_null<History*> _history;
	std::shared_ptr<Ui::ChatTheme> _theme;
	QPointer<ListWidget> _inner;
	object_ptr<TopBarWidget> _topBar;
	object_ptr<Ui::PlainShadow> _topBarShadow;

	bool _skipScrollEvent = false;
	std::unique_ptr<Ui::ElasticScroll> _scroll;
	std::unique_ptr<Ui::FlatButton> _clearButton;

	rpl::event_stream<> _refreshes;
	QString _query;
	int _messagesCount = -1;
	bool _refreshScheduled = false;

};

DeletedWidget::DeletedWidget(
	QWidget *parent,
	not_null<Window::SessionController*> controller,
	not_null<History*> history)
: Window::SectionWidget(parent, controller, history->peer)
, HistoryView::WindowListDelegate(controller)
, _history(history)
, _topBar(this, controller)
, _topBarShadow(this)
, _scroll(std::make_unique<Ui::ElasticScroll>(
	this,
	controller->chatStyle()->value(lifetime(), st::historyScroll)))
, _clearButton(std::make_unique<Ui::FlatButton>(
	this,
	LowerOnly(Translate(u"Clear all"_q).toUpper()),
	st::historyComposeButton)) {
	controller->chatStyle()->paletteChanged(
	) | rpl::on_next([=] {
		_scroll->updateBars();
	}, _scroll->lifetime());

	Window::ChatThemeValueFromPeer(
		controller,
		history->peer
	) | rpl::on_next([=](std::shared_ptr<Ui::ChatTheme> &&theme) {
		_theme = std::move(theme);
		controller->setChatStyleTheme(_theme);
	}, lifetime());

	_topBar->setActiveChat(
		TopBarWidget::ActiveChat{
			.key = _history,
			.section = Dialogs::EntryState::Section::Pinned,
		},
		nullptr);

	_topBar->move(0, 0);
	_topBar->resizeToWidth(width());
	_topBar->show();

	_topBar->deleteSelectionRequest(
	) | rpl::on_next([=] {
		confirmDeleteSelected();
	}, _topBar->lifetime());
	_topBar->clearSelectionRequest(
	) | rpl::on_next([=] {
		clearSelected();
	}, _topBar->lifetime());
	setupSearch();

	_topBarShadow->raise();
	controller->adaptive().value(
	) | rpl::on_next([=] {
		updateAdaptiveLayout();
	}, lifetime());

	_scroll->setHandleTouch(false);
	_inner = _scroll->setOwnedWidget(object_ptr<ListWidget>(
		this,
		&controller->session(),
		static_cast<ListDelegate*>(this)));
	_inner->lower();
	_scroll->move(0, _topBar->height());
	_scroll->show();
	_scroll->setOverscrollBg(QColor(0, 0, 0, 0));
	_scroll->setOverscrollEdges([=] {
		return _inner->loadedAtTopKnown() && _inner->loadedAtTop();
	}, [=] {
		return _inner->loadedAtBottomKnown() && _inner->loadedAtBottom();
	});
	_scroll->scrolls(
	) | rpl::on_next([=] {
		onScroll();
	}, lifetime());

	_inner->scrollKeyEvents(
	) | rpl::on_next([=](not_null<QKeyEvent*> e) {
		_scroll->keyPressEvent(e);
	}, lifetime());

	_clearButton->setClickedCallback([=] {
		ConfirmClear(controller, _history);
	});

	KeptDeletedChanges(
		_history
	) | rpl::on_next([=] {
		scheduleRefresh();
	}, lifetime());
	if (const auto count = ListedDeletedCount(_history)) {
		setMessagesCount(count);
	} else {
		scheduleRefresh();
	}

	Window::SetupSwipeBackSection(this, _scroll.get(), _inner);
}

void DeletedWidget::setupSearch() {
	_topBar->searchRequest(
	) | rpl::on_next([=] {
		_topBar->toggleSearch(true, anim::type::normal);
	}, _topBar->lifetime());
	_topBar->searchCancelled(
	) | rpl::on_next([=] {
		cancelSearch();
	}, _topBar->lifetime());
	_topBar->searchQuery(
	) | rpl::on_next([=](const QString &query) {
		const auto now = query.trimmed();
		if (_query != now) {
			_query = now;
			_refreshes.fire({});
		}
	}, _topBar->lifetime());
}

void DeletedWidget::cancelSearch() {
	_topBar->searchClear();
	_topBar->toggleSearch(false, anim::type::normal);
	doSetInnerFocus();
}

void DeletedWidget::scheduleRefresh() {
	if (_refreshScheduled) {
		return;
	}
	_refreshScheduled = true;
	crl::on_main(this, [=] {
		_refreshScheduled = false;
		refresh();
	});
}

void DeletedWidget::refresh() {
	const auto count = ListedDeletedCount(_history);
	if (!count) {
		controller()->showBackFromStack();
		return;
	}
	setMessagesCount(count);
	_refreshes.fire({});
}

void DeletedWidget::setMessagesCount(int count) {
	if (_messagesCount == count) {
		return;
	}
	_messagesCount = count;
	_topBar->setCustomTitle(CountText(count));
}

Data::MessagesSlice DeletedWidget::buildSlice(
		Data::MessagePosition aroundId) const {
	auto items = ListedDeletedItems(_history);
	if (!_query.isEmpty()) {
		const auto skip = [&](not_null<HistoryItem*> item) {
			return !item->originalText().text.contains(
				_query,
				Qt::CaseInsensitive);
		};
		items.erase(ranges::remove_if(items, skip), end(items));
	}
	auto result = Data::MessagesSlice();
	const auto size = int(items.size());
	result.fullCount = size;
	result.skippedBefore = result.skippedAfter = 0;
	if (!size) {
		return result;
	}
	const auto around = (aroundId.fullId.msg > 0)
		? aroundId.fullId.msg
		: (ServerMaxMsgId - 1);
	const auto i = ranges::find_if(items, [&](not_null<HistoryItem*> item) {
		return item->id >= around;
	});
	result.nearestToAround = ((i != end(items)) ? *i : items.back())->fullId();
	result.ids.reserve(size);
	for (const auto &item : items) {
		result.ids.push_back(item->fullId());
	}
	return result;
}

void DeletedWidget::updateAdaptiveLayout() {
	_topBarShadow->moveToLeft(
		controller()->adaptive().isOneColumn() ? 0 : st::lineWidth,
		_topBar->height());
}

Dialogs::RowDescriptor DeletedWidget::activeChat() const {
	return {
		_history,
		FullMsgId(_history->peer->id, ShowAtUnreadMsgId)
	};
}

QPixmap DeletedWidget::grabForShowAnimation(
		const Window::SectionSlideParams &params) {
	_topBar->updateControlsVisibility();
	if (params.withTopBarShadow) _topBarShadow->hide();
	auto result = Ui::GrabWidget(this);
	if (params.withTopBarShadow) _topBarShadow->show();
	return result;
}

void DeletedWidget::checkActivation() {
	_inner->checkActivation();
}

void DeletedWidget::doSetInnerFocus() {
	if (!_topBar->searchSetFocus()) {
		_inner->setFocus();
	}
}

bool DeletedWidget::showInternal(
		not_null<Window::SectionMemento*> memento,
		const Window::SectionShow &params) {
	if (const auto deleted = dynamic_cast<DeletedMemento*>(memento.get())) {
		if (deleted->history() == _history) {
			restoreState(deleted);
			return true;
		}
	}
	return false;
}

void DeletedWidget::setInternalState(
		const QRect &geometry,
		not_null<DeletedMemento*> memento) {
	setGeometry(geometry);
	Ui::SendPendingMoveResizeEvents(this);
	restoreState(memento);
}

std::shared_ptr<Window::SectionMemento> DeletedWidget::createMemento() {
	auto result = std::make_shared<DeletedMemento>(_history);
	saveState(result.get());
	return result;
}

void DeletedWidget::saveState(not_null<DeletedMemento*> memento) {
	_inner->saveState(memento->list());
}

void DeletedWidget::restoreState(not_null<DeletedMemento*> memento) {
	_inner->restoreState(memento->list());
}

void DeletedWidget::resizeEvent(QResizeEvent *e) {
	if (!width() || !height()) {
		return;
	}
	recountChatWidth();
	updateControlsGeometry();
}

void DeletedWidget::recountChatWidth() {
	auto layout = (width() < st::adaptiveChatWideWidth)
		? Window::Adaptive::ChatLayout::Normal
		: Window::Adaptive::ChatLayout::Wide;
	controller()->adaptive().setChatLayout(layout);
}

void DeletedWidget::updateControlsGeometry() {
	const auto contentWidth = width();

	const auto newScrollTop = _scroll->isHidden()
		? std::nullopt
		: base::make_optional(_scroll->scrollTop() + takeTopDelta());
	_topBar->resizeToWidth(contentWidth);
	_topBarShadow->resize(contentWidth, st::lineWidth);

	const auto bottom = height() - _clearButton->height();
	_clearButton->resizeToWidth(contentWidth);
	_clearButton->move(0, bottom);
	const auto top = _topBar->height();
	const auto scrollSize = QSize(contentWidth, bottom - top);
	if (_scroll->size() != scrollSize) {
		_skipScrollEvent = true;
		_scroll->resize(scrollSize);
		_inner->resizeToWidth(scrollSize.width(), _scroll->height());
		_skipScrollEvent = false;
	}
	_scroll->move(0, top);
	if (!_scroll->isHidden()) {
		if (newScrollTop) {
			_scroll->scrollToY(*newScrollTop);
		}
		updateInnerVisibleArea();
	}
}

void DeletedWidget::paintEvent(QPaintEvent *e) {
	if (animatingShow()) {
		SectionWidget::paintEvent(e);
		return;
	} else if (controller()->contentOverlapped(this, e)) {
		return;
	}

	const auto aboveHeight = _topBar->height();
	const auto bg = e->rect().intersected(
		QRect(0, aboveHeight, width(), height() - aboveHeight));
	SectionWidget::PaintBackground(controller(), _theme.get(), this, bg);
}

void DeletedWidget::onScroll() {
	if (_skipScrollEvent) {
		return;
	}
	updateInnerVisibleArea();
}

void DeletedWidget::updateInnerVisibleArea() {
	const auto scrollTop = _scroll->scrollTop();
	_inner->setVisibleTopBottom(scrollTop, scrollTop + _scroll->height());
}

void DeletedWidget::showAnimatedHook(
		const Window::SectionSlideParams &params) {
	_topBar->setAnimatingMode(true);
	if (params.withTopBarShadow) {
		_topBarShadow->show();
	}
}

void DeletedWidget::showFinishedHook() {
	_topBar->setAnimatingMode(false);
	_inner->showFinished();
}

bool DeletedWidget::floatPlayerHandleWheelEvent(QEvent *e) {
	return _scroll->viewportEvent(e);
}

QRect DeletedWidget::floatPlayerAvailableRect() {
	return mapToGlobal(_scroll->geometry());
}

Context DeletedWidget::listContext() {
	return Context::Pinned;
}

bool DeletedWidget::listScrollTo(int top, bool syntetic) {
	top = std::clamp(top, 0, _scroll->scrollTopMax());
	if (_scroll->scrollTop() == top) {
		updateInnerVisibleArea();
		return false;
	}
	_scroll->scrollToY(top);
	return true;
}

void DeletedWidget::listCancelRequest() {
	if (_inner && !_inner->getSelectedIds().empty()) {
		clearSelected();
		return;
	} else if (_topBar->searchMode()) {
		cancelSearch();
		return;
	}
	controller()->showBackFromStack();
}

void DeletedWidget::listDeleteRequest() {
	confirmDeleteSelected();
}

void DeletedWidget::listTryProcessKeyInput(not_null<QKeyEvent*> e) {
}

rpl::producer<Data::MessagesSlice> DeletedWidget::listSource(
		Data::MessagePosition aroundId,
		int limitBefore,
		int limitAfter) {
	return rpl::single(
		rpl::empty
	) | rpl::then(
		_refreshes.events()
	) | rpl::map([=] {
		return buildSlice(aroundId);
	});
}

bool DeletedWidget::listAllowsMultiSelect() {
	return true;
}

bool DeletedWidget::listIsItemGoodForSelection(
		not_null<HistoryItem*> item) {
	return item->canBeSelected();
}

bool DeletedWidget::listIsLessInOrder(
		not_null<HistoryItem*> first,
		not_null<HistoryItem*> second) {
	return first->id < second->id;
}

void DeletedWidget::listSelectionChanged(SelectedItems &&items) {
	auto state = TopBarWidget::SelectedState();
	state.count = items.size();
	for (const auto &item : items) {
		if (item.canDelete) {
			++state.canDeleteCount;
		}
	}
	_topBar->showSelected(state);
}

void DeletedWidget::listMarkReadTill(not_null<HistoryItem*> item) {
}

void DeletedWidget::listMarkContentsRead(
	const base::flat_set<not_null<HistoryItem*>> &items) {
}

MessagesBarData DeletedWidget::listMessagesBar(
		const std::vector<not_null<Element*>> &elements,
		bool markLastAsRead) {
	return {};
}

void DeletedWidget::listContentRefreshed() {
}

void DeletedWidget::listUpdateDateLink(
	ClickHandlerPtr &link,
	not_null<Element*> view) {
}

bool DeletedWidget::listElementHideReply(not_null<const Element*> view) {
	return false;
}

bool DeletedWidget::listElementShownUnread(not_null<const Element*> view) {
	return false;
}

bool DeletedWidget::listIsGoodForAroundPosition(
		not_null<const Element*> view) {
	return true;
}

void DeletedWidget::listSendBotCommand(
	const QString &command,
	const FullMsgId &context) {
}

void DeletedWidget::listSearch(
		const QString &query,
		const FullMsgId &context) {
	const auto inChat = _history->peer->isUser()
		? Dialogs::Key()
		: Dialogs::Key(_history);
	controller()->searchMessages(query, inChat);
}

void DeletedWidget::listHandleViaClick(not_null<UserData*> bot) {
}

not_null<Ui::ChatTheme*> DeletedWidget::listChatTheme() {
	return _theme.get();
}

CopyRestrictionType DeletedWidget::listCopyRestrictionType(
		HistoryItem *item) {
	return CopyRestrictionTypeFor(_history->peer, item);
}

CopyRestrictionType DeletedWidget::listCopyMediaRestrictionType(
		not_null<HistoryItem*> item) {
	return CopyMediaRestrictionTypeFor(_history->peer, item);
}

CopyRestrictionType DeletedWidget::listSelectRestrictionType() {
	return SelectRestrictionTypeFor(_history->peer);
}

auto DeletedWidget::listAllowedReactionsValue()
-> rpl::producer<Data::AllowedReactions> {
	return Data::PeerAllowedReactionsValue(_history->peer);
}

void DeletedWidget::listShowPremiumToast(not_null<DocumentData*> document) {
}

void DeletedWidget::listOpenPhoto(
		not_null<PhotoData*> photo,
		FullMsgId context) {
	controller()->openPhoto(photo, { .id = context });
}

void DeletedWidget::listOpenDocument(
		not_null<DocumentData*> document,
		FullMsgId context,
		bool showInMediaView) {
	controller()->openDocument(document, showInMediaView, { .id = context });
}

void DeletedWidget::listPaintEmpty(
	QPainter &p,
	const Ui::ChatPaintContext &context) {
}

QString DeletedWidget::listElementAuthorRank(not_null<const Element*> view) {
	return {};
}

bool DeletedWidget::listElementHideTopicButton(
		not_null<const Element*> view) {
	return true;
}

History *DeletedWidget::listTranslateHistory() {
	return nullptr;
}

void DeletedWidget::listAddTranslatedItems(
	not_null<TranslateTracker*> tracker) {
}

Ui::ElasticScroll *DeletedWidget::listScrollArea() const {
	return _scroll.get();
}

bool DeletedWidget::listThanosEffectEnabled() const {
	return false;
}

void DeletedWidget::confirmDeleteSelected() {
	ConfirmDeleteSelectedItems(_inner);
}

void DeletedWidget::clearSelected() {
	_inner->cancelSelection();
}

} // namespace

DeletedMemento::DeletedMemento(not_null<History*> history)
: _history(history) {
}

object_ptr<Window::SectionWidget> DeletedMemento::createWidget(
		QWidget *parent,
		not_null<Window::SessionController*> controller,
		Window::Column column,
		const QRect &geometry) {
	if (column == Window::Column::Third) {
		return nullptr;
	}
	auto result = object_ptr<DeletedWidget>(parent, controller, _history);
	result->setInternalState(geometry, this);
	return result;
}

void AddDeletedActions(
		not_null<Window::SessionController*> controller,
		Data::Thread *thread,
		const Ui::Menu::MenuCallback &addAction) {
	const auto history = thread ? thread->asHistory() : nullptr;
	if (!history || !KeepDeletedMessages()) {
		return;
	}
	const auto count = ListedDeletedCount(history);
	if (!count) {
		return;
	}
	addAction(Lower(u"Deleted messages (%1)"_q).arg(count), [=] {
		controller->showSection(std::make_shared<DeletedMemento>(history));
	}, &st::menuIconDelete);
}

} // namespace Tele
