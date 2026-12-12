#include "tele/tele_edit_history_section.h"

#include "base/unique_qptr.h"
#include "base/unixtime.h"
#include "data/data_changes.h"
#include "data/data_drafts.h"
#include "data/data_thread.h"
#include "data/data_forum_topic.h"
#include "data/data_peer_values.h"
#include "data/data_session.h"
#include "history/history.h"
#include "history/history_item.h"
#include "history/history_item_helpers.h"
#include "history/history_view_swipe_back_session.h"
#include "lang/lang_keys.h"
#include "main/main_session.h"
#include "tele/tele_edit_diff.h"
#include "tele/tele_edit_history.h"
#include "tele/tele_lowercase.h"
#include "tele/tele_time.h"
#include "ui/chat/chat_style.h"
#include "ui/widgets/buttons.h"
#include "ui/widgets/elastic_scroll.h"
#include "ui/widgets/fields/input_field.h"
#include "ui/widgets/popup_menu.h"
#include "ui/widgets/shadow.h"
#include "ui/painter.h"
#include "ui/ui_utility.h"
#include "window/window_adaptive.h"
#include "window/window_session_controller.h"
#include "styles/style_chat.h"
#include "styles/style_chat_helpers.h"
#include "styles/style_dialogs.h"
#include "styles/style_menu_icons.h"
#include "styles/style_info.h"
#include "styles/style_window.h"

namespace Tele {
namespace {

using namespace HistoryView;

[[nodiscard]] QString FormatDate(TimeId date) {
	const auto parsed = base::unixtime::parse(date);
	const auto time = FormatMessageTime(parsed.time());
	return (parsed.date() == QDate::currentDate())
		? time
		: (QLocale().toString(parsed.date(), QLocale::ShortFormat)
			+ QChar(' ')
			+ time);
}

bool ChangesMode = true;

[[nodiscard]] QString Elapsed(TimeId seconds) {
	if (seconds < 0) {
		seconds = 0;
	}
	if (seconds < 60) {
		return Lower(u"+%1 s"_q).arg(seconds);
	} else if (seconds < 3600) {
		return Lower(u"+%1 min"_q).arg(seconds / 60);
	} else if (seconds < 86400) {
		return Lower(u"+%1 h"_q).arg(seconds / 3600);
	}
	return Lower(u"+%1 d"_q).arg(seconds / 86400);
}

[[nodiscard]] QString Label(
		const EditVersion &version,
		const EditVersion &first) {
	const auto date = FormatDate(version.date);
	if (version.original || !first.original) {
		return (version.current
			? (version.original
				? Lower(u"Current version, sent %1"_q)
				: Lower(u"Current version, edited %1"_q))
			: (version.original
				? Lower(u"Original, sent %1"_q)
				: Lower(u"Edited %1"_q))).arg(date);
	}
	const auto elapsed = Elapsed(version.date - first.date);
	return (version.current
		? Lower(u"Current version, edited %1 (%2)"_q)
		: Lower(u"Edited %1 (%2)"_q)).arg(date, elapsed);
}

[[nodiscard]] not_null<HistoryItem*> MakeDivider(
		not_null<History*> history,
		const EditVersion &version,
		const EditVersion &first) {
	return history->makeMessage({
		.id = history->nextNonHistoryEntryId(),
		.flags = MessageFlag::FakeHistoryItem,
		.date = version.date,
	}, PreparedServiceText{ { .text = Label(version, first) } });
}

[[nodiscard]] QString ChangeNote(
		const EditContent &before,
		const EditContent &after,
		bool diffFailed) {
	auto parts = QStringList();
	if (before.media.isEmpty() && !after.media.isEmpty()) {
		parts.push_back(Lower(u"media added"_q));
	} else if (!before.media.isEmpty() && after.media.isEmpty()) {
		parts.push_back(Lower(u"media removed"_q));
	} else if (!after.media.isEmpty()
		&& (before.media != after.media
			|| before.mediaId != after.mediaId)) {
		parts.push_back((before.media == u"photo"_q
			&& after.media == u"photo"_q)
			? Lower(u"photo replaced"_q)
			: Lower(u"media replaced"_q));
	}
	const auto textChanged = (before.text.text != after.text.text);
	if (!after.media.isEmpty() && textChanged) {
		parts.push_back(Lower(u"caption changed"_q));
	}
	if (!textChanged && before.text.entities != after.text.entities) {
		parts.push_back(Lower(u"formatting changed"_q));
	}
	if (diffFailed) {
		parts.push_back(Lower(u"too long to compare, full text shown"_q));
	}
	return parts.join(u", "_q);
}

[[nodiscard]] std::optional<TextWithEntities> ChangesText(
		const EditContent &before,
		const EditContent &after) {
	auto diffFailed = false;
	auto body = after.text;
	if (before.text.text != after.text.text) {
		if (auto diff = EditDiffText(before.text, after.text)) {
			body = std::move(*diff);
		} else {
			diffFailed = true;
		}
	}
	const auto note = ChangeNote(before, after, diffFailed);
	if (note.isEmpty() && !diffFailed && body == after.text) {
		return std::nullopt;
	}
	auto result = TextWithEntities();
	if (!note.isEmpty()) {
		result.text = note + u"\n"_q;
		result.entities.push_back({
			EntityType::Italic,
			0,
			int(note.size()),
		});
		const auto shift = int(result.text.size());
		for (auto &entity : body.entities) {
			entity.shiftRight(shift);
		}
	}
	result.text += body.text;
	result.entities.append(body.entities);
	return result;
}

void DestroyItems(
		not_null<History*> history,
		const std::vector<FullMsgId> &ids) {
	for (const auto &id : ids) {
		if (const auto item = history->owner().message(id)) {
			item->destroy();
		}
	}
}

class TopBar final : public Ui::RpWidget {
public:
	TopBar(QWidget *parent, not_null<PeerData*> peer, Fn<void()> back);

private:
	int resizeGetHeight(int newWidth) override;
	void paintEvent(QPaintEvent *e) override;

