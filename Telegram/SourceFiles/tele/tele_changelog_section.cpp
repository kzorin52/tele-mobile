#include "tele/tele_changelog_section.h"

#include "data/data_peer_values.h"
#include "data/data_session.h"
#include "data/data_histories.h"
#include "history/history.h"
#include "history/history_item.h"
#include "history/history_view_swipe_back_session.h"
#include "history/view/history_view_top_bar_widget.h"
#include "main/main_session.h"
#include "ui/chat/chat_style.h"
#include "ui/widgets/elastic_scroll.h"
#include "ui/widgets/shadow.h"
#include "ui/ui_utility.h"
#include "window/window_adaptive.h"
#include "window/window_session_controller.h"
#include "styles/style_chat.h"
#include "styles/style_window.h"

namespace Tele {
namespace {

using namespace HistoryView;

class ChangelogWidget final
	: public Window::SectionWidget
	, private HistoryView::WindowListDelegate {
public:
	ChangelogWidget(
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
		not_null<ChangelogMemento*> memento);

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
	void saveState(not_null<ChangelogMemento*> memento);
	void restoreState(not_null<ChangelogMemento*> memento);

	void setupSearch();
	void cancelSearch();
	void scheduleRefresh();
	void markRead();
	[[nodiscard]] std::vector<not_null<HistoryItem*>> items() const;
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

	rpl::event_stream<> _refreshes;
	QString _query;
	bool _refreshScheduled = false;

};

ChangelogWidget::ChangelogWidget(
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
	controller->chatStyle()->value(lifetime(), st::historyScroll))) {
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
			.section = Dialogs::EntryState::Section::History,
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

	const auto owner = &_history->owner();
	owner->newItemAdded(
	) | rpl::filter([=](not_null<HistoryItem*> item) {
		return (item->history() == _history);
	}) | rpl::on_next([=] {
		scheduleRefresh();
		markRead();
	}, lifetime());
	owner->itemRemoved(
	) | rpl::filter([=](not_null<const HistoryItem*> item) {
		return (item->history() == _history);
	}) | rpl::on_next([=] {
		scheduleRefresh();
	}, lifetime());
	owner->historyCleared(
	) | rpl::filter([=](not_null<const History*> history) {
		return (history == _history);
	}) | rpl::on_next([=] {
		scheduleRefresh();
	}, lifetime());

	Window::SetupSwipeBackSection(this, _scroll.get(), _inner);

	crl::on_main(this, [=] {
		markRead();
	});
}

void ChangelogWidget::setupSearch() {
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

void ChangelogWidget::cancelSearch() {
	_topBar->searchClear();
	_topBar->toggleSearch(false, anim::type::normal);
	doSetInnerFocus();
}

void ChangelogWidget::scheduleRefresh() {
	if (_refreshScheduled) {
		return;
	}
	_refreshScheduled = true;
	crl::on_main(this, [=] {
		_refreshScheduled = false;
		if (items().empty()) {
			controller()->showBackFromStack();
			return;
		}
		_refreshes.fire({});
	});
}

void ChangelogWidget::markRead() {
	if (_history->unreadCount() > 0) {
		_history->owner().histories().readInbox(_history);
	}
}

std::vector<not_null<HistoryItem*>> ChangelogWidget::items() const {
	auto result = std::vector<not_null<HistoryItem*>>();
	for (const auto &item : _history->clientSideMessages()) {
		if (item->isHistoryEntry()) {
			result.push_back(item);
		}
	}
	ranges::sort(result, [](
			not_null<HistoryItem*> a,
			not_null<HistoryItem*> b) {
		return a->id < b->id;
	});
	return result;
}

Data::MessagesSlice ChangelogWidget::buildSlice(
		Data::MessagePosition aroundId) const {
	auto items = this->items();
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
	const auto i = ranges::find(
		items,
		aroundId.fullId,
		&HistoryItem::fullId);
	result.nearestToAround = ((i != end(items)) ? *i : items.front())
		->fullId();
	result.ids.reserve(size);
	for (const auto &item : items) {
		result.ids.push_back(item->fullId());
	}
	return result;
}

void ChangelogWidget::updateAdaptiveLayout() {
	_topBarShadow->moveToLeft(
		controller()->adaptive().isOneColumn() ? 0 : st::lineWidth,
		_topBar->height());
}

Dialogs::RowDescriptor ChangelogWidget::activeChat() const {
	return {
		_history,
		FullMsgId(_history->peer->id, ShowAtUnreadMsgId)
	};
}

QPixmap ChangelogWidget::grabForShowAnimation(
		const Window::SectionSlideParams &params) {
	_topBar->updateControlsVisibility();
	if (params.withTopBarShadow) _topBarShadow->hide();
	auto result = Ui::GrabWidget(this);
	if (params.withTopBarShadow) _topBarShadow->show();
	return result;
}

void ChangelogWidget::checkActivation() {
	_inner->checkActivation();
	markRead();
}

void ChangelogWidget::doSetInnerFocus() {
	if (!_topBar->searchSetFocus()) {
		_inner->setFocus();
	}
}

bool ChangelogWidget::showInternal(
		not_null<Window::SectionMemento*> memento,
		const Window::SectionShow &params) {
	if (const auto changelog = dynamic_cast<ChangelogMemento*>(
			memento.get())) {
		if (changelog->history() == _history) {
			restoreState(changelog);
			return true;
		}
	}
	return false;
}

void ChangelogWidget::setInternalState(
		const QRect &geometry,
		not_null<ChangelogMemento*> memento) {
	setGeometry(geometry);
	Ui::SendPendingMoveResizeEvents(this);
	restoreState(memento);
}

std::shared_ptr<Window::SectionMemento> ChangelogWidget::createMemento() {
	auto result = std::make_shared<ChangelogMemento>(_history);
	saveState(result.get());
	return result;
}

void ChangelogWidget::saveState(not_null<ChangelogMemento*> memento) {
	_inner->saveState(memento->list());
}

void ChangelogWidget::restoreState(not_null<ChangelogMemento*> memento) {
	_inner->restoreState(memento->list());
}

void ChangelogWidget::resizeEvent(QResizeEvent *e) {
	if (!width() || !height()) {
		return;
	}
	recountChatWidth();
	updateControlsGeometry();
}

void ChangelogWidget::recountChatWidth() {
	auto layout = (width() < st::adaptiveChatWideWidth)
		? Window::Adaptive::ChatLayout::Normal
		: Window::Adaptive::ChatLayout::Wide;
	controller()->adaptive().setChatLayout(layout);
}

void ChangelogWidget::updateControlsGeometry() {
	const auto contentWidth = width();

	const auto newScrollTop = _scroll->isHidden()
		? std::nullopt
		: base::make_optional(_scroll->scrollTop() + takeTopDelta());
	_topBar->resizeToWidth(contentWidth);
	_topBarShadow->resize(contentWidth, st::lineWidth);

	const auto top = _topBar->height();
	const auto scrollSize = QSize(contentWidth, height() - top);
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

void ChangelogWidget::paintEvent(QPaintEvent *e) {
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

void ChangelogWidget::onScroll() {
	if (_skipScrollEvent) {
		return;
	}
	updateInnerVisibleArea();
}

void ChangelogWidget::updateInnerVisibleArea() {
	const auto scrollTop = _scroll->scrollTop();
	_inner->setVisibleTopBottom(scrollTop, scrollTop + _scroll->height());
}

void ChangelogWidget::showAnimatedHook(
		const Window::SectionSlideParams &params) {
	_topBar->setAnimatingMode(true);
	if (params.withTopBarShadow) {
		_topBarShadow->show();
	}
}

void ChangelogWidget::showFinishedHook() {
	_topBar->setAnimatingMode(false);
	_inner->showFinished();
	markRead();
}

bool ChangelogWidget::floatPlayerHandleWheelEvent(QEvent *e) {
	return _scroll->viewportEvent(e);
}

QRect ChangelogWidget::floatPlayerAvailableRect() {
	return mapToGlobal(_scroll->geometry());
}

Context ChangelogWidget::listContext() {
	return Context::ChatPreview;
}

bool ChangelogWidget::listScrollTo(int top, bool syntetic) {
	top = std::clamp(top, 0, _scroll->scrollTopMax());
	if (_scroll->scrollTop() == top) {
		updateInnerVisibleArea();
		return false;
	}
	_scroll->scrollToY(top);
	return true;
}

void ChangelogWidget::listCancelRequest() {
	if (_inner && !_inner->getSelectedIds().empty()) {
		clearSelected();
		return;
	} else if (_topBar->searchMode()) {
		cancelSearch();
		return;
	}
	controller()->showBackFromStack();
}

void ChangelogWidget::listDeleteRequest() {
	confirmDeleteSelected();
}

void ChangelogWidget::listTryProcessKeyInput(not_null<QKeyEvent*> e) {
}

rpl::producer<Data::MessagesSlice> ChangelogWidget::listSource(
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

bool ChangelogWidget::listAllowsMultiSelect() {
	return true;
}

bool ChangelogWidget::listIsItemGoodForSelection(
		not_null<HistoryItem*> item) {
	return !item->isService();
}

bool ChangelogWidget::listIsLessInOrder(
		not_null<HistoryItem*> first,
		not_null<HistoryItem*> second) {
	return first->id < second->id;
}

void ChangelogWidget::listSelectionChanged(SelectedItems &&items) {
	auto state = TopBarWidget::SelectedState();
	state.count = items.size();
	for (const auto &item : items) {
		if (item.canDelete) {
			++state.canDeleteCount;
		}
	}
	_topBar->showSelected(state);
}

void ChangelogWidget::listMarkReadTill(not_null<HistoryItem*> item) {
	markRead();
}

void ChangelogWidget::listMarkContentsRead(
	const base::flat_set<not_null<HistoryItem*>> &items) {
}

MessagesBarData ChangelogWidget::listMessagesBar(
		const std::vector<not_null<Element*>> &elements,
		bool markLastAsRead) {
	return {};
}

void ChangelogWidget::listContentRefreshed() {
}

void ChangelogWidget::listUpdateDateLink(
	ClickHandlerPtr &link,
	not_null<Element*> view) {
}

bool ChangelogWidget::listElementHideReply(not_null<const Element*> view) {
	return false;
}

bool ChangelogWidget::listElementShownUnread(not_null<const Element*> view) {
	return false;
}

bool ChangelogWidget::listIsGoodForAroundPosition(
		not_null<const Element*> view) {
	return true;
}

void ChangelogWidget::listSendBotCommand(
	const QString &command,
	const FullMsgId &context) {
}

void ChangelogWidget::listSearch(
		const QString &query,
		const FullMsgId &context) {
	controller()->searchMessages(query, Dialogs::Key());
}

void ChangelogWidget::listHandleViaClick(not_null<UserData*> bot) {
}

not_null<Ui::ChatTheme*> ChangelogWidget::listChatTheme() {
	return _theme.get();
}

CopyRestrictionType ChangelogWidget::listCopyRestrictionType(
		HistoryItem *item) {
	return CopyRestrictionType::None;
}

CopyRestrictionType ChangelogWidget::listCopyMediaRestrictionType(
		not_null<HistoryItem*> item) {
	return CopyRestrictionType::None;
}

CopyRestrictionType ChangelogWidget::listSelectRestrictionType() {
	return CopyRestrictionType::None;
}

auto ChangelogWidget::listAllowedReactionsValue()
-> rpl::producer<Data::AllowedReactions> {
	return rpl::single(Data::AllowedReactions());
}

void ChangelogWidget::listShowPremiumToast(
	not_null<DocumentData*> document) {
}

void ChangelogWidget::listOpenPhoto(
		not_null<PhotoData*> photo,
		FullMsgId context) {
	controller()->openPhoto(photo, { .id = context });
}

void ChangelogWidget::listOpenDocument(
		not_null<DocumentData*> document,
		FullMsgId context,
		bool showInMediaView) {
	controller()->openDocument(document, showInMediaView, { .id = context });
}

void ChangelogWidget::listPaintEmpty(
	QPainter &p,
	const Ui::ChatPaintContext &context) {
}

QString ChangelogWidget::listElementAuthorRank(
		not_null<const Element*> view) {
	return {};
}

bool ChangelogWidget::listElementHideTopicButton(
		not_null<const Element*> view) {
	return true;
}

History *ChangelogWidget::listTranslateHistory() {
	return nullptr;
}

void ChangelogWidget::listAddTranslatedItems(
	not_null<TranslateTracker*> tracker) {
}

Ui::ElasticScroll *ChangelogWidget::listScrollArea() const {
	return _scroll.get();
}

bool ChangelogWidget::listThanosEffectEnabled() const {
	return false;
}

void ChangelogWidget::confirmDeleteSelected() {
	ConfirmDeleteSelectedItems(_inner);
}

void ChangelogWidget::clearSelected() {
	_inner->cancelSelection();
}

} // namespace

ChangelogMemento::ChangelogMemento(not_null<History*> history)
: _history(history) {
}

object_ptr<Window::SectionWidget> ChangelogMemento::createWidget(
		QWidget *parent,
		not_null<Window::SessionController*> controller,
		Window::Column column,
		const QRect &geometry) {
	if (column == Window::Column::Third) {
		return nullptr;
	}
	auto result = object_ptr<ChangelogWidget>(parent, controller, _history);
	result->setInternalState(geometry, this);
	return result;
}

} // namespace Tele
