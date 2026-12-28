#include "tele/secret/secret_section.h"

#include "api/api_common.h"
#include "api/api_send_progress.h"
#include "base/call_delayed.h"
#include "boxes/send_files_box.h"
#include "chat_helpers/compose/compose_show.h"
#include "chat_helpers/tabbed_selector.h"
#include "core/application.h"
#include "core/file_utilities.h"
#include "core/mime_type.h"
#include "data/data_document.h"
#include "data/data_document_media.h"
#include "data/data_file_click_handler.h"
#include "data/data_file_origin.h"
#include "data/data_histories.h"
#include "data/data_media_types.h"
#include "data/data_peer_values.h"
#include "data/data_photo.h"
#include "data/data_photo_media.h"
#include "data/data_session.h"
#include "data/data_user.h"
#include "editor/photo_editor_common.h"
#include "history/history_drag_area.h"
#include "history/history.h"
#include "history/history_item.h"
#include "history/history_view_swipe_back_session.h"
#include "history/view/controls/history_view_compose_controls.h"
#include "history/view/history_view_context_menu.h"
#include "history/view/history_view_element.h"
#include "history/view/history_view_top_bar_widget.h"
#include "inline_bots/inline_bot_result.h"
#include "lang/lang_keys.h"
#include "main/main_session.h"
#include "mainwindow.h"
#include "menu/menu_send_details.h"
#include "storage/storage_media_prepare.h"
#include "tele/mobile/mobile_shell.h"
#include "tele/secret/secret_chats.h"
#include "tele/secret/secret_manager.h"
#include "tele/secret/secret_viewer.h"
#include "tele/tele_lowercase.h"
#include "tele/tele_options.h"
#include "tele/tele_translations.h"
#include "ui/boxes/confirm_box.h"
#include "ui/chat/attach/attach_prepare.h"
#include "ui/chat/attach/attach_send_files_way.h"
#include "ui/chat/chat_style.h"
#include "ui/image/image_prepare.h"
#include "ui/text/text_utilities.h"
#include "ui/ui_utility.h"
#include "ui/widgets/elastic_scroll.h"
#include "ui/widgets/popup_menu.h"
#include "ui/widgets/shadow.h"
#include "window/window_adaptive.h"
#include "window/window_session_controller.h"
#include "styles/style_boxes.h"
#include "styles/style_chat.h"
#include "styles/style_chat_helpers.h"
#include "styles/style_layers.h"
#include "styles/style_menu_icons.h"
#include "styles/style_window.h"

#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QMimeData>
#include <QtGui/QClipboard>
#include <QtGui/QGuiApplication>

namespace Tele::Secret {
namespace {

using namespace HistoryView;

constexpr auto kMaxFileSize = int64(100 * 1024 * 1024);

[[nodiscard]] OutgoingFile ToOutgoing(
		const Ui::PreparedFile &file,
		bool compress) {
	using Type = Ui::PreparedFile::Type;
	using Info = Ui::PreparedFileInformation;
	auto result = OutgoingFile();
	result.path = file.path;
	result.content = file.content;
	result.name = file.displayName.isEmpty()
		? QFileInfo(file.path).fileName()
		: file.displayName;
	result.caption = TextWithEntities{
		file.caption.text,
		TextUtilities::ConvertTextTagsToEntities(file.caption.tags),
	};
	result.width = file.originalDimensions.width();
	result.height = file.originalDimensions.height();
	result.type = MediaType::Document;
	if (const auto info = file.information.get()) {
		result.mime = info->filemime;
		if (const auto image = std::get_if<Info::Image>(&info->media)) {
			result.image = image->modifications
				? Editor::ImageModified(image->data, image->modifications)
				: image->data;
			if (compress && image->animated) {
				result.type = MediaType::Animation;
			} else if (compress && file.type == Type::Photo) {
				result.type = MediaType::Photo;
			}
		} else if (const auto video = std::get_if<Info::Video>(
				&info->media)) {
			result.image = video->thumbnail;
			result.duration = (video->duration > 0)
				? int(video->duration / 1000)
				: 0;
			if (compress) {
				result.type = video->isGifv
					? MediaType::Animation
					: MediaType::Video;
			}
			if (result.width <= 0 || result.height <= 0) {
				result.width = video->thumbnail.width();
				result.height = video->thumbnail.height();
			}
		} else if (const auto song = std::get_if<Info::Song>(
				&info->media)) {
			result.type = MediaType::Audio;
			result.duration = (song->duration > 0)
				? int(song->duration / 1000)
				: 0;
			result.title = song->title;
			result.performer = song->performer;
		}
	}
	if (result.mime.isEmpty()) {
		result.mime = result.path.isEmpty()
			? Core::MimeTypeForData(result.content).name()
			: Core::MimeTypeForFile(QFileInfo(result.path)).name();
	}
	if (result.name.isEmpty() && result.type == MediaType::Document) {
		result.name = u"file"_q;
	}
	return result;
}

void ObtainBytes(
		not_null<DocumentData*> document,
		Fn<void(QByteArray)> done,
		rpl::lifetime &lifetime) {
	const auto media = document->createMediaView();
	const auto read = [=] {
		auto bytes = media->bytes();
		if (bytes.isEmpty()) {
			const auto &location = document->location(true);
			if (!location.isEmpty() && location.accessEnable()) {
				auto file = QFile(location.name());
				if (file.open(QIODevice::ReadOnly)) {
					bytes = file.readAll();
				}
				location.accessDisable();
			}
		}
		return bytes;
	};
	if (auto bytes = read(); !bytes.isEmpty()) {
		done(std::move(bytes));
		return;
	}
	document->save(document->stickerOrGifOrigin(), QString());
	document->session().downloaderTaskFinished(
	) | rpl::filter([=] {
		return !read().isEmpty();
	}) | rpl::take(1) | rpl::on_next([=] {
		done(read());
	}, lifetime);
}

class SecretWidget final
	: public Window::SectionWidget
	, public HistoryView::WindowListDelegate {
public:
	SecretWidget(
		QWidget *parent,
		not_null<Window::SessionController*> controller,
		not_null<History*> history);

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
		not_null<SecretMemento*> memento);
	bool preventsClose(Fn<void()> &&continueCallback) const override;
	bool pushTabbedSelectorToThirdSection(
		not_null<Data::Thread*> thread,
		const Window::SectionShow &params) override;
	bool returnTabbedSelector() override;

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
	void resizeEvent(QResizeEvent *e) override;
	void paintEvent(QPaintEvent *e) override;
	void showAnimatedHook(
		const Window::SectionSlideParams &params) override;
	void showFinishedHook() override;
	void doSetInnerFocus() override;
	void checkActivation() override;

