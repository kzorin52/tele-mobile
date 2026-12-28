#include "tele/tele_drafts_section.h"

#include "api/api_common.h"
#include "apiwrap.h"
#include "base/call_delayed.h"
#include "base/random.h"
#include "base/unixtime.h"
#include "boxes/send_files_box.h"
#include "chat_helpers/compose/compose_show.h"
#include "core/file_location.h"
#include "core/file_utilities.h"
#include "core/mime_type.h"
#include "data/data_changes.h"
#include "data/data_document.h"
#include "data/data_peer.h"
#include "data/data_peer_values.h"
#include "data/data_photo.h"
#include "data/data_premium_limits.h"
#include "data/data_session.h"
#include "data/data_thread.h"
#include "data/data_web_page.h"
#include "history/history.h"
#include "history/history_item.h"
#include "iv/iv_rich_page.h"
#include "history/history_item_helpers.h"
#include "history/history_view_swipe_back_session.h"
#include "history/view/controls/history_view_compose_controls.h"
#include "history/view/controls/history_view_webpage_processor.h"
#include "history/view/history_view_context_menu.h"
#include "history/view/history_view_element.h"
#include "lang/lang_keys.h"
#include "main/main_session.h"
#include "menu/menu_send_details.h"
#include "storage/storage_media_prepare.h"
#include "tele/mobile/mobile_shell.h"
#include "tele/tele_drafts_box.h"
#include "tele/tele_drafts_compose.h"
#include "tele/tele_lowercase.h"
#include "tele/tele_notices.h"
#include "tele/tele_translations.h"
#include "ui/chat/attach/attach_prepare.h"
#include "ui/chat/chat_style.h"
#include "ui/image/image_location_factory.h"
#include "ui/image/image_prepare.h"
#include "ui/painter.h"
#include "ui/text/text_utilities.h"
#include "ui/ui_utility.h"
#include "ui/widgets/buttons.h"
#include "ui/widgets/elastic_scroll.h"
#include "ui/widgets/popup_menu.h"
#include "ui/widgets/shadow.h"
#include "window/window_adaptive.h"
#include "window/window_session_controller.h"
#include "styles/style_boxes.h"
#include "styles/style_chat.h"
#include "styles/style_chat_helpers.h"
#include "styles/style_dialogs.h"
#include "styles/style_info.h"
#include "styles/style_menu_icons.h"
#include "styles/style_window.h"

#include <QtCore/QBuffer>
#include <QtCore/QFileInfo>
#include <QtCore/QMimeData>
#include <QtCore/QMimeDatabase>
#include <QtGui/QClipboard>
#include <QtGui/QGuiApplication>

namespace Tele {
namespace {

using namespace HistoryView;

constexpr auto kMaxAlbum = 10;

enum class FileKind {
	Photo,
	Video,
	File,
};

[[nodiscard]] base::flat_set<FullMsgId> &FadedItems() {
	static auto result = base::flat_set<FullMsgId>();
	return result;
}

[[nodiscard]] QString MimeFor(const QString &name) {
	return QMimeDatabase().mimeTypeForFile(
		name,
		QMimeDatabase::MatchExtension).name();
}

[[nodiscard]] FileKind ComputeKind(const SavedDraftFile &file, bool compress) {
	if (!compress) {
		return FileKind::File;
	}
	const auto mime = MimeFor(file.name);
	if (mime == u"image/jpeg"_q
		|| mime == u"image/png"_q
		|| mime == u"image/webp"_q
		|| mime == u"image/bmp"_q) {
		return FileKind::Photo;
	} else if (mime.startsWith(u"video/"_q)) {
		return FileKind::Video;
	}
	return FileKind::File;
}

[[nodiscard]] uint64 MediaId(const QString &stored, int stage) {
	const auto value = stored.toULongLong(nullptr, 16);
	return ((value & ~uint64(3)) | uint64(stage)) ^ 0x5445'4C45'4452'4654ULL;
}

[[nodiscard]] TextWithEntities ToEntities(const TextWithTags &text) {
	return {
		text.text,
		TextUtilities::ConvertTextTagsToEntities(text.tags),
	};
}

class TopBar final : public Ui::RpWidget {
public:
	TopBar(
		QWidget *parent,
		not_null<Main::Session*> session,
		DraftsThread thread,
		Fn<void()> back);

	void setSelected(int count, bool sendable);
	[[nodiscard]] rpl::producer<> sendRequests() const;
	[[nodiscard]] rpl::producer<> deleteRequests() const;
	[[nodiscard]] rpl::producer<> clearRequests() const;

private:
	int resizeGetHeight(int newWidth) override;
	void paintEvent(QPaintEvent *e) override;
	void updateControlsGeometry(int newWidth);