	const not_null<PeerData*> _peer;
	object_ptr<Ui::IconButton> _back;

};

TopBar::TopBar(QWidget *parent, not_null<PeerData*> peer, Fn<void()> back)
: RpWidget(parent)
, _peer(peer)
, _back(this, st::historyTopBarBack) {
	_back->setClickedCallback(std::move(back));
	_back->setAccessibleName(tr::lng_go_back(tr::now));
	_back->moveToLeft(0, 0);
	_peer->session().changes().peerUpdates(
		_peer,
		Data::PeerUpdate::Flag::Name
	) | rpl::on_next([=] {
		update();
	}, lifetime());
}

int TopBar::resizeGetHeight(int newWidth) {
	return st::topBarHeight;
}

void TopBar::paintEvent(QPaintEvent *e) {
	auto p = QPainter(this);
	p.fillRect(e->rect(), st::topBarBg);
	const auto left = _back->width();
	const auto available = std::max(
		width() - left - st::topBarArrowPadding.right(),
		0);
	const auto title = Lower(u"Edit history"_q);
	const auto subtitle = _peer->isSelf()
		? tr::lng_saved_messages(tr::now)
		: _peer->name();
	p.setPen(st::dialogsNameFg);
	p.setFont(st::semiboldFont);
	Ui::DrawTextLeft(
		p,
		left,
		st::topBarArrowPadding.top(),
		width(),
		st::semiboldFont->elided(title, available));
	p.setPen(st::historyStatusFg);
	p.setFont(st::dialogsTextFont);
	Ui::DrawTextLeft(
		p,
		left,
		(st::topBarHeight
			- st::topBarArrowPadding.bottom()
			- st::dialogsTextFont->height),
		width(),
		st::dialogsTextFont->elided(subtitle, available));
}

class ModeTabs final : public Ui::RpWidget {
public:
	ModeTabs(QWidget *parent, Fn<void(bool changes)> chosen);

	void setChanges(bool changes);

private:
	[[nodiscard]] int tabAt(QPoint point) const;
	int resizeGetHeight(int newWidth) override;
	void paintEvent(QPaintEvent *e) override;
	void mouseMoveEvent(QMouseEvent *e) override;
	void mousePressEvent(QMouseEvent *e) override;