	void setupTopBar();
	void setupComposeControls();
	void onScroll();
	void updateInnerVisibleArea();
	void updateControlsGeometry();
	void updateAdaptiveLayout();
	void recountChatWidth();
	void scheduleRefresh();
	void refreshRestriction();

	void send();
	void markRead();
	void confirmDelete(std::vector<int64> randomIds);
	void deleteSelected();

	void setupDragArea();
	void chooseAttach(std::optional<bool> overrideSendImagesAsPhotos);
	bool confirmSendingFiles(
		not_null<const QMimeData*> data,
		std::optional<bool> overrideSendImagesAsPhotos,
		const QString &insertTextOnCancel = QString());
	bool confirmSendingFiles(
		Ui::PreparedList &&list,
		const QString &insertTextOnCancel = QString());
	bool confirmSendingFiles(
		QImage &&image,
		QByteArray &&content,
		std::optional<bool> overrideSendImagesAsPhotos,
		const QString &insertTextOnCancel = QString());
	void sendingFilesConfirmed(
		std::shared_ptr<Ui::PreparedBundle> bundle,
		FullReplyTo replyTo);
	void sendVoice(const ComposeControls::VoiceToSend &data);
	void sendChosenDocument(
		not_null<DocumentData*> document,
		TextWithTags caption);
	void sendAnimation(
		not_null<DocumentData*> document,
		TextWithTags caption = TextWithTags());
	void finishSending();
	[[nodiscard]] bool canSendNow() const;
	[[nodiscard]] int64 replyRandomId() const;
	void addMediaActions(
		not_null<Ui::PopupMenu*> menu,
		not_null<HistoryItem*> item);

	[[nodiscard]] Manager *manager() const;
	[[nodiscard]] Chat *chat() const;
	[[nodiscard]] int64 randomIdOf(not_null<const HistoryItem*> item) const;
	[[nodiscard]] std::vector<not_null<HistoryItem*>> items() const;
	[[nodiscard]] Data::MessagesSlice buildSlice(
		Data::MessagePosition aroundId) const;

	const not_null<History*> _history;
	const int _chatId = 0;
	std::shared_ptr<Ui::ChatTheme> _theme;
	object_ptr<TopBarWidget> _topBar;
	object_ptr<Ui::PlainShadow> _topBarShadow;
	std::unique_ptr<Ui::ElasticScroll> _scroll;
	QPointer<ListWidget> _inner;
	std::unique_ptr<ComposeControls> _composeControls;
	rpl::variable<Controls::WriteRestriction> _restriction;
	bool _skipScrollEvent = false;
	bool _choosingAttach = false;

	rpl::event_stream<> _refreshes;
	QString _query;
	bool _refreshScheduled = false;

};

SecretWidget::SecretWidget(
	QWidget *parent,
	not_null<Window::SessionController*> controller,
	not_null<History*> history)
: Window::SectionWidget(parent, controller, history->peer)
, HistoryView::WindowListDelegate(controller)
, _history(history)
, _chatId(ChatIdOf(history->peer->id))
, _topBar(this, controller)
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
		.mode = ComposeControls::Mode::Normal,
		.sendMenuDetails = [] { return SendMenu::Details(); },
		.regularWindow = controller,
		.customPlaceholder = rpl::single(Lower(u"Secret message"_q)),
		.features = {
			.sendAs = false,
			.ttlInfo = true,
			.attachments = true,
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
			.recordMediaMessage = true,
			.emojiOnlyPanel = false,
			.richEditor = false,
		},
	})) {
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

	refreshRestriction();
	setupComposeControls();
	setupDragArea();

	const auto owner = &_history->owner();
	owner->newItemAdded(
	) | rpl::filter([=](not_null<HistoryItem*> item) {
		return (item->history() == _history);
	}) | rpl::on_next([=] {
		scheduleRefresh();
		if (controller->widget()->isActive()) {
			markRead();
		}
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

	if (const auto manager = this->manager()) {
		manager->chatChanges(
		) | rpl::filter(
			rpl::mappers::_1 == _chatId
		) | rpl::on_next([=] {
			if (!chat()) {
				crl::on_main(this, [=] {
					controller->showBackFromStack();
				});
				return;
			}
			refreshRestriction();
		}, lifetime());
	}

	Window::SetupSwipeBackSection(this, _scroll.get(), _inner);
}

Manager *SecretWidget::manager() const {
	return FindManager(&_history->session());
}

Chat *SecretWidget::chat() const {
	const auto manager = this->manager();
	return manager ? manager->find(_chatId) : nullptr;
}

int64 SecretWidget::randomIdOf(not_null<const HistoryItem*> item) const {
	const auto manager = this->manager();
	return manager ? manager->randomIdOf(_chatId, item->id) : 0;
}

void SecretWidget::setupTopBar() {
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
		deleteSelected();
	}, _topBar->lifetime());
	_topBar->clearSelectionRequest(
	) | rpl::on_next([=] {
		_inner->cancelSelection();
	}, _topBar->lifetime());
	_topBar->searchRequest(
	) | rpl::on_next([=] {
		_topBar->toggleSearch(true, anim::type::normal);
	}, _topBar->lifetime());
	_topBar->searchCancelled(
	) | rpl::on_next([=] {
		_topBar->searchClear();
		_topBar->toggleSearch(false, anim::type::normal);
		doSetInnerFocus();
	}, _topBar->lifetime());
	_topBar->searchQuery(
	) | rpl::on_next([=](const QString &query) {
		const auto now = query.trimmed();
		if (_query != now) {
			_query = now;
			_refreshes.fire({});
		}
	}, _topBar->lifetime());

	_topBarShadow->raise();
	controller()->adaptive().value(
	) | rpl::on_next([=] {
		updateAdaptiveLayout();
	}, lifetime());
}