	const not_null<Main::Session*> _session;
	const DraftsThread _thread;
	object_ptr<Ui::IconButton> _back;
	object_ptr<Ui::RoundButton> _send;
	object_ptr<Ui::RoundButton> _delete;
	object_ptr<Ui::RoundButton> _clear;
	int _selected = 0;

};

TopBar::TopBar(
	QWidget *parent,
	not_null<Main::Session*> session,
	DraftsThread thread,
	Fn<void()> back)
: RpWidget(parent)
, _session(session)
, _thread(thread)
, _back(this, st::historyTopBarBack)
, _send(this, rpl::single(Lower(u"Send"_q)), st::defaultActiveButton)
, _delete(this, rpl::single(Lower(u"Delete"_q)), st::defaultActiveButton)
, _clear(this, tr::lng_selected_clear(), st::topBarClearButton) {
	_back->setClickedCallback(std::move(back));
	_back->setAccessibleName(tr::lng_go_back(tr::now));
	_back->moveToLeft(0, 0);
	_send->hide();
	_delete->hide();
	_clear->hide();
	session->changes().peerUpdates(
		Data::PeerUpdate::Flag::Name
	) | rpl::filter([=](const Data::PeerUpdate &update) {
		return (update.peer->id == _thread.peer);
	}) | rpl::on_next([=] {
		update();
	}, lifetime());
}

void TopBar::setSelected(int count, bool sendable) {
	_selected = count;
	_back->setVisible(!count);
	_send->setVisible(count && sendable);
	_delete->setVisible(count > 0);
	_clear->setVisible(count > 0);
	if (count) {
		_send->setNumbersText(count);
		_delete->setNumbersText(count);
	}
	updateControlsGeometry(width());
	update();
}

rpl::producer<> TopBar::sendRequests() const {
	return _send->clicks() | rpl::to_empty;
}

rpl::producer<> TopBar::deleteRequests() const {
	return _delete->clicks() | rpl::to_empty;
}

rpl::producer<> TopBar::clearRequests() const {
	return _clear->clicks() | rpl::to_empty;
}

int TopBar::resizeGetHeight(int newWidth) {
	updateControlsGeometry(newWidth);
	return st::topBarHeight;
}

void TopBar::updateControlsGeometry(int newWidth) {
	const auto top = (st::topBarHeight - _delete->height()) / 2;
	auto left = st::topBarActionSkip;
	if (!_send->isHidden()) {
		_send->moveToLeft(left, top, newWidth);
		left += _send->width() + st::topBarActionSkip;
	}
	_delete->moveToLeft(left, top, newWidth);
	_clear->moveToRight(st::topBarActionSkip, top, newWidth);
}

void TopBar::paintEvent(QPaintEvent *e) {
	auto p = QPainter(this);
	p.fillRect(e->rect(), st::topBarBg);
	if (_selected) {
		return;
	}
	const auto left = _back->width();
	const auto available = std::max(
		width() - left - st::topBarArrowPadding.right(),
		0);
	const auto title = Lower(u"Drafts"_q);
	const auto subtitle = DraftsThreadName(_session, _thread);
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

class DraftsWidget final
	: public Window::SectionWidget
	, public HistoryView::WindowListDelegate {
public:
	DraftsWidget(
		QWidget *parent,
		not_null<Window::SessionController*> controller,
		not_null<History*> history,
		DraftsThread thread);
	~DraftsWidget();

	[[nodiscard]] DraftsThread thread() const {
		return _thread;
	}
	[[nodiscard]] base::unique_qptr<Ui::PopupMenu> fillMenu(
		const ContextMenuRequest &request);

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
		not_null<DraftsMemento*> memento);
	bool preventsClose(Fn<void()> &&continueCallback) const override;
	bool pushTabbedSelectorToThirdSection(
		not_null<Data::Thread*> thread,
		const Window::SectionShow &params) override;
	bool returnTabbedSelector() override;
	bool confirmSendingFiles(const QStringList &files) override;
	bool confirmSendingFiles(not_null<const QMimeData*> data) override;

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
	bool listAllowsDragForward() override;
	Ui::ElasticScroll *listScrollArea() const override;
	bool listThanosEffectEnabled() const override;

private:
	struct Group {
		std::vector<std::pair<const SavedDraftFile*, FileKind>> files;
		bool album = false;
	};

	void resizeEvent(QResizeEvent *e) override;
	void paintEvent(QPaintEvent *e) override;
	void showAnimatedHook(
		const Window::SectionSlideParams &params) override;
	void showFinishedHook() override;
	void doSetInnerFocus() override;
	void checkActivation() override;

	void setupComposeControls();
	void setupTopBar();
	void onScroll();
	void updateInnerVisibleArea();
	void updateControlsGeometry();
	void updateAdaptiveLayout();
	void recountChatWidth();

	void saveFromField();
	void chooseAttach();
	bool confirmSendingFiles(Ui::PreparedList &&list);

	void build();
	void scheduleRebuild();
	void rebuild();
	[[nodiscard]] Data::MessagesSlice buildSlice() const;
	void destroyItems(std::vector<FullMsgId> ids);
	void addService(const QString &text, TimeId date, uint64 draftId);
	void addDraft(const SavedDraft &draft);
	void addText(
		const SavedDraft &draft,
		const TextWithEntities &text,
		bool webpage);
	void addMedia(
		const SavedDraft &draft,
		const std::vector<const SavedDraftFile*> &files,
		TextWithEntities caption);
	void push(not_null<HistoryItem*> item, const SavedDraft &draft);
	[[nodiscard]] HistoryItemCommonFields fields(
		const SavedDraft &draft,
		uint64 groupedId);
	[[nodiscard]] WebPageData *resolvePage(const Data::WebPageDraft &page);
	[[nodiscard]] PhotoData *photoFor(const SavedDraftFile &file);
	[[nodiscard]] not_null<DocumentData*> documentFor(
		const SavedDraftFile &file,
		FileKind kind);

	[[nodiscard]] uint64 draftFor(not_null<const HistoryItem*> item) const;
	[[nodiscard]] std::vector<uint64> selectedDrafts() const;
	void normalizeSelection();
	void applySelection();
	void updateSelectionBar();
	void clearDraftSelection();
	void sendSelected();
	void deleteSelected();

	const not_null<History*> _history;
	const DraftsThread _thread;
	const std::shared_ptr<ChatHelpers::Show> _show;
	std::shared_ptr<Ui::ChatTheme> _theme;
	object_ptr<TopBar> _topBar;
	object_ptr<Ui::PlainShadow> _topBarShadow;
	std::unique_ptr<Ui::ElasticScroll> _scroll;
	QPointer<ListWidget> _inner;
	std::unique_ptr<ComposeControls> _composeControls;
	std::shared_ptr<Controls::WebpageResolver> _resolver;
	bool _skipScrollEvent = false;
	bool _choosingAttach = false;

	std::vector<FullMsgId> _ids;
	base::flat_map<FullMsgId, uint64> _drafts;
	base::flat_set<FullMsgId> _services;
	std::vector<SavedDraftFile> _viewNeeded;
	QString _resolving;
	rpl::event_stream<> _refreshes;
	bool _rebuildScheduled = false;
	bool _scrollToBottom = false;
	base::flat_map<uint64, std::vector<FullMsgId>> _draftItems;
	base::flat_set<uint64> _selectedDrafts;
	bool _selecting = false;
	bool _normalizeQueued = false;

};

DraftsWidget::DraftsWidget(
	QWidget *parent,
	not_null<Window::SessionController*> controller,
	not_null<History*> history,
	DraftsThread thread)
: Window::SectionWidget(parent, controller, history->peer)
, HistoryView::WindowListDelegate(controller)
, _history(history)
, _thread(thread)
, _show(controller->uiShow())
, _topBar(
	this,
	&history->session(),
	thread,
	[=] { controller->showBackFromStack(); })
, _topBarShadow(this)
, _scroll(std::make_unique<Ui::ElasticScroll>(
	this,
	controller->chatStyle()->value(lifetime(), st::historyScroll)))
, _composeControls(std::make_unique<ComposeControls>(
	this,
	ComposeControlsDescriptor{
		.show = controller->uiShow(),
		.unavailableEmojiPasted = [=](not_null<DocumentData*> emoji) {
			listShowPremiumToast(emoji);
		},
		.mode = ComposeControls::Mode::TeleDrafts,
		.sendMenuDetails = [] { return SendMenu::Details(); },
		.regularWindow = controller,
		.customPlaceholder = rpl::single(
			Lower(u"Write a draft, Enter saves it"_q)),
		.features = {
			.sendAs = false,
			.ttlInfo = false,
			.botCommandSend = false,
			.silentBroadcastToggle = false,
			.attachBotsMenu = false,
			.inlineBots = false,
			.megagroupSet = false,
			.stickersSettings = false,
			.openStickerSets = false,
			.autocompleteCommands = false,
			.suggestStickersByEmoji = false,
			.commonTabbedPanel = false,
			.recordMediaMessage = false,
			.emojiOnlyPanel = true,
			.richEditor = false,
		},
	}))
, _resolver(std::make_shared<Controls::WebpageResolver>(
	&history->session())) {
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

	setupTopBar();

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

	setupComposeControls();

	Drafts(&controller->session()).changes(
	) | rpl::on_next([=] {
		scheduleRebuild();
	}, lifetime());
	_resolver->resolved(
	) | rpl::on_next([=] {
		scheduleRebuild();
	}, lifetime());

	build();

	Window::SetupSwipeBackSection(this, _scroll.get(), _inner);
}

DraftsWidget::~DraftsWidget() {
	destroyItems(base::take(_ids));
}

void DraftsWidget::setupTopBar() {
	_topBar->move(0, 0);
	_topBar->resizeToWidth(width());
	_topBar->show();
	_topBar->sendRequests(
	) | rpl::on_next([=] {
		sendSelected();
	}, _topBar->lifetime());
	_topBar->deleteRequests(
	) | rpl::on_next([=] {
		deleteSelected();
	}, _topBar->lifetime());
	_topBar->clearRequests(
	) | rpl::on_next([=] {
		_inner->cancelSelection();
	}, _topBar->lifetime());

	_topBarShadow->raise();
	controller()->adaptive().value(
	) | rpl::on_next([=] {
		updateAdaptiveLayout();
	}, lifetime());
}

void DraftsWidget::setupComposeControls() {
	_composeControls->setCurrentDialogsEntryState({
		.key = _history,
		.section = Dialogs::EntryState::Section::Profile,
	});
	_composeControls->setHistory({
		.history = _history.get(),
		.topicRootId = _thread.topicRootId,
		.monoforumPeerId = _thread.monoforumPeerId,
		.sendActionFactory = [=] {
			return Api::SendAction(_history);
		},
	});

	_composeControls->height(
	) | rpl::on_next([=] {
		const auto wasMax = (_scroll->scrollTop() >= _scroll->scrollTopMax());
		updateControlsGeometry();
		if (wasMax) {
			listScrollTo(_scroll->scrollTopMax());
		}
	}, lifetime());

	_composeControls->cancelRequests(
	) | rpl::on_next([=] {
		listCancelRequest();
	}, lifetime());

	_composeControls->sendRequests(
	) | rpl::on_next([=] {
		saveFromField();
	}, lifetime());

	_composeControls->attachRequests(
	) | rpl::filter([=] {
		return !_choosingAttach;
	}) | rpl::on_next([=] {
		_choosingAttach = true;
		base::call_delayed(
			st::historyAttach.ripple.hideDuration,
			this,
			[=] { _choosingAttach = false; chooseAttach(); });
	}, lifetime());

	rpl::merge(
		_composeControls->scrollKeyEvents(),
		_inner->scrollKeyEvents()
	) | rpl::on_next([=](not_null<QKeyEvent*> e) {
		_scroll->keyPressEvent(e);
	}, lifetime());

	_composeControls->setPasteToastParent(_scroll.get());
	_composeControls->setMimeDataHook([=](
			not_null<const QMimeData*> data,
			Ui::InputField::MimeAction action) {
		if (action == Ui::InputField::MimeAction::Check) {
			return Core::CanSendFiles(data);
		} else if (action == Ui::InputField::MimeAction::Insert) {
			return confirmSendingFiles(data);
		}
		Unexpected("action in MimeData hook.");
	});

	_composeControls->viewportEvents(
	) | rpl::on_next([=](not_null<QEvent*> e) {
		_scroll->viewportEvent(e);
	}, lifetime());
}

void DraftsWidget::saveFromField() {
	auto text = _composeControls->getTextWithAppliedMarkdown();
	if (Data::DraftStringIsEmpty(text.text)) {
		return;
	}
	const auto reply = NormalizeDraftReply(
		_composeControls->replyingToMessage(),
		_thread);
	const auto webpage = _composeControls->webPageDraft();
	_scrollToBottom = true;
	Drafts(&session()).add({
		.thread = _thread,
		.text = std::move(text),
		.reply = reply,
		.webpage = webpage,
	});
	_composeControls->clear();
	_composeControls->hidePanelsAnimated();
	_composeControls->focus();
}

void DraftsWidget::chooseAttach() {
	const auto filter = FileDialog::AllOrImagesFilter();
	FileDialog::GetOpenPaths(
		this,
		tr::lng_choose_files(tr::now),
		filter,
		crl::guard(this, [=](FileDialog::OpenResult &&result) {
			if (result.paths.isEmpty() && result.remoteContent.isEmpty()) {
				return;
			} else if (!result.remoteContent.isEmpty()) {
				auto read = Images::Read({ .content = result.remoteContent });
				if (!read.image.isNull() && !read.animated) {
					confirmSendingFiles(Storage::PrepareMediaFromImage(
						std::move(read.image),
						std::move(result.remoteContent),
						st::sendMediaPreviewSize));
				}
				return;
			}
			confirmSendingFiles(Storage::PrepareMediaList(
				result.paths,
				st::sendMediaPreviewSize,
				session().premium()));
		}),
		nullptr);
}

bool DraftsWidget::confirmSendingFiles(const QStringList &files) {
	return confirmSendingFiles(Storage::PrepareMediaList(
		files,
		st::sendMediaPreviewSize,
		session().premium()));
}

bool DraftsWidget::confirmSendingFiles(not_null<const QMimeData*> data) {
	if (const auto urls = Core::ReadMimeUrls(data); !urls.empty()) {
		auto list = Storage::PrepareMediaList(
			urls,
			st::sendMediaPreviewSize,
			session().premium());
		if (list.error == Ui::PreparedList::Error::None) {
			return confirmSendingFiles(std::move(list));
		}
	}
	if (auto read = Core::ReadMimeImage(data)) {
		return confirmSendingFiles(Storage::PrepareMediaFromImage(
			std::move(read.image),
			std::move(read.content),
			st::sendMediaPreviewSize));
	}
	return false;
}

bool DraftsWidget::confirmSendingFiles(Ui::PreparedList &&list) {
	if (list.error != Ui::PreparedList::Error::None || list.files.empty()) {
		ShowTeleToast(controller(), Lower(u"Couldn't read these files."_q));
		return false;
	}
	auto box = Box<SendFilesBox>(
		controller(),
		std::move(list),
		_composeControls->getTextWithAppliedMarkdown(),
		_history->peer,
		Api::SendType::Normal,
		SendMenu::Details());
	SetSendFilesBoxSavesDraft(box.data());
	const auto show = _show;
	const auto thread = _thread;
	box->setConfirmedCallback(crl::guard(this, [=](
			std::shared_ptr<Ui::PreparedBundle> bundle,
			Api::SendOptions options,
			FullReplyTo) {
		if (SaveBundleAsDraft(
				show,
				thread,
				bundle,
				options.invertCaption,
				options.price)) {
			_scrollToBottom = true;
			_composeControls->clear();
		}
	}));
	box->setCancelledCallback(_composeControls->restoreTextCallback(
		QString()));
	box->takeTextWithTagsRequests(
	) | rpl::on_next([=](TextWithTags &&text) {
		_composeControls->setText(std::move(text));
	}, box->lifetime());
	_composeControls->setText({});
	controller()->show(std::move(box));
	return true;
}

HistoryItemCommonFields DraftsWidget::fields(
		const SavedDraft &draft,
		uint64 groupedId) {
	auto flags = MessageFlag::FakeHistoryItem | MessageFlag::Outgoing;
	auto reply = FullReplyTo();
	if (draft.reply.replying()) {
		flags |= MessageFlag::HasReplyInfo;
		reply = draft.reply;
	}
	return {
		.id = _history->nextNonHistoryEntryId(),
		.flags = flags,
		.from = session().userPeerId(),
		.replyTo = reply,
		.date = draft.edited,
		.groupedId = groupedId,
	};
}

void DraftsWidget::push(
		not_null<HistoryItem*> item,
		const SavedDraft &draft) {
	const auto id = item->fullId();
	_ids.push_back(id);
	_drafts.emplace(id, draft.id);
	_draftItems[draft.id].push_back(id);
	if (draft.discarded) {
		FadedItems().emplace(id);
	}
}

void DraftsWidget::addService(
		const QString &text,
		TimeId date,
		uint64 draftId) {
	const auto item = _history->makeMessage({
		.id = _history->nextNonHistoryEntryId(),
		.flags = MessageFlag::FakeHistoryItem,
		.date = date,
	}, PreparedServiceText{ { .text = text } });
	const auto id = item->fullId();
	_ids.push_back(id);
	_services.emplace(id);
	if (draftId) {
		_drafts.emplace(id, draftId);
	}
}

WebPageData *DraftsWidget::resolvePage(const Data::WebPageDraft &page) {
	if (page.removed || page.url.isEmpty()) {
		return nullptr;
	}
	const auto ready = [](WebPageData *data) {
		return data
			&& !data->url.isEmpty()
			&& !data->failed
			&& !data->pendingTill;
	};
	if (page.id) {
		const auto data = session().data().webpage(page.id).get();
		if (ready(data)) {
			return data;
		}
	}
	if (const auto found = _resolver->lookup(page.url)) {
		return ready(*found) ? *found : nullptr;
	} else if (_resolving.isEmpty()) {
		_resolving = page.url;
		_resolver->request(page.url);
	}
	return nullptr;
}

void DraftsWidget::addText(
		const SavedDraft &draft,
		const TextWithEntities &text,
		bool webpage) {
	using PageFlag = MTPDmessageMediaWebPage::Flag;
	using PendingFlag = MTPDwebPagePending::Flag;
	auto media = MTPMessageMedia(MTP_messageMediaEmpty());
	auto itemFields = fields(draft, 0);
	if (const auto page = webpage ? resolvePage(draft.webpage) : nullptr) {
		const auto &fields = draft.webpage;
		media = MTP_messageMediaWebPage(
			MTP_flags(PageFlag()
				| (fields.manual ? PageFlag::f_manual : PageFlag())
				| (fields.forceLargeMedia
					? PageFlag::f_force_large_media
					: PageFlag())
				| (fields.forceSmallMedia
					? PageFlag::f_force_small_media
					: PageFlag())),
			MTP_webPagePending(
				MTP_flags(PendingFlag::f_url),
				MTP_long(page->id),
				MTP_string(page->url),
				MTP_int(0)));
		if (fields.invert) {
			itemFields.flags |= MessageFlag::InvertMedia;
		}
	}
	push(_history->makeMessage(std::move(itemFields), text, media), draft);
}

PhotoData *DraftsWidget::photoFor(const SavedDraftFile &file) {
	auto image = Drafts(&session()).viewPreview(DraftsStore::ViewKey(file));
	const auto full = !image.isNull();
	if (!full) {
		image = QImage::fromData(file.thumbnail);
	}
	if (image.isNull()) {
		return nullptr;
	}
	auto medium = (image.width() > 320 || image.height() > 320)
		? image.scaled(320, 320, Qt::KeepAspectRatio, Qt::SmoothTransformation)
		: image;
	auto thumbs = PreparedPhotoThumbs();
	thumbs.emplace('m', PreparedPhotoThumb{ .image = medium });
	thumbs.emplace('y', PreparedPhotoThumb{ .image = image });
	auto sizes = QVector<MTPPhotoSize>{
		MTP_photoSize(
			MTP_string("m"),
			MTP_int(medium.width()),
			MTP_int(medium.height()),
			MTP_int(0)),
		MTP_photoSize(
			MTP_string("y"),
			MTP_int(image.width()),
			MTP_int(image.height()),
			MTP_int(0)),
	};
	return session().data().processPhoto(MTP_photo(
		MTP_flags(0),
		MTP_long(MediaId(file.stored, full ? 1 : 0)),
		MTP_long(0),
		MTP_bytes(),
		MTP_int(base::unixtime::now()),
		MTP_vector<MTPPhotoSize>(sizes),
		MTPVector<MTPVideoSize>(),
		MTP_int(0)), thumbs);
}

not_null<DocumentData*> DraftsWidget::documentFor(
		const SavedDraftFile &file,
		FileKind kind) {
	const auto &store = Drafts(&session());
	const auto edited = (kind == FileKind::Video)
		&& DraftsStore::ViewEdited(file);
	const auto view = edited
		? store.viewPreview(DraftsStore::ViewKey(file))
		: QImage();
	const auto path = store.viewPath(file.stored);
	const auto real = path.isEmpty() ? int64() : QFileInfo(path).size();
	const auto size = (real > 0) ? real : file.size;
	const auto bytes = view.isNull()
		? file.thumbnail
		: [&] {
			auto result = QByteArray();
			auto buffer = QBuffer(&result);
			buffer.open(QIODevice::WriteOnly);
			view.save(&buffer, "JPG", 87);
			return result;
		}();
	const auto thumb = view.isNull()
		? QImage::fromData(file.thumbnail)
		: view;
	const auto duration = edited
		? store.viewDuration(DraftsStore::ViewKey(file))
		: crl::time();
	const auto shown = view.isNull()
		? QSize()
		: store.viewDimensions(DraftsStore::ViewKey(file));
	const auto dimensions = shown.isEmpty() ? thumb.size() : shown;
	auto attributes = QVector<MTPDocumentAttribute>(
		1,
		MTP_documentAttributeFilename(MTP_string(file.name)));
	if (kind == FileKind::Video && !thumb.isNull()) {
		attributes.push_back(MTP_documentAttributeVideo(
			MTP_flags(0),
			MTP_double(duration / 1000.),
			MTP_int(dimensions.width()),
			MTP_int(dimensions.height()),
			MTPint(),
			MTPdouble(),
			MTPstring()));
	}
	auto thumbs = QVector<MTPPhotoSize>();
	if (!thumb.isNull()) {
		thumbs.push_back(MTP_photoSize(
			MTP_string("m"),
			MTP_int(thumb.width()),
			MTP_int(thumb.height()),
			MTP_int(0)));
	}
	const auto id = MediaId(file.stored, (kind == FileKind::Video) ? 2 : 3)
		^ (edited
			? ((uint64(qHash(DraftsStore::ViewKey(file))) << 2)
				| (view.isNull() ? 0 : (uint64(1) << 40)))
			: uint64());
	const auto data = MTP_document(
		MTP_flags(0),
		MTP_long(id),
		MTP_long(0),
		MTP_bytes(),
		MTP_int(base::unixtime::now()),
		MTP_string(MimeFor(file.name)),
		MTP_long(size),
		MTP_vector<MTPPhotoSize>(thumbs),
		MTPVector<MTPVideoSize>(),
		MTP_int(0),
		MTP_vector<MTPDocumentAttribute>(attributes));
	const auto result = thumb.isNull()
		? session().data().processDocument(data)
		: session().data().processDocument(
			data,
			Images::FromImageInMemory(thumb, "JPG", bytes));
	if (!path.isEmpty()) {
		result->setLocation(Core::FileLocation(path));
	}
	if (edited) {
		MarkDraftVideoStill(result);
	}
	return result;
}

void DraftsWidget::addMedia(
		const SavedDraft &draft,
		const std::vector<const SavedDraftFile*> &files,
		TextWithEntities caption) {
	const auto way = Ui::SendFilesWay::FromSerialized(
		draft.filesWay
	).value_or(Ui::SendFilesWay());
	const auto compress = way.sendImagesAsPhotos();
	auto groups = std::vector<Group>();
	for (const auto file : files) {
		auto kind = ComputeKind(*file, compress);
		if (kind == FileKind::Photo && !photoFor(*file)) {
			kind = FileKind::File;
		}
		const auto visual = (kind != FileKind::File);
		const auto join = way.groupFiles()
			&& !groups.empty()
			&& (groups.back().album == visual)
			&& (groups.back().files.size() < kMaxAlbum);
		if (!join) {
			groups.push_back({ .album = visual });
		}
		groups.back().files.emplace_back(file, kind);
	}
	for (auto g = 0; g != int(groups.size()); ++g) {
		const auto &group = groups[g];
		const auto count = int(group.files.size());
		const auto groupedId = (count > 1)
			? base::RandomValue<uint64>()
			: uint64();
		const auto captioned = (g + 1 != int(groups.size()))
			? -1
			: group.album
			? 0
			: (count - 1);
		for (auto i = 0; i != count; ++i) {
			const auto &[file, kind] = group.files[i];
			auto itemFields = fields(draft, groupedId);
			auto text = TextWithEntities();
			if (i == captioned) {
				text = caption;
				if (draft.invertCaption) {
					itemFields.flags |= MessageFlag::InvertMedia;
				}
			}
			if (kind != FileKind::File) {
				itemFields.mediaSpoiler = file->spoiler;
			}
			if (kind == FileKind::Photo) {
				push(_history->makeMessage(
					std::move(itemFields),
					not_null<PhotoData*>(photoFor(*file)),
					text), draft);
			} else {
				push(_history->makeMessage(
					std::move(itemFields),
					documentFor(*file, kind),
					text), draft);
			}
		}
	}
}

void DraftsWidget::addDraft(const SavedDraft &draft) {
	auto &store = Drafts(&session());
	auto present = std::vector<const SavedDraftFile*>();
	auto missing = 0;
	for (const auto &file : draft.files) {
		if (store.fileMissing(file)) {
			++missing;
		} else {
			present.push_back(&file);
			if (store.viewPath(file.stored).isEmpty()
				|| (DraftsStore::ViewEdited(file)
					&& store.viewPreview(
						DraftsStore::ViewKey(file)).isNull())) {
				_viewNeeded.push_back(file);
			}
		}
	}
	auto labels = QStringList();
	if (!draft.name.isEmpty()) {
		labels.push_back(draft.name);
	}
	if (!draft.richData.isEmpty() && !draft.rich) {
		labels.push_back(Lower(u"The rich message can't be read"_q));
	}
	if (missing) {
		labels.push_back(Lower(Plural(
			u"%1 file is missing"_q,
			u"%1 files are missing"_q,
			missing)).arg(missing));
	}
	if (!labels.isEmpty()) {
		addService(labels.join(u" \u00B7 "_q), draft.edited, draft.id);
	}
	if (draft.rich) {
		const auto item = _history->makeMessage(
			fields(draft, 0),
			TextWithEntities(),
			MTP_messageMediaEmpty());
		item->applyLocalRichPage(draft.rich);
		push(item, draft);
		return;
	}
	auto text = ToEntities(draft.text);
	if (present.empty()) {
		if (text.text.isEmpty()) {
			text.text = Lower(u"Empty draft"_q);
		}
		addText(draft, text, true);
		return;
	}
	const auto limit = Data::PremiumLimits(&session()).captionLengthCurrent();
	if (text.text.size() > limit) {
		addText(draft, text, false);
		text = TextWithEntities();
	}
	addMedia(draft, present, std::move(text));
}

void DraftsWidget::build() {
	auto &store = Drafts(&session());
	auto saved = std::vector<const SavedDraft*>();
	auto discarded = std::vector<const SavedDraft*>();
	for (const auto &draft : store.list()) {
		if (draft.thread == _thread) {
			(draft.discarded ? discarded : saved).push_back(&draft);
		}
	}
	const auto byDate = [](const SavedDraft *a, const SavedDraft *b) {
		return a->edited < b->edited;
	};
	ranges::sort(saved, byDate);
	ranges::sort(discarded, byDate);
	_resolving = QString();
	for (const auto draft : saved) {
		addDraft(*draft);
	}
	if (!discarded.empty()) {
		addService(
			Lower(u"Recently discarded, kept for 7 days"_q),
			discarded.front()->edited,
			0);
		for (const auto draft : discarded) {
			addDraft(*draft);
		}
	}
	if (saved.empty() && discarded.empty()) {
		addService(
			Lower(u"No drafts here yet. Type below and press Enter to "
				"save one."_q),
			base::unixtime::now(),
			0);
	}
	if (!_viewNeeded.empty()) {
		store.prepareView(
			base::take(_viewNeeded),
			crl::guard(this, [=] { scheduleRebuild(); }));
	}
}

void DraftsWidget::destroyItems(std::vector<FullMsgId> ids) {
	auto &faded = FadedItems();
	for (const auto &id : ids) {
		faded.remove(id);
		if (const auto item = _history->owner().message(id)) {
			item->destroy();
		}
	}
}

void DraftsWidget::scheduleRebuild() {
	if (_rebuildScheduled) {
		return;
	}
	_rebuildScheduled = true;
	crl::on_main(this, [=] {
		_rebuildScheduled = false;
		rebuild();
	});
}

void DraftsWidget::rebuild() {
	const auto atBottom = _scrollToBottom
		|| (_scroll->scrollTop() >= _scroll->scrollTopMax());
	_scrollToBottom = false;
	const auto old = base::take(_ids);
	_drafts.clear();
	_services.clear();
	_draftItems.clear();
	_selecting = true;
	build();
	_refreshes.fire({});
	destroyItems(old);
	for (auto i = begin(_selectedDrafts); i != end(_selectedDrafts);) {
		if (_draftItems.contains(*i)) {
			++i;
		} else {
			i = _selectedDrafts.erase(i);
		}
	}
	_selecting = false;
	applySelection();
	updateSelectionBar();
	if (atBottom) {
		crl::on_main(this, [=] {
			listScrollTo(_scroll->scrollTopMax());
		});
	}
}

Data::MessagesSlice DraftsWidget::buildSlice() const {
	auto result = Data::MessagesSlice();
	result.ids = _ids;
	result.fullCount = int(_ids.size());
	result.skippedBefore = result.skippedAfter = 0;
	if (!_ids.empty()) {
		result.nearestToAround = _ids.back();
	}
	return result;
}

uint64 DraftsWidget::draftFor(not_null<const HistoryItem*> item) const {
	const auto i = _drafts.find(item->fullId());
	return (i != end(_drafts)) ? i->second : 0;
}

std::vector<uint64> DraftsWidget::selectedDrafts() const {
	return { begin(_selectedDrafts), end(_selectedDrafts) };
}

void DraftsWidget::normalizeSelection() {
	auto selected = base::flat_set<FullMsgId>();
	for (const auto &item : _inner->getSelectedItems()) {
		selected.emplace(item.msgId);
	}
	auto result = base::flat_set<uint64>();
	auto changed = false;
	auto known = 0;
	for (const auto &[draft, items] : _draftItems) {
		const auto count = int(ranges::count_if(items, [&](FullMsgId id) {
			return selected.contains(id);
		}));
		known += count;
		if (!count) {
			continue;
		} else if (count == int(items.size())) {
			result.emplace(draft);
		} else {
			changed = true;
			if (!_selectedDrafts.contains(draft)) {
				result.emplace(draft);
			}
		}
	}
	if (known != int(selected.size())) {
		changed = true;
	}
	_selectedDrafts = std::move(result);
	if (changed) {
		applySelection();
	}
	updateSelectionBar();
}

void DraftsWidget::applySelection() {
	if (!_inner) {
		return;
	}
	_selecting = true;
	_inner->cancelSelection();
	for (const auto draft : _selectedDrafts) {
		const auto i = _draftItems.find(draft);
		if (i == end(_draftItems)) {
			continue;
		}
		for (const auto &id : i->second) {
			if (const auto item = _history->owner().message(id)) {
				_inner->selectItem(item);
			}
		}
	}
	_selecting = false;
}

void DraftsWidget::updateSelectionBar() {
	const auto sendable = ranges::any_of(_selectedDrafts, [&](uint64 id) {
		const auto draft = Drafts(&session()).find(id);
		return draft && !draft->discarded;
	});
	_topBar->setSelected(int(_selectedDrafts.size()), sendable);
}

void DraftsWidget::clearDraftSelection() {
	_selectedDrafts.clear();
	applySelection();
	updateSelectionBar();
}

void DraftsWidget::sendSelected() {
	auto ids = std::vector<uint64>();
	for (const auto id : selectedDrafts()) {
		const auto draft = Drafts(&session()).find(id);
		if (draft && !draft->discarded) {
			ids.push_back(id);
		}
	}
	if (!ids.empty()) {
		ShowSendDraftsBox(
			controller(),
			std::move(ids),
			_thread,
			crl::guard(this, [=] { clearDraftSelection(); }));
	}
}

void DraftsWidget::deleteSelected() {
	if (auto ids = selectedDrafts(); !ids.empty()) {
		ConfirmDeleteDrafts(
			controller(),
			std::move(ids),
			crl::guard(this, [=] { clearDraftSelection(); }));
	}
}

base::unique_qptr<Ui::PopupMenu> DraftsWidget::fillMenu(
		const ContextMenuRequest &request) {
	auto result = base::make_unique_q<Ui::PopupMenu>(
		_inner,
		st::popupMenuWithIcons);
	const auto menu = result.get();
	const auto window = controller();
	const auto session = &this->session();
	const auto thread = _thread;
	if (request.overSelection && !request.selectedItems.empty()) {
		const auto ids = selectedDrafts();
		menu->addAction(Lower(u"Send selected"_q), crl::guard(this, [=] {
			sendSelected();
		}), &st::menuIconSend);
		menu->addAction(Lower(u"Delete selected"_q), [=] {
			ConfirmDeleteDrafts(
				window,
				ids,
				crl::guard(this, [=] { clearDraftSelection(); }));
		}, &st::menuIconDelete);
		menu->addAction(
			tr::lng_context_clear_selection(tr::now),
			crl::guard(this, [=] { _inner->cancelSelection(); }),
			&st::menuIconSelect);
		return result;
	}
	const auto item = request.item;
	const auto id = item ? draftFor(item) : 0;
	const auto draft = id ? Drafts(session).find(id) : nullptr;
	if (!draft) {
		return result;
	}
	const auto text = draft->text;
	const auto list = _inner;
	const auto itemId = item->fullId();
	const auto select = [=] {
		if (const auto item = session->data().message(itemId)) {
			if (list) {
				list->selectItemAsGroup(item);
			}
		}
	};
	if (draft->discarded) {
		menu->addAction(Lower(u"Restore"_q), [=] {
			RestoreDraft(window, id);
		}, &st::menuIconRestore);
		menu->addAction(Lower(u"Keep as draft"_q), [=] {
			KeepDraft(session, id);
		}, &st::menuIconArchive);
	} else {
		menu->addAction(Lower(u"Edit"_q), [=] {
			EditDraft(window, id);
		}, &st::menuIconEdit);
		menu->addAction(Lower(u"Send now..."_q), [=] {
			ShowSendDraftsBox(window, { id }, thread);
		}, &st::menuIconSend);
		menu->addAction(Lower(u"Send to another chat..."_q), [=] {
			ShowSendDraftElsewhere(window, id);
		}, &st::menuIconForward);
		menu->addAction(Lower(u"Duplicate"_q), [=] {
			Drafts(session).duplicate(id);
		}, &st::menuIconCopy);
		menu->addAction(Lower(u"Rename"_q), [=] {
			ShowRenameDraftBox(window, id);
		}, &st::menuIconManage);
	}
	if (!text.text.isEmpty()) {
		menu->addAction(tr::lng_context_copy_text(tr::now), [=] {
			TextUtilities::SetClipboardText(
				TextForMimeData::Rich(ToEntities(text)));
		}, &st::menuIconCopy);
	}
	if (!_services.contains(itemId)) {
		menu->addAction(
			tr::lng_context_select_msg(tr::now),
			select,
			&st::menuIconSelect);
	}
	if (draft->discarded) {
		menu->addAction(Lower(u"Delete"_q), [=] {
			Drafts(session).remove(id);
		}, &st::menuIconDelete);
	} else {
		menu->addAction(Lower(u"Delete"_q), [=] {
			ConfirmDeleteDrafts(window, { id });
		}, &st::menuIconDelete);
	}
	return result;
}

void DraftsWidget::updateAdaptiveLayout() {
	_topBarShadow->moveToLeft(
		controller()->adaptive().isOneColumn() ? 0 : st::lineWidth,
		_topBar->height());
}

Dialogs::RowDescriptor DraftsWidget::activeChat() const {
	return {
		_history,
		FullMsgId(_history->peer->id, ShowAtUnreadMsgId)
	};
}

QPixmap DraftsWidget::grabForShowAnimation(
		const Window::SectionSlideParams &params) {
	if (params.withTopBarShadow) _topBarShadow->hide();
	_composeControls->showForGrab();
	auto result = Ui::GrabWidget(this);
	if (params.withTopBarShadow) _topBarShadow->show();
	return result;
}

void DraftsWidget::checkActivation() {
	_inner->checkActivation();
}

void DraftsWidget::doSetInnerFocus() {
	if (Mobile::SkipAutoFocus(
			_composeControls->isEditingMessage()
				|| _composeControls->focused())) {
		_inner->setFocus();
		return;
	}
	_composeControls->focus();
}

bool DraftsWidget::showInternal(
		not_null<Window::SectionMemento*> memento,
		const Window::SectionShow &params) {
	const auto drafts = dynamic_cast<DraftsMemento*>(memento.get());
	if (drafts && drafts->thread() == _thread) {
		_inner->restoreState(drafts->list());
		return true;
	}
	return false;
}

void DraftsWidget::setInternalState(
		const QRect &geometry,
		not_null<DraftsMemento*> memento) {
	setGeometry(geometry);
	Ui::SendPendingMoveResizeEvents(this);
	_inner->restoreState(memento->list());
}

std::shared_ptr<Window::SectionMemento> DraftsWidget::createMemento() {
	auto result = std::make_shared<DraftsMemento>(_history, _thread);
	_inner->saveState(result->list());
	return result;
}

bool DraftsWidget::preventsClose(Fn<void()> &&continueCallback) const {
	return _composeControls->preventsClose(std::move(continueCallback));
}

bool DraftsWidget::pushTabbedSelectorToThirdSection(
		not_null<Data::Thread*> thread,
		const Window::SectionShow &params) {
	return _composeControls->pushTabbedSelectorToThirdSection(
		thread,
		params);
}

bool DraftsWidget::returnTabbedSelector() {
	return _composeControls->returnTabbedSelector();
}

void DraftsWidget::resizeEvent(QResizeEvent *e) {
	if (!width() || !height()) {
		return;
	}
	_composeControls->resizeToWidth(width());
	recountChatWidth();
	updateControlsGeometry();
}

void DraftsWidget::recountChatWidth() {
	auto layout = (width() < st::adaptiveChatWideWidth)
		? Window::Adaptive::ChatLayout::Normal
		: Window::Adaptive::ChatLayout::Wide;
	controller()->adaptive().setChatLayout(layout);
}

void DraftsWidget::updateControlsGeometry() {
	const auto contentWidth = width();
	const auto newScrollTop = _scroll->isHidden()
		? std::nullopt
		: base::make_optional(_scroll->scrollTop() + takeTopDelta());
	_topBar->resizeToWidth(contentWidth);
	_topBarShadow->resize(contentWidth, st::lineWidth);

	const auto bottom = height();
	const auto controlsHeight = _composeControls->heightCurrent();
	const auto top = _topBar->height();
	const auto scrollSize = QSize(
		contentWidth,
		std::max(bottom - top - controlsHeight, 0));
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
	_composeControls->move(0, bottom - controlsHeight);
	_composeControls->setAutocompleteBoundingRect(_scroll->geometry());
}

void DraftsWidget::paintEvent(QPaintEvent *e) {
	if (animatingShow()) {
		SectionWidget::paintEvent(e);
		return;
	} else if (controller()->contentOverlapped(this, e)) {
		return;
	}
	SectionWidget::PaintBackground(controller(), _theme.get(), this, e->rect());
}

void DraftsWidget::onScroll() {
	if (_skipScrollEvent) {
		return;
	}
	updateInnerVisibleArea();
}

void DraftsWidget::updateInnerVisibleArea() {
	const auto scrollTop = _scroll->scrollTop();
	_inner->setVisibleTopBottom(scrollTop, scrollTop + _scroll->height());
}

void DraftsWidget::showAnimatedHook(
		const Window::SectionSlideParams &params) {
	if (params.withTopBarShadow) {
		_topBarShadow->show();
	}
	_composeControls->showStarted();
}

void DraftsWidget::showFinishedHook() {
	_composeControls->showFinished();
	_inner->showFinished();
}

bool DraftsWidget::floatPlayerHandleWheelEvent(QEvent *e) {
	return _scroll->viewportEvent(e);
}

QRect DraftsWidget::floatPlayerAvailableRect() {
	return mapToGlobal(_scroll->geometry());
}

Context DraftsWidget::listContext() {
	return Context::ChatPreview;
}

bool DraftsWidget::listScrollTo(int top, bool syntetic) {
	top = std::clamp(top, 0, _scroll->scrollTopMax());
	if (_scroll->scrollTop() == top) {
		updateInnerVisibleArea();
		return false;
	}
	_scroll->scrollToY(top);
	return true;
}

void DraftsWidget::listCancelRequest() {
	if (_inner && !_inner->getSelectedItems().empty()) {
		_inner->cancelSelection();
		return;
	} else if (_composeControls->handleCancelRequest()) {
		return;
	}
	controller()->showBackFromStack();
}

void DraftsWidget::listDeleteRequest() {
	deleteSelected();
}

void DraftsWidget::listTryProcessKeyInput(not_null<QKeyEvent*> e) {
	_composeControls->tryProcessKeyInput(e);
}

rpl::producer<Data::MessagesSlice> DraftsWidget::listSource(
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

bool DraftsWidget::listAllowsMultiSelect() {
	return true;
}

bool DraftsWidget::listIsItemGoodForSelection(not_null<HistoryItem*> item) {
	const auto id = item->fullId();
	return _drafts.contains(id) && !_services.contains(id);
}

bool DraftsWidget::listIsLessInOrder(
		not_null<HistoryItem*> first,
		not_null<HistoryItem*> second) {
	return first->id < second->id;
}

void DraftsWidget::listSelectionChanged(SelectedItems &&items) {
	if (_selecting || _normalizeQueued) {
		return;
	}
	_normalizeQueued = true;
	crl::on_main(this, [=] {
		_normalizeQueued = false;
		normalizeSelection();
	});
}

void DraftsWidget::listMarkReadTill(not_null<HistoryItem*> item) {
}

void DraftsWidget::listMarkContentsRead(
	const base::flat_set<not_null<HistoryItem*>> &items) {
}

MessagesBarData DraftsWidget::listMessagesBar(
		const std::vector<not_null<Element*>> &elements,
		bool markLastAsRead) {
	return {};
}

void DraftsWidget::listContentRefreshed() {
}

void DraftsWidget::listUpdateDateLink(
	ClickHandlerPtr &link,
	not_null<Element*> view) {
}

bool DraftsWidget::listElementHideReply(not_null<const Element*> view) {
	return false;
}

bool DraftsWidget::listElementShownUnread(not_null<const Element*> view) {
	return false;
}

bool DraftsWidget::listIsGoodForAroundPosition(
		not_null<const Element*> view) {
	return true;
}

void DraftsWidget::listSendBotCommand(
	const QString &command,
	const FullMsgId &context) {
}

void DraftsWidget::listSearch(
	const QString &query,
	const FullMsgId &context) {
}

void DraftsWidget::listHandleViaClick(not_null<UserData*> bot) {
}

not_null<Ui::ChatTheme*> DraftsWidget::listChatTheme() {
	return _theme.get();
}

CopyRestrictionType DraftsWidget::listCopyRestrictionType(
		HistoryItem *item) {
	return CopyRestrictionType::None;
}

CopyRestrictionType DraftsWidget::listCopyMediaRestrictionType(
		not_null<HistoryItem*> item) {
	return CopyRestrictionType::None;
}

CopyRestrictionType DraftsWidget::listSelectRestrictionType() {
	return CopyRestrictionType::None;
}

auto DraftsWidget::listAllowedReactionsValue()
-> rpl::producer<Data::AllowedReactions> {
	return rpl::single(Data::AllowedReactions());
}

void DraftsWidget::listShowPremiumToast(not_null<DocumentData*> document) {
}

void DraftsWidget::listOpenPhoto(
		not_null<PhotoData*> photo,
		FullMsgId context) {
	controller()->openPhoto(photo, { .id = context });
}

void DraftsWidget::listOpenDocument(
		not_null<DocumentData*> document,
		FullMsgId context,
		bool showInMediaView) {
	if (!document->location(true).isEmpty()) {
		if (DraftVideoStill(document)) {
			ShowTeleToast(controller(), Lower(u"Edits apply when sent."_q));
		}
		controller()->openDocument(
			document,
			showInMediaView,
			{ .id = context });
	}
}

void DraftsWidget::listPaintEmpty(
	QPainter &p,
	const Ui::ChatPaintContext &context) {
}

QString DraftsWidget::listElementAuthorRank(not_null<const Element*> view) {
	return {};
}

bool DraftsWidget::listElementHideTopicButton(not_null<const Element*> view) {
	return true;
}

History *DraftsWidget::listTranslateHistory() {
	return nullptr;
}

void DraftsWidget::listAddTranslatedItems(
	not_null<TranslateTracker*> tracker) {
}

bool DraftsWidget::listAllowsDragForward() {
	return false;
}

Ui::ElasticScroll *DraftsWidget::listScrollArea() const {
	return _scroll.get();
}

bool DraftsWidget::listThanosEffectEnabled() const {
	return false;
}

} // namespace

DraftsMemento::DraftsMemento(not_null<History*> history, DraftsThread thread)
: _history(history)
, _thread(thread) {
}

object_ptr<Window::SectionWidget> DraftsMemento::createWidget(
		QWidget *parent,
		not_null<Window::SessionController*> controller,
		Window::Column column,
		const QRect &geometry) {
	if (column == Window::Column::Third) {
		return nullptr;
	}
	auto result = object_ptr<DraftsWidget>(
		parent,
		controller,
		_history,
		_thread);
	result->setInternalState(geometry, this);
	return result;
}

void ShowDraftsSection(
		not_null<Window::SessionController*> controller,
		DraftsThread thread) {
	const auto session = &controller->session();
	const auto resolved = ResolveDraftsThread(session, thread);
	if (!resolved) {
		ShowTeleToast(controller, Lower(u"This chat is unavailable."_q));
		return;
	}
	controller->showSection(std::make_shared<DraftsMemento>(
		resolved->owningHistory(),
		thread));
}

base::unique_qptr<Ui::PopupMenu> DraftsContextMenu(
		not_null<ListWidget*> list,
		const ContextMenuRequest &request) {
	const auto widget = dynamic_cast<DraftsWidget*>(list->delegate().get());
	return widget ? widget->fillMenu(request) : nullptr;
}

bool IsFadedDraftItem(not_null<const HistoryItem*> item) {
	const auto &faded = FadedItems();
	return !faded.empty() && faded.contains(item->fullId());
}

} // namespace Tele