	Fn<void(bool)> _chosen;
	bool _changes = true;
	QString _changesText;
	QString _fullText;

};

ModeTabs::ModeTabs(QWidget *parent, Fn<void(bool changes)> chosen)
: RpWidget(parent)
, _chosen(std::move(chosen))
, _changesText(Lower(u"Changes"_q))
, _fullText(Lower(u"Full text"_q)) {
	setMouseTracking(true);
}

void ModeTabs::setChanges(bool changes) {
	if (_changes != changes) {
		_changes = changes;
		update();
	}
}

int ModeTabs::tabAt(QPoint point) const {
	return (point.x() < width() / 2) ? 0 : 1;
}

int ModeTabs::resizeGetHeight(int newWidth) {
	return st::semiboldFont->height + 2 * st::defaultVerticalListSkip;
}

void ModeTabs::paintEvent(QPaintEvent *e) {
	auto p = QPainter(this);
	p.fillRect(e->rect(), st::topBarBg);
	p.setFont(st::semiboldFont);
	const auto half = width() / 2;
	const auto paintTab = [&](int index, const QString &text) {
		const auto active = (index == 0) == _changes;
		const auto left = index * half;
		const auto tabWidth = index ? (width() - half) : half;
		p.setPen(active ? st::windowActiveTextFg : st::windowSubTextFg);
		p.drawText(
			QRect(left, 0, tabWidth, height() - st::lineWidth * 2),
			Qt::AlignCenter,
			text);
		if (active) {
			p.fillRect(
				left,
				height() - st::lineWidth * 2,
				tabWidth,
				st::lineWidth * 2,
				st::windowActiveTextFg);
		}
	};
	paintTab(0, _changesText);
	paintTab(1, _fullText);
}

void ModeTabs::mouseMoveEvent(QMouseEvent *e) {
	setCursor(style::cur_pointer);
}

void ModeTabs::mousePressEvent(QMouseEvent *e) {
	if (e->button() != Qt::LeftButton) {
		return;
	}
	const auto changes = (tabAt(e->pos()) == 0);
	if (_chosen) {
		_chosen(changes);
	}
}

struct Entry {
	FullMsgId divider;
	FullMsgId copy;
	TextWithEntities text;
	bool current = false;
};

class EditHistoryWidget final
	: public Window::SectionWidget
	, private HistoryView::WindowListDelegate {
public:
	EditHistoryWidget(
		QWidget *parent,
		not_null<Window::SessionController*> controller,
		not_null<History*> history,
		FullMsgId itemId);
	~EditHistoryWidget();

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
		not_null<EditHistoryMemento*> memento);

	bool floatPlayerHandleWheelEvent(QEvent *e) override;
	QRect floatPlayerAvailableRect() override;

	void showMenu(not_null<QContextMenuEvent*> e);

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
	bool listAllowsDragForward() override;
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
	void saveState(not_null<EditHistoryMemento*> memento);
	void restoreState(not_null<EditHistoryMemento*> memento);
	void recountChatWidth();

	[[nodiscard]] bool build();
	[[nodiscard]] int topHeight() const;
	void setChangesMode(bool changes);
	void editBack(const TextWithEntities &text);
	void scheduleRebuild();
	void rebuild();
	[[nodiscard]] Data::MessagesSlice buildSlice() const;

	const not_null<History*> _history;
	const FullMsgId _itemId;
	std::shared_ptr<Ui::ChatTheme> _theme;
	QPointer<ListWidget> _inner;
	object_ptr<TopBar> _topBar;
	object_ptr<ModeTabs> _tabs;
	object_ptr<Ui::PlainShadow> _topBarShadow;
	base::unique_qptr<Ui::PopupMenu> _menu;
	std::vector<Entry> _entries;

	bool _skipScrollEvent = false;
	std::unique_ptr<Ui::ElasticScroll> _scroll;