void SecretWidget::refreshRestriction() {
	using Type = Controls::WriteRestrictionType;
	const auto chat = this->chat();
	const auto name = [&] {
		const auto manager = this->manager();
		const auto real = manager
			? manager->realUser(_history->peer->id)
			: nullptr;
		return real ? real->shortName() : _history->peer->shortName();
	}();
	auto text = QString();
	if (!chat) {
		text = Lower(u"The secret chat was deleted."_q);
	} else if (chat->state == ChatState::Requested) {
		text = Lower(u"Accept the invite in the chat menu."_q);
	} else if (chat->state == ChatState::Waiting) {
		text = Lower(u"Waiting for %1 to get online."_q).arg(name);
	} else if (chat->state == ChatState::Discarded) {
		text = Lower(u"The secret chat ended."_q);
	}
	_restriction = text.isEmpty()
		? Controls::WriteRestriction()
		: Controls::WriteRestriction{ .text = text, .type = Type::Rights };
}

void SecretWidget::setupComposeControls() {
	_composeControls->setCurrentDialogsEntryState({
		.key = _history,
		.section = Dialogs::EntryState::Section::History,
	});
	_composeControls->setHistory({
		.history = _history.get(),
		.sendActionFactory = [=] {
			return Api::SendAction(_history);
		},
		.writeRestriction = _restriction.value(),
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
		send();
	}, lifetime());

	_composeControls->sendActionUpdates(
	) | rpl::on_next([=](ComposeControls::SendActionUpdate &&data) {
		if (data.type == Api::SendProgressType::Typing && !data.cancel) {
			if (const auto manager = this->manager()) {
				manager->setTyping(_chatId);
			}
		}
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
			return confirmSendingFiles(
				data,
				std::nullopt,
				Core::ReadMimeText(data));
		}
		return false;
	});

	_composeControls->sendVoiceRequests(
	) | rpl::on_next([=](const ComposeControls::VoiceToSend &data) {
		sendVoice(data);
	}, lifetime());

	_composeControls->attachRequests(
	) | rpl::filter([=] {
		return !_choosingAttach;
	}) | rpl::on_next([=](std::optional<bool> overrideCompress) {
		_choosingAttach = true;
		base::call_delayed(
			st::historyAttach.ripple.hideDuration,
			this,
			[=] { chooseAttach(overrideCompress); });
	}, lifetime());

	_composeControls->setSendAsFileConfirmed(crl::guard(this, [=](
			std::shared_ptr<Ui::PreparedBundle> bundle,
			Api::SendOptions options) {
		sendingFilesConfirmed(
			std::move(bundle),
			_composeControls->replyingToMessage());
	}));

	_composeControls->fileChosen(
	) | rpl::on_next([=](ChatHelpers::FileChosen data) {
		controller()->hideLayer(anim::type::normal);
		sendChosenDocument(data.document, std::move(data.caption));
	}, lifetime());

	_composeControls->photoChosen(
	) | rpl::on_next([=](ChatHelpers::PhotoChosen chosen) {
		controller()->showToast(
			Lower(u"This can't be sent in secret chats yet."_q));
	}, lifetime());

	_composeControls->inlineResultChosen(
	) | rpl::on_next([=](ComposeControls::InlineChosen chosen) {
		const auto document = chosen.result
			? chosen.result->document()
			: nullptr;
		if (document && document->isAnimation()) {
			sendAnimation(document);
		} else {
			controller()->showToast(
				Lower(u"This can't be sent in secret chats yet."_q));
		}
	}, lifetime());

	_composeControls->viewportEvents(
	) | rpl::on_next([=](not_null<QEvent*> e) {
		_scroll->viewportEvent(e);
	}, lifetime());
}

void SecretWidget::send() {
	const auto manager = this->manager();
	const auto chat = this->chat();
	if (!manager || !chat || chat->state != ChatState::Ready) {
		return;
	}
	const auto text = _composeControls->getTextWithAppliedMarkdown();
	auto sending = TextWithEntities{
		text.text,
		TextUtilities::ConvertTextTagsToEntities(text.tags),
	};
	if (sending.text.trimmed().isEmpty()) {
		return;
	}
	const auto reply = _composeControls->replyingToMessage();
	const auto replyTo = (reply.messageId.peer == _history->peer->id)
		? manager->randomIdOf(_chatId, reply.messageId.msg)
		: int64();
	manager->sendText(_chatId, std::move(sending), replyTo);
	_composeControls->clear();
	_composeControls->hidePanelsAnimated();
	_composeControls->focus();
	crl::on_main(this, [=] {
		listScrollTo(_scroll->scrollTopMax());
	});
}

bool SecretWidget::canSendNow() const {
	const auto chat = this->chat();
	if (!chat || chat->state != ChatState::Ready) {
		controller()->showToast(Lower(u"The secret chat isn't ready."_q));
		return false;
	}
	return true;
}

int64 SecretWidget::replyRandomId() const {
	const auto manager = this->manager();
	const auto reply = _composeControls->replyingToMessage();
	return (manager && reply.messageId.peer == _history->peer->id)
		? manager->randomIdOf(_chatId, reply.messageId.msg)
		: int64();
}

void SecretWidget::finishSending() {
	_composeControls->cancelReplyMessage();
	_composeControls->hidePanelsAnimated();
	_composeControls->focus();
	crl::on_main(this, [=] {
		listScrollTo(_scroll->scrollTopMax());
	});
}

void SecretWidget::setupDragArea() {
	const auto filter = [=](not_null<const QMimeData*> data) {
		const auto chat = this->chat();
		return chat
			&& (chat->state == ChatState::Ready)
			&& !_composeControls->isRecording();
	};
	const auto areas = DragArea::SetupDragAreaToContainer(
		this,
		filter,
		nullptr,
		[=] { updateControlsGeometry(); });
	const auto dropped = [=](bool overrideSendImagesAsPhotos) {
		return [=](const QMimeData *data) {
			confirmSendingFiles(data, overrideSendImagesAsPhotos);
			Window::ActivateWindow(controller());
		};
	};
	areas.document->setDroppedCallback(dropped(false));
	areas.photo->setDroppedCallback(dropped(true));
}

void SecretWidget::chooseAttach(
		std::optional<bool> overrideSendImagesAsPhotos) {
	_choosingAttach = false;
	if (!canSendNow()) {
		return;
	}
	const auto filter = (overrideSendImagesAsPhotos == true)
		? FileDialog::PhotoVideoFilesFilter()
		: FileDialog::AllOrImagesFilter();
	FileDialog::GetOpenPaths(this, tr::lng_choose_files(tr::now), filter, crl::guard(this, [=](
			FileDialog::OpenResult &&result) {
		if (result.paths.isEmpty() && result.remoteContent.isEmpty()) {
			return;
		}
		if (!result.remoteContent.isEmpty()) {
			auto read = Images::Read({
				.content = result.remoteContent,
			});
			if (!read.image.isNull() && !read.animated) {
				confirmSendingFiles(
					std::move(read.image),
					std::move(result.remoteContent),
					overrideSendImagesAsPhotos);
			} else if (const auto manager = this->manager()) {
				auto file = OutgoingFile();
				file.content = result.remoteContent;
				file.mime = Core::MimeTypeForData(file.content).name();
				file.name = u"file"_q;
				file.replyTo = replyRandomId();
				manager->sendFile(_chatId, std::move(file));
				finishSending();
			}
		} else {
			const auto premium = controller()->session().user()->isPremium();
			auto list = Storage::PrepareMediaList(
				result.paths,
				st::sendMediaPreviewSize,
				premium);
			list.overrideSendImagesAsPhotos = overrideSendImagesAsPhotos;
			confirmSendingFiles(std::move(list));
		}
	}), nullptr);
}

bool SecretWidget::confirmSendingFiles(
		not_null<const QMimeData*> data,
		std::optional<bool> overrideSendImagesAsPhotos,
		const QString &insertTextOnCancel) {
	const auto hasImage = data->hasImage();
	const auto premium = controller()->session().user()->isPremium();
	if (const auto urls = Core::ReadMimeUrls(data); !urls.empty()) {
		auto list = Storage::PrepareMediaList(
			urls,
			st::sendMediaPreviewSize,
			premium);
		if (list.error != Ui::PreparedList::Error::NonLocalUrl) {
			if (list.error == Ui::PreparedList::Error::None || !hasImage) {
				list.overrideSendImagesAsPhotos = overrideSendImagesAsPhotos;
				confirmSendingFiles(std::move(list), QString());
				return true;
			}
		}
	}
	if (auto read = Core::ReadMimeImage(data)) {
		confirmSendingFiles(
			std::move(read.image),
			std::move(read.content),
			overrideSendImagesAsPhotos,
			insertTextOnCancel);
		return true;
	}
	return false;
}

bool SecretWidget::confirmSendingFiles(
		QImage &&image,
		QByteArray &&content,
		std::optional<bool> overrideSendImagesAsPhotos,
		const QString &insertTextOnCancel) {
	if (image.isNull()) {
		return false;
	}
	auto list = Storage::PrepareMediaFromImage(
		std::move(image),
		std::move(content),
		st::sendMediaPreviewSize);
	list.overrideSendImagesAsPhotos = overrideSendImagesAsPhotos;
	return confirmSendingFiles(std::move(list), insertTextOnCancel);
}