	std::vector<FullMsgId> _ids;
	rpl::event_stream<> _refreshes;
	bool _rebuildScheduled = false;

};

EditHistoryWidget::EditHistoryWidget(
	QWidget *parent,
	not_null<Window::SessionController*> controller,
	not_null<History*> history,
	FullMsgId itemId)
: Window::SectionWidget(parent, controller, history->peer)
, HistoryView::WindowListDelegate(controller)
, _history(history)
, _itemId(itemId)
, _topBar(this, history->peer, [=] { controller->showBackFromStack(); })
, _tabs(this, [=](bool changes) { setChangesMode(changes); })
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

	_topBar->move(0, 0);
	_topBar->resizeToWidth(width());
	_topBar->show();
	_tabs->setChanges(ChangesMode);
	_tabs->resizeToWidth(width());
	_tabs->show();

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
	_scroll->move(0, topHeight());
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

	if (const auto item = history->owner().message(itemId)) {
		EditVersionsChanges(
			item
		) | rpl::on_next([=] {
			scheduleRebuild();
		}, lifetime());
	}
	history->owner().itemRemoved(
	) | rpl::filter([=](not_null<const HistoryItem*> item) {
		return (item->fullId() == _itemId);
	}) | rpl::on_next([=] {
		scheduleRebuild();
	}, lifetime());

	if (!build()) {
		scheduleRebuild();
	}

	Window::SetupSwipeBackSection(this, _scroll.get(), _inner);
}

EditHistoryWidget::~EditHistoryWidget() {
	DestroyItems(_history, base::take(_ids));
}

bool EditHistoryWidget::build() {
	const auto item = _history->owner().message(_itemId);
	const auto versions = item
		? EditVersions(item)
		: std::vector<EditVersion>();
	if (versions.empty()) {
		return false;
	}
	_ids.reserve(versions.size() * 2);
	_entries.clear();
	for (auto i = 0; i != int(versions.size()); ++i) {
		const auto &version = versions[i];
		const auto divider = MakeDivider(_history, version, versions.front());
		const auto copy = MakeEditVersionCopy(version.item, version.date);
		if (ChangesMode && i > 0 && !version.item->richPage()) {
			if (const auto changes = ChangesText(
					versions[i - 1].content,
					version.content)) {
				copy->setText(*changes);
			}
		}
		_ids.push_back(divider->fullId());
		_ids.push_back(copy->fullId());
		_entries.push_back({
			.divider = divider->fullId(),
			.copy = copy->fullId(),
			.text = version.content.text,
			.current = version.current,
		});
	}
	return true;
}

int EditHistoryWidget::topHeight() const {
	return _topBar->height() + _tabs->height();
}

void EditHistoryWidget::setChangesMode(bool changes) {
	if (ChangesMode == changes) {
		return;
	}
	ChangesMode = changes;
	_tabs->setChanges(changes);
	scheduleRebuild();
}

void EditHistoryWidget::editBack(const TextWithEntities &text) {
	const auto item = _history->owner().message(_itemId);
	if (!item || !item->allowsEdit(base::unixtime::now())) {
		return;
	}
	const auto textWithTags = TextWithTags{
		text.text,
		TextUtilities::ConvertEntitiesToTextTags(text.entities),
	};
	const auto length = int(text.text.size());
	const auto topicRootId = item->topicRootId();
	const auto monoforumPeerId = item->sublistPeerId();
	_history->setLocalEditDraft(std::make_unique<Data::Draft>(
		textWithTags,
		FullReplyTo{
			.messageId = item->fullId(),
			.topicRootId = topicRootId,
			.monoforumPeerId = monoforumPeerId,
		},
		SuggestOptions(),
		MessageCursor(length, length, Ui::kQFixedMax),
		Data::WebPageDraft::FromItem(item)));
	auto params = Window::SectionShow();
	params.reapplyLocalDraft = true;
	const auto topic = item->topic();
	const auto thread = topic
		? not_null<Data::Thread*>(topic)
		: not_null<Data::Thread*>(_history);
	controller()->showThread(thread, item->id, params);
}

void EditHistoryWidget::showMenu(not_null<QContextMenuEvent*> e) {
	const auto view = _inner->lookupItemByY(
		_inner->mapFromGlobal(e->globalPos()).y());
	if (!view) {
		return;
	}
	const auto id = view->data()->fullId();
	const auto i = ranges::find_if(_entries, [&](const Entry &entry) {
		return (entry.divider == id) || (entry.copy == id);
	});
	if (i == end(_entries) || i->text.text.isEmpty()) {
		return;
	}
	const auto text = i->text;
	const auto item = _history->owner().message(_itemId);
	_menu = base::make_unique_q<Ui::PopupMenu>(
		this,
		st::popupMenuWithIcons);
	_menu->addAction(tr::lng_context_copy_text(tr::now), [=] {
		TextUtilities::SetClipboardText(TextForMimeData{
			.expanded = text.text,
			.rich = text,
		});
	}, &st::menuIconCopy);
	if (!i->current
		&& item
		&& item->out()
		&& !item->richPage()
		&& item->allowsEdit(base::unixtime::now())) {
		_menu->addAction(Lower(u"Edit back to this"_q), crl::guard(this, [=] {
			editBack(text);
		}), &st::menuIconEdit);
	}
	_menu->popup(e->globalPos());
	e->accept();
}

void EditHistoryWidget::scheduleRebuild() {
	if (_rebuildScheduled) {
		return;
	}
	_rebuildScheduled = true;
	crl::on_main(this, [=] {
		_rebuildScheduled = false;
		rebuild();
	});
}

void EditHistoryWidget::rebuild() {
	const auto old = base::take(_ids);
	const auto built = build();
	_refreshes.fire({});
	DestroyItems(_history, old);
	if (!built) {
		controller()->showBackFromStack();
	}
}

Data::MessagesSlice EditHistoryWidget::buildSlice() const {
	auto result = Data::MessagesSlice();
	result.ids = _ids;
	result.fullCount = int(_ids.size());
	result.skippedBefore = result.skippedAfter = 0;
	if (!_ids.empty()) {
		result.nearestToAround = _ids.back();
	}
	return result;
}

void EditHistoryWidget::updateAdaptiveLayout() {
	_topBarShadow->moveToLeft(
		controller()->adaptive().isOneColumn() ? 0 : st::lineWidth,
		topHeight());
}

Dialogs::RowDescriptor EditHistoryWidget::activeChat() const {
	return {
		_history,
		FullMsgId(_history->peer->id, ShowAtUnreadMsgId)
	};
}

QPixmap EditHistoryWidget::grabForShowAnimation(
		const Window::SectionSlideParams &params) {
	if (params.withTopBarShadow) _topBarShadow->hide();
	auto result = Ui::GrabWidget(this);
	if (params.withTopBarShadow) _topBarShadow->show();
	return result;
}

void EditHistoryWidget::checkActivation() {
	_inner->checkActivation();
}

void EditHistoryWidget::doSetInnerFocus() {
	_inner->setFocus();
}

bool EditHistoryWidget::showInternal(
		not_null<Window::SectionMemento*> memento,
		const Window::SectionShow &params) {
	const auto edit = dynamic_cast<EditHistoryMemento*>(memento.get());
	if (edit
		&& edit->history() == _history
		&& edit->itemId() == _itemId) {
		restoreState(edit);
		return true;
	}
	return false;
}

void EditHistoryWidget::setInternalState(
		const QRect &geometry,
		not_null<EditHistoryMemento*> memento) {
	setGeometry(geometry);
	Ui::SendPendingMoveResizeEvents(this);
	restoreState(memento);
}

std::shared_ptr<Window::SectionMemento> EditHistoryWidget::createMemento() {
	auto result = std::make_shared<EditHistoryMemento>(_history, _itemId);
	saveState(result.get());
	return result;
}

void EditHistoryWidget::saveState(not_null<EditHistoryMemento*> memento) {
	_inner->saveState(memento->list());
}

void EditHistoryWidget::restoreState(
		not_null<EditHistoryMemento*> memento) {
	_inner->restoreState(memento->list());
}

void EditHistoryWidget::resizeEvent(QResizeEvent *e) {
	if (!width() || !height()) {
		return;
	}
	recountChatWidth();
	updateControlsGeometry();
}