bool SecretWidget::confirmSendingFiles(
		Ui::PreparedList &&list,
		const QString &insertTextOnCancel) {
	using Error = Ui::PreparedList::Error;
	if (!canSendNow()) {
		return false;
	} else if (list.error == Error::TooLargeFile) {
		controller()->showToast(Lower(
			u"Files over 100 MB can't be sent in secret chats."_q));
		return false;
	} else if (list.error != Error::None || list.files.empty()) {
		controller()->showToast(Lower(u"Couldn't read the file."_q));
		return false;
	}
	auto box = Box<SendFilesBox>(
		controller(),
		std::move(list),
		_composeControls->getTextWithAppliedMarkdown(),
		_history->peer,
		Api::SendType::Normal,
		SendMenu::Details());
	box->setReplyTo(_composeControls->replyingToMessage());
	box->setConfirmedCallback(crl::guard(this, [=](
			std::shared_ptr<Ui::PreparedBundle> bundle,
			Api::SendOptions options,
			FullReplyTo replyTo) {
		sendingFilesConfirmed(std::move(bundle), replyTo);
	}));
	box->setCancelledCallback(_composeControls->restoreTextCallback(
		insertTextOnCancel));
	box->takeTextWithTagsRequests(
	) | rpl::on_next([=](TextWithTags &&text) {
		_composeControls->setText(std::move(text));
	}, box->lifetime());
	Window::ActivateWindow(controller());
	controller()->show(std::move(box));
	return true;
}

void SecretWidget::sendingFilesConfirmed(
		std::shared_ptr<Ui::PreparedBundle> bundle,
		FullReplyTo replyTo) {
	const auto manager = this->manager();
	if (!manager || !canSendNow()) {
		return;
	}
	const auto compress = bundle->way.sendImagesAsPhotos();
	auto reply = (replyTo.messageId.peer == _history->peer->id)
		? manager->randomIdOf(_chatId, replyTo.messageId.msg)
		: int64();
	for (auto &group : bundle->groups) {
		for (auto &file : group.list.files) {
			if (file.size > kMaxFileSize) {
				controller()->showToast(Lower(
					u"Files over 100 MB can't be sent in secret chats."_q));
				continue;
			}
			auto outgoing = ToOutgoing(file, compress);
			outgoing.replyTo = std::exchange(reply, int64());
			manager->sendFile(_chatId, std::move(outgoing));
		}
	}
	finishSending();
}

void SecretWidget::sendVoice(const ComposeControls::VoiceToSend &data) {
	const auto manager = this->manager();
	if (!manager || !canSendNow() || data.bytes.isEmpty()) {
		return;
	}
	auto file = OutgoingFile();
	file.content = data.bytes;
	file.duration = int(std::max(data.duration, crl::time(1000)) / 1000);
	file.replyTo = replyRandomId();
	if (data.video) {
		file.type = MediaType::Round;
		file.mime = u"video/mp4"_q;
	} else {
		file.type = MediaType::Voice;
		file.mime = u"audio/ogg"_q;
		file.waveform = documentWaveformEncode5bit(data.waveform);
	}
	manager->sendFile(_chatId, std::move(file));
	finishSending();
}

void SecretWidget::sendChosenDocument(
		not_null<DocumentData*> document,
		TextWithTags caption) {
	const auto manager = this->manager();
	if (!manager || !canSendNow()) {
		return;
	}
	if (document->sticker()) {
		manager->sendSticker(_chatId, document, replyRandomId());
		_composeControls->clearFieldAfterStickerSend();
		finishSending();
	} else if (document->isAnimation()) {
		sendAnimation(document, std::move(caption));
	} else {
		controller()->showToast(
			Lower(u"This can't be sent in secret chats yet."_q));
	}
}

void SecretWidget::sendAnimation(
		not_null<DocumentData*> document,
		TextWithTags caption) {
	if (!canSendNow()) {
		return;
	}
	const auto replyTo = replyRandomId();
	const auto chatId = _chatId;
	const auto session = &_history->session();
	finishSending();
	ObtainBytes(document, crl::guard(this, [=](QByteArray bytes) {
		const auto manager = FindManager(session);
		if (!manager || bytes.isEmpty()) {
			return;
		}
		auto file = OutgoingFile();
		file.content = std::move(bytes);
		file.name = document->filename();
		file.mime = document->mimeString();
		file.type = MediaType::Animation;
		file.width = document->dimensions.width();
		file.height = document->dimensions.height();
		const auto duration = document->duration();
		file.duration = (duration > 0) ? int(duration / 1000) : 0;
		file.caption = TextWithEntities{
			caption.text,
			TextUtilities::ConvertTextTagsToEntities(caption.tags),
		};
		file.replyTo = replyTo;
		manager->sendFile(chatId, std::move(file));
	}), lifetime());
}

void SecretWidget::addMediaActions(
		not_null<Ui::PopupMenu*> menu,
		not_null<HistoryItem*> item) {
	const auto media = item->media();
	const auto manager = this->manager();
	if (!media || !manager || (IsTimedMedia(item) && !CopyProtected())) {
		return;
	}
	const auto chatId = _chatId;
	const auto msgId = item->id;
	const auto itemId = item->fullId();
	const auto session = &_history->session();
	if (const auto photo = media->photo()) {
		if (!manager->ownsPhoto(photo)) {
			return;
		}
		const auto whenLoaded = [=](
				Fn<void(std::shared_ptr<Data::PhotoMedia>)> callback) {
			if (const auto manager = FindManager(session)) {
				manager->loadMedia(chatId, msgId, [=] {
					const auto loaded = photo->activeMediaView();
					if (loaded && loaded->loaded()) {
						callback(loaded);
					}
				});
			}
		};
		menu->addAction(tr::lng_context_save_image(tr::now), [=] {
			whenLoaded([=](std::shared_ptr<Data::PhotoMedia> loaded) {
				FileDialog::GetWritePath(
					Core::App().getFileDialogParent(),
					tr::lng_save_photo(tr::now),
					u"JPEG Image (*.jpg);;"_q + FileDialog::AllFilesFilter(),
					filedialogDefaultName(u"photo"_q, u".jpg"_q),
					crl::guard(session, [=](const QString &result) {
						if (!result.isEmpty()) {
							loaded->saveToFile(result);
						}
					}));
			});
		}, &st::menuIconSaveImage);
		menu->addAction(tr::lng_context_copy_image(tr::now), [=] {
			whenLoaded([](std::shared_ptr<Data::PhotoMedia> loaded) {
				loaded->setToClipboard();
			});
		}, &st::menuIconCopy);
	} else if (const auto document = media->document()) {
		if (!manager->ownsDocument(document)) {
			return;
		}
		menu->addAction(tr::lng_context_save_file(tr::now), [=] {
			if (const auto manager = FindManager(session)) {
				manager->loadMedia(chatId, msgId, [=] {
					DocumentSaveClickHandler::Save(
						itemId,
						document,
						DocumentSaveClickHandler::Mode::ToNewFile);
				});
			}
		}, &st::menuIconDownload);
	}
}