void EditHistoryWidget::recountChatWidth() {
	auto layout = (width() < st::adaptiveChatWideWidth)
		? Window::Adaptive::ChatLayout::Normal
		: Window::Adaptive::ChatLayout::Wide;
	controller()->adaptive().setChatLayout(layout);
}

void EditHistoryWidget::updateControlsGeometry() {
	const auto contentWidth = width();

	const auto newScrollTop = _scroll->isHidden()
		? std::nullopt
		: base::make_optional(_scroll->scrollTop() + takeTopDelta());
	_topBar->resizeToWidth(contentWidth);
	_tabs->resizeToWidth(contentWidth);
	_tabs->move(0, _topBar->height());
	_topBarShadow->resize(contentWidth, st::lineWidth);
	_topBarShadow->moveToLeft(
		controller()->adaptive().isOneColumn() ? 0 : st::lineWidth,
		topHeight());

	const auto top = topHeight();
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

void EditHistoryWidget::paintEvent(QPaintEvent *e) {
	if (animatingShow()) {
		SectionWidget::paintEvent(e);
		return;
	} else if (controller()->contentOverlapped(this, e)) {
		return;
	}

	const auto aboveHeight = topHeight();
	const auto bg = e->rect().intersected(
		QRect(0, aboveHeight, width(), height() - aboveHeight));
	SectionWidget::PaintBackground(controller(), _theme.get(), this, bg);
}

void EditHistoryWidget::onScroll() {
	if (_skipScrollEvent) {
		return;
	}
	updateInnerVisibleArea();
}

void EditHistoryWidget::updateInnerVisibleArea() {
	const auto scrollTop = _scroll->scrollTop();
	_inner->setVisibleTopBottom(scrollTop, scrollTop + _scroll->height());
}

void EditHistoryWidget::showAnimatedHook(
		const Window::SectionSlideParams &params) {
	if (params.withTopBarShadow) {
		_topBarShadow->show();
	}
}

void EditHistoryWidget::showFinishedHook() {
	_inner->showFinished();
}

bool EditHistoryWidget::floatPlayerHandleWheelEvent(QEvent *e) {
	return _scroll->viewportEvent(e);
}

QRect EditHistoryWidget::floatPlayerAvailableRect() {
	return mapToGlobal(_scroll->geometry());
}

Context EditHistoryWidget::listContext() {
	return Context::ChatPreview;
}

bool EditHistoryWidget::listScrollTo(int top, bool syntetic) {
	top = std::clamp(top, 0, _scroll->scrollTopMax());
	if (_scroll->scrollTop() == top) {
		updateInnerVisibleArea();
		return false;
	}
	_scroll->scrollToY(top);
	return true;
}

void EditHistoryWidget::listCancelRequest() {
	controller()->showBackFromStack();
}

void EditHistoryWidget::listDeleteRequest() {
}

void EditHistoryWidget::listTryProcessKeyInput(not_null<QKeyEvent*> e) {
}

rpl::producer<Data::MessagesSlice> EditHistoryWidget::listSource(
		Data::MessagePosition aroundId,
		int limitBefore,
		int limitAfter) {
	return rpl::single(
		rpl::empty
	) | rpl::then(
		_refreshes.events()
	) | rpl::map([=] {
		return buildSlice();
	});
}

bool EditHistoryWidget::listAllowsMultiSelect() {
	return false;
}

bool EditHistoryWidget::listIsItemGoodForSelection(
		not_null<HistoryItem*> item) {
	return false;
}

bool EditHistoryWidget::listIsLessInOrder(
		not_null<HistoryItem*> first,
		not_null<HistoryItem*> second) {
	return first->id < second->id;
}

void EditHistoryWidget::listSelectionChanged(SelectedItems &&items) {
}

void EditHistoryWidget::listMarkReadTill(not_null<HistoryItem*> item) {
}

void EditHistoryWidget::listMarkContentsRead(
	const base::flat_set<not_null<HistoryItem*>> &items) {
}

MessagesBarData EditHistoryWidget::listMessagesBar(
		const std::vector<not_null<Element*>> &elements,
		bool markLastAsRead) {
	return {};
}

void EditHistoryWidget::listContentRefreshed() {
}

void EditHistoryWidget::listUpdateDateLink(
	ClickHandlerPtr &link,
	not_null<Element*> view) {
}

bool EditHistoryWidget::listElementHideReply(not_null<const Element*> view) {
	return false;
}

bool EditHistoryWidget::listElementShownUnread(
		not_null<const Element*> view) {
	return false;
}

bool EditHistoryWidget::listIsGoodForAroundPosition(
		not_null<const Element*> view) {
	return true;
}

void EditHistoryWidget::listSendBotCommand(
	const QString &command,
	const FullMsgId &context) {
}

void EditHistoryWidget::listSearch(
		const QString &query,
		const FullMsgId &context) {
	const auto inChat = _history->peer->isUser()
		? Dialogs::Key()
		: Dialogs::Key(_history);
	controller()->searchMessages(query, inChat);
}

void EditHistoryWidget::listHandleViaClick(not_null<UserData*> bot) {
}

not_null<Ui::ChatTheme*> EditHistoryWidget::listChatTheme() {
	return _theme.get();
}

CopyRestrictionType EditHistoryWidget::listCopyRestrictionType(
		HistoryItem *item) {
	return CopyRestrictionTypeFor(_history->peer, item);
}

CopyRestrictionType EditHistoryWidget::listCopyMediaRestrictionType(
		not_null<HistoryItem*> item) {
	return CopyMediaRestrictionTypeFor(_history->peer, item);
}

CopyRestrictionType EditHistoryWidget::listSelectRestrictionType() {
	return SelectRestrictionTypeFor(_history->peer);
}

auto EditHistoryWidget::listAllowedReactionsValue()
-> rpl::producer<Data::AllowedReactions> {
	return Data::PeerAllowedReactionsValue(_history->peer);
}

void EditHistoryWidget::listShowPremiumToast(
	not_null<DocumentData*> document) {
}

void EditHistoryWidget::listOpenPhoto(
		not_null<PhotoData*> photo,
		FullMsgId context) {
	controller()->openPhoto(photo, { .id = context });
}

void EditHistoryWidget::listOpenDocument(
		not_null<DocumentData*> document,
		FullMsgId context,
		bool showInMediaView) {
	controller()->openDocument(document, showInMediaView, { .id = context });
}

void EditHistoryWidget::listPaintEmpty(
	QPainter &p,
	const Ui::ChatPaintContext &context) {
}

QString EditHistoryWidget::listElementAuthorRank(
		not_null<const Element*> view) {
	return {};
}

bool EditHistoryWidget::listElementHideTopicButton(
		not_null<const Element*> view) {
	return true;
}

History *EditHistoryWidget::listTranslateHistory() {
	return nullptr;
}

void EditHistoryWidget::listAddTranslatedItems(
	not_null<TranslateTracker*> tracker) {
}

bool EditHistoryWidget::listAllowsDragForward() {
	return false;
}

Ui::ElasticScroll *EditHistoryWidget::listScrollArea() const {
	return _scroll.get();
}

bool EditHistoryWidget::listThanosEffectEnabled() const {
	return false;
}

} // namespace

bool EditHistoryMenu(
		not_null<HistoryView::ListWidget*> list,
		not_null<QContextMenuEvent*> e) {
	const auto widget = dynamic_cast<EditHistoryWidget*>(
		list->delegate().get());
	if (!widget) {
		return false;
	}
	widget->showMenu(e);
	return true;
}

EditHistoryMemento::EditHistoryMemento(
	not_null<History*> history,
	FullMsgId itemId)
: _history(history)
, _itemId(itemId) {
}

object_ptr<Window::SectionWidget> EditHistoryMemento::createWidget(
		QWidget *parent,
		not_null<Window::SessionController*> controller,
		Window::Column column,
		const QRect &geometry) {
	if (column == Window::Column::Third) {
		return nullptr;
	}
	auto result = object_ptr<EditHistoryWidget>(
		parent,
		controller,
		_history,
		_itemId);
	result->setInternalState(geometry, this);
	return result;
}

} // namespace Tele