void SecretWidget::markRead() {
	if (const auto manager = this->manager()) {
		manager->markRead(_chatId);
	}
}

void SecretWidget::scheduleRefresh() {
	if (_refreshScheduled) {
		return;
	}
	_refreshScheduled = true;
	crl::on_main(this, [=] {
		_refreshScheduled = false;
		_refreshes.fire({});
	});
}

std::vector<not_null<HistoryItem*>> SecretWidget::items() const {
	auto result = std::vector<not_null<HistoryItem*>>();
	for (const auto &item : _history->clientSideMessages()) {
		if (item->isHistoryEntry() && !item->isBusinessShortcut()) {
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

Data::MessagesSlice SecretWidget::buildSlice(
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
	result.nearestToAround = ((i != end(items)) ? *i : items.back())
		->fullId();
	result.ids.reserve(size);
	for (const auto &item : items) {
		result.ids.push_back(item->fullId());
	}
	return result;
}

void SecretWidget::confirmDelete(std::vector<int64> randomIds) {
	if (randomIds.empty()) {
		return;
	}
	const auto session = &_history->session();
	const auto chatId = _chatId;
	const auto list = _inner;
	controller()->show(Ui::MakeConfirmBox({
		.text = (randomIds.size() == 1)
			? Lower(u"Delete this message for both of you?"_q)
			: Lower(Plural(
				u"Delete %1 message for both of you?"_q,
				u"Delete %1 messages for both of you?"_q,
				int(randomIds.size()))).arg(int(randomIds.size())),
		.confirmed = [=](Fn<void()> &&close) {
			if (const auto manager = FindManager(session)) {
				manager->deleteMessages(chatId, randomIds);
			}
			if (list) {
				list->cancelSelection();
			}
			close();
		},
		.confirmText = tr::lng_box_delete(),
		.confirmStyle = &st::attentionBoxButton,
	}));
}

void SecretWidget::deleteSelected() {
	auto ids = std::vector<int64>();
	for (const auto &item : _inner->getSelectedItems()) {
		if (const auto owner = _history->owner().message(item.msgId)) {
			if (const auto randomId = randomIdOf(owner)) {
				ids.push_back(randomId);
			}
		}
	}
	confirmDelete(std::move(ids));
}

base::unique_qptr<Ui::PopupMenu> SecretWidget::fillMenu(
		const ContextMenuRequest &request) {
	auto result = base::make_unique_q<Ui::PopupMenu>(
		_inner,
		st::popupMenuWithIcons);
	const auto menu = result.get();
	if (request.overSelection && !request.selectedItems.empty()) {
		menu->addAction(
			tr::lng_context_delete_selected(tr::now),
			crl::guard(this, [=] { deleteSelected(); }),
			&st::menuIconDelete);
		menu->addAction(
			tr::lng_context_clear_selection(tr::now),
			crl::guard(this, [=] { _inner->cancelSelection(); }),
			&st::menuIconSelect);
		return result;
	}
	const auto item = request.item;
	if (!item) {
		return result;
	}
	const auto randomId = randomIdOf(item);
	const auto itemId = item->fullId();
	const auto chat = this->chat();
	if (!item->isService()
		&& chat
		&& chat->state == ChatState::Ready) {
		menu->addAction(tr::lng_context_reply_msg(tr::now), crl::guard(this, [=] {
			_composeControls->replyToMessage({ .messageId = itemId });
			_composeControls->focus();
		}), &st::menuIconReply);
	}
	if (request.overSelection && !request.selectedText.empty()) {
		const auto text = request.selectedText;
		menu->addAction(tr::lng_context_copy_selected(tr::now), [=] {
			TextUtilities::SetClipboardText(text);
		}, &st::menuIconCopy);
	} else if (!item->isService() && !item->originalText().empty()) {
		const auto text = item->originalText();
		menu->addAction(tr::lng_context_copy_text(tr::now), [=] {
			TextUtilities::SetClipboardText(TextForMimeData::Rich(
				TextWithEntities(text)));
		}, &st::menuIconCopy);
	}
	if (!item->isService()) {
		addMediaActions(menu, item);
	}
	if (!item->isService()) {
		const auto list = _inner;
		const auto session = &_history->session();
		menu->addAction(tr::lng_context_select_msg(tr::now), [=] {
			if (const auto item = session->data().message(itemId)) {
				if (list) {
					list->selectItemAsGroup(item);
				}
			}
		}, &st::menuIconSelect);
	}
	if (const auto manager = this->manager(); manager && KeepSecretMedia()) {
		const auto message = manager->messageOf(_chatId, item->id);
		if (message
			&& !message->out
			&& !message->note
			&& message->ttl > 0
			&& !message->destroyAt) {
			const auto msgId = item->id;
			menu->addAction(Lower(u"Mark as viewed"_q), crl::guard(this, [=] {
				if (const auto manager = this->manager()) {
					manager->markViewed(_chatId, msgId);
				}
			}), &st::menuIconMarkRead);
		}
	}
	if (randomId) {
		menu->addAction(tr::lng_context_delete_msg(tr::now), crl::guard(this, [=] {
			confirmDelete({ randomId });
		}), &st::menuIconDelete);
	}
	return result;
}

void SecretWidget::updateAdaptiveLayout() {
	_topBarShadow->moveToLeft(
		controller()->adaptive().isOneColumn() ? 0 : st::lineWidth,
		_topBar->height());
}

Dialogs::RowDescriptor SecretWidget::activeChat() const {
	return {
		_history,
		FullMsgId(_history->peer->id, ShowAtUnreadMsgId)
	};
}

QPixmap SecretWidget::grabForShowAnimation(
		const Window::SectionSlideParams &params) {
	_topBar->updateControlsVisibility();
	if (params.withTopBarShadow) _topBarShadow->hide();
	_composeControls->showForGrab();
	auto result = Ui::GrabWidget(this);
	if (params.withTopBarShadow) _topBarShadow->show();
	return result;
}

void SecretWidget::checkActivation() {
	_inner->checkActivation();
	markRead();
}

void SecretWidget::doSetInnerFocus() {
	if (!_topBar->searchSetFocus()) {
		if (Mobile::SkipAutoFocus(
				_composeControls->isEditingMessage()
					|| _composeControls->focused())) {
			_inner->setFocus();
			return;
		}
		_composeControls->focus();
	}
}

bool SecretWidget::showInternal(
		not_null<Window::SectionMemento*> memento,
		const Window::SectionShow &params) {
	if (const auto secret = dynamic_cast<SecretMemento*>(memento.get())) {
		if (secret->history() == _history) {
			_inner->restoreState(secret->list());
			return true;
		}
	}
	return false;
}

void SecretWidget::setInternalState(
		const QRect &geometry,
		not_null<SecretMemento*> memento) {
	setGeometry(geometry);
	Ui::SendPendingMoveResizeEvents(this);
	_inner->restoreState(memento->list());
}

std::shared_ptr<Window::SectionMemento> SecretWidget::createMemento() {
	auto result = std::make_shared<SecretMemento>(_history);
	_inner->saveState(result->list());
	return result;
}

bool SecretWidget::preventsClose(Fn<void()> &&continueCallback) const {
	return _composeControls->preventsClose(std::move(continueCallback));
}

bool SecretWidget::pushTabbedSelectorToThirdSection(
		not_null<Data::Thread*> thread,
		const Window::SectionShow &params) {
	return _composeControls->pushTabbedSelectorToThirdSection(
		thread,
		params);
}

bool SecretWidget::returnTabbedSelector() {
	return _composeControls->returnTabbedSelector();
}

void SecretWidget::resizeEvent(QResizeEvent *e) {
	if (!width() || !height()) {
		return;
	}
	_composeControls->resizeToWidth(width());
	recountChatWidth();
	updateControlsGeometry();
}

void SecretWidget::recountChatWidth() {
	auto layout = (width() < st::adaptiveChatWideWidth)
		? Window::Adaptive::ChatLayout::Normal
		: Window::Adaptive::ChatLayout::Wide;
	controller()->adaptive().setChatLayout(layout);
}

void SecretWidget::updateControlsGeometry() {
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

void SecretWidget::paintEvent(QPaintEvent *e) {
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

void SecretWidget::onScroll() {
	if (_skipScrollEvent) {
		return;
	}
	updateInnerVisibleArea();
}

void SecretWidget::updateInnerVisibleArea() {
	const auto scrollTop = _scroll->scrollTop();
	_inner->setVisibleTopBottom(scrollTop, scrollTop + _scroll->height());
}

void SecretWidget::showAnimatedHook(
		const Window::SectionSlideParams &params) {
	_topBar->setAnimatingMode(true);
	if (params.withTopBarShadow) {
		_topBarShadow->show();
	}
	_composeControls->showStarted();
}

void SecretWidget::showFinishedHook() {
	_topBar->setAnimatingMode(false);
	_composeControls->showFinished();
	_inner->showFinished();
	markRead();
}

bool SecretWidget::floatPlayerHandleWheelEvent(QEvent *e) {
	return _scroll->viewportEvent(e);
}

QRect SecretWidget::floatPlayerAvailableRect() {
	return mapToGlobal(_scroll->geometry());
}

Context SecretWidget::listContext() {
	return Context::History;
}

bool SecretWidget::listScrollTo(int top, bool syntetic) {
	top = std::clamp(top, 0, _scroll->scrollTopMax());
	if (_scroll->scrollTop() == top) {
		updateInnerVisibleArea();
		return false;
	}
	_scroll->scrollToY(top);
	return true;
}

void SecretWidget::listCancelRequest() {
	if (_inner && !_inner->getSelectedIds().empty()) {
		_inner->cancelSelection();
		return;
	} else if (_topBar->searchMode()) {
		_topBar->searchClear();
		_topBar->toggleSearch(false, anim::type::normal);
		doSetInnerFocus();
		return;
	} else if (_composeControls->handleCancelRequest()) {
		return;
	}
	controller()->showBackFromStack();
}

void SecretWidget::listDeleteRequest() {
	deleteSelected();
}

void SecretWidget::listTryProcessKeyInput(not_null<QKeyEvent*> e) {
	_composeControls->tryProcessKeyInput(e);
}

rpl::producer<Data::MessagesSlice> SecretWidget::listSource(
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

bool SecretWidget::listAllowsMultiSelect() {
	return true;
}

bool SecretWidget::listIsItemGoodForSelection(
		not_null<HistoryItem*> item) {
	return !item->isService();
}

bool SecretWidget::listIsLessInOrder(
		not_null<HistoryItem*> first,
		not_null<HistoryItem*> second) {
	return first->id < second->id;
}

void SecretWidget::listSelectionChanged(SelectedItems &&items) {
	auto state = TopBarWidget::SelectedState();
	state.count = items.size();
	state.canDeleteCount = items.size();
	_topBar->showSelected(state);
}

void SecretWidget::listMarkReadTill(not_null<HistoryItem*> item) {
	markRead();
}

void SecretWidget::listMarkContentsRead(
	const base::flat_set<not_null<HistoryItem*>> &items) {
}

MessagesBarData SecretWidget::listMessagesBar(
		const std::vector<not_null<Element*>> &elements,
		bool markLastAsRead) {
	return {};
}

void SecretWidget::listContentRefreshed() {
}

void SecretWidget::listUpdateDateLink(
	ClickHandlerPtr &link,
	not_null<Element*> view) {
}

bool SecretWidget::listElementHideReply(not_null<const Element*> view) {
	return false;
}

bool SecretWidget::listElementShownUnread(not_null<const Element*> view) {
	const auto item = view->data();
	if (!item->out()) {
		return false;
	}
	const auto manager = this->manager();
	return !manager || !manager->outgoingRead(_chatId, item->id);
}

bool SecretWidget::listIsGoodForAroundPosition(
		not_null<const Element*> view) {
	return true;
}

void SecretWidget::listSendBotCommand(
	const QString &command,
	const FullMsgId &context) {
}

void SecretWidget::listSearch(
		const QString &query,
		const FullMsgId &context) {
	controller()->searchMessages(query, Dialogs::Key());
}

void SecretWidget::listHandleViaClick(not_null<UserData*> bot) {
}

not_null<Ui::ChatTheme*> SecretWidget::listChatTheme() {
	return _theme.get();
}

CopyRestrictionType SecretWidget::listCopyRestrictionType(
		HistoryItem *item) {
	if (item || CopyProtected()) {
		return CopyRestrictionType::None;
	}
	const auto pressed = ClickHandler::getPressed();
	const auto file = dynamic_cast<FileClickHandler*>(pressed.get());
	const auto context = file
		? _history->owner().message(file->context())
		: nullptr;
	return (context && IsTimedMedia(context))
		? CopyRestrictionType::User
		: CopyRestrictionType::None;
}

CopyRestrictionType SecretWidget::listCopyMediaRestrictionType(
		not_null<HistoryItem*> item) {
	return (IsTimedMedia(item) && !CopyProtected())
		? CopyRestrictionType::User
		: CopyRestrictionType::None;
}

CopyRestrictionType SecretWidget::listSelectRestrictionType() {
	return CopyRestrictionType::None;
}

auto SecretWidget::listAllowedReactionsValue()
-> rpl::producer<Data::AllowedReactions> {
	return rpl::single(Data::AllowedReactions());
}

void SecretWidget::listShowPremiumToast(
	not_null<DocumentData*> document) {
}

void SecretWidget::listOpenPhoto(
		not_null<PhotoData*> photo,
		FullMsgId context) {
	if (const auto item = _history->owner().message(context)) {
		if (const auto media = item->media(); media && media->ttlSeconds()) {
			ShowHoldViewer(controller(), item);
			return;
		}
	}
	controller()->openPhoto(photo, { .id = context });
}

void SecretWidget::listOpenDocument(
		not_null<DocumentData*> document,
		FullMsgId context,
		bool showInMediaView) {
	if (const auto item = _history->owner().message(context)) {
		if (const auto media = item->media(); media && media->ttlSeconds()) {
			ShowHoldViewer(controller(), item);
			return;
		} else if (document->isVideoFile()) {
			if (const auto manager = this->manager()) {
				manager->viewed(_chatId, item->id);
			}
		}
	}
	controller()->openDocument(document, showInMediaView, { .id = context });
}

void SecretWidget::listPaintEmpty(
	QPainter &p,
	const Ui::ChatPaintContext &context) {
}

QString SecretWidget::listElementAuthorRank(not_null<const Element*> view) {
	return {};
}

bool SecretWidget::listElementHideTopicButton(
		not_null<const Element*> view) {
	return true;
}

History *SecretWidget::listTranslateHistory() {
	return nullptr;
}

void SecretWidget::listAddTranslatedItems(
	not_null<TranslateTracker*> tracker) {
}

bool SecretWidget::listAllowsDragForward() {
	return false;
}

Ui::ElasticScroll *SecretWidget::listScrollArea() const {
	return _scroll.get();
}

bool SecretWidget::listThanosEffectEnabled() const {
	return false;
}

} // namespace

SecretMemento::SecretMemento(not_null<History*> history)
: _history(history) {
}

object_ptr<Window::SectionWidget> SecretMemento::createWidget(
		QWidget *parent,
		not_null<Window::SessionController*> controller,
		Window::Column column,
		const QRect &geometry) {
	if (column == Window::Column::Third) {
		return nullptr;
	}
	auto result = object_ptr<SecretWidget>(parent, controller, _history);
	result->setInternalState(geometry, this);
	return result;
}

base::unique_qptr<Ui::PopupMenu> ContextMenu(
		not_null<HistoryView::ListWidget*> list,
		const HistoryView::ContextMenuRequest &request) {
	const auto widget = dynamic_cast<SecretWidget*>(list->delegate().get());
	return widget ? widget->fillMenu(request) : nullptr;
}

} // namespace Tele::Secret
