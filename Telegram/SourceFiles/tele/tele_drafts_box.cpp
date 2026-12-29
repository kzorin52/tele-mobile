#include "tele/tele_drafts_box.h"

#include "api/api_common.h"
#include "apiwrap.h"
#include "boxes/peer_list_box.h"
#include "chat_helpers/compose/compose_show.h"
#include "data/data_changes.h"
#include "data/data_channel.h"
#include "data/data_chat_participant_status.h"
#include "data/data_peer.h"
#include "data/data_premium_limits.h"
#include "data/data_session.h"
#include "data/data_thread.h"
#include "history/history.h"
#include "history/history_item.h"
#include "history/view/history_view_schedule_box.h"
#include "iv/editor/iv_editor_session.h"
#include "iv/iv_rich_message_serializer.h"
#include "iv/iv_rich_page.h"
#include "lang/lang_keys.h"
#include "main/main_session.h"
#include "main/session/send_as_peers.h"
#include "mainwidget.h"
#include "menu/menu_send.h"
#include "storage/localimageloader.h"
#include "storage/storage_media_prepare.h"
#include "tele/tele_docked_media.h"
#include "tele/tele_drafts.h"
#include "tele/tele_drafts_compose.h"
#include "tele/tele_drafts_section.h"
#include "tele/tele_gif_video.h"
#include "tele/tele_lowercase.h"
#include "tele/tele_notices.h"
#include "tele/tele_translations.h"
#include "ui/boxes/confirm_box.h"
#include "ui/chat/attach/attach_prepare.h"
#include "ui/layers/generic_box.h"
#include "ui/text/text_utilities.h"
#include "ui/toast/toast.h"
#include "ui/vertical_list.h"
#include "ui/widgets/checkbox.h"
#include "ui/widgets/fields/input_field.h"
#include "ui/widgets/labels.h"
#include "ui/wrap/vertical_layout.h"
#include "window/window_peer_menu.h"
#include "window/window_session_controller.h"
#include "styles/style_boxes.h"
#include "styles/style_chat_helpers.h"
#include "styles/style_layers.h"

namespace Tele {
namespace {

constexpr auto kPreviewLength = 1024;

[[nodiscard]] QString Flatten(QString text) {
	for (auto &ch : text) {
		if (ch == QChar('\n')
			|| ch == QChar::LineSeparator
			|| ch == QChar::ParagraphSeparator) {
			ch = QChar(' ');
		}
	}
	return text.simplified();
}

void AddInfoLine(
		not_null<Ui::VerticalLayout*> container,
		const QString &text) {
	container->add(
		object_ptr<Ui::FlatLabel>(
			container,
			text,
			st::boxDividerLabel),
		st::boxRowPadding);
}

[[nodiscard]] QString ReplyText(
		not_null<Main::Session*> session,
		const FullReplyTo &reply) {
	if (!reply.quote.empty()) {
		return Flatten(reply.quote.text.left(kPreviewLength));
	} else if (const auto item = session->data().message(reply.messageId)) {
		const auto text = Flatten(item->originalText().text.left(
			kPreviewLength));
		return text.isEmpty() ? Lower(u"a message"_q) : text;
	}
	return Lower(u"a message"_q);
}

[[nodiscard]] QString WebPageText(const Data::WebPageDraft &webpage) {
	if (webpage.removed) {
		return Lower(u"Link preview: off"_q);
	} else if (!webpage.url.isEmpty()) {
		return Lower(u"Link preview: %1"_q).arg(webpage.url);
	}
	return QString();
}

[[nodiscard]] QString FilesLine(const SavedDraft &draft) {
	auto names = QStringList();
	for (const auto &file : draft.files) {
		names.push_back(DraftsStore::ViewEdited(file)
			? Lower(u"%1 (edited)"_q).arg(file.name)
			: file.name);
	}
	return Lower(u"Files: %1"_q).arg(names.join(u", "_q));
}

[[nodiscard]] Ui::PreparedList PrepareDraftList(
		const QStringList &paths,
		bool premium) {
	auto result = Ui::PreparedList();
	const auto chunk = Ui::MaxAlbumItems();
	for (auto from = 0; from < paths.size(); from += chunk) {
		auto part = Storage::PrepareMediaList(
			paths.mid(from, chunk),
			st::sendMediaPreviewSize,
			premium);
		if (part.error != Ui::PreparedList::Error::None) {
			return part;
		}
		for (auto &file : part.files) {
			result.files.push_back(std::move(file));
		}
	}
	return result;
}

bool SendDraftFiles(
		std::shared_ptr<ChatHelpers::Show> show,
		const SavedDraft &draft,
		const QStringList &paths,
		const QStringList &covers,
		Api::SendAction action) {
	const auto session = &show->session();
	const auto peer = action.history->peer;
	auto list = PrepareDraftList(paths, session->premium());
	if (Data::ShowSendError(show, peer, list, std::nullopt)) {
		return false;
	} else if (list.files.size() != draft.files.size()) {
		ShowTeleToast(show, tr::lng_send_media_invalid_files(tr::now));
		return false;
	}
	const auto way = Ui::SendFilesWay::FromSerialized(
		draft.filesWay
	).value_or(Ui::SendFilesWay());
	const auto sideLimit = PhotoSideLimit(way.sendLargePhotos());
	for (auto i = 0; i != int(list.files.size()); ++i) {
		auto &file = list.files[i];
		const auto &saved = draft.files[i];
		if (saved.type == int32(Ui::PreparedFile::Type::Video)
			&& file.type != Ui::PreparedFile::Type::Video
			&& file.information
			&& v::is<Ui::PreparedFileInformation::Image>(
				file.information->media)) {
			ToggleSendAsGif(file, show);
		}
		DockedApplyVideoState(
			file,
			saved.modifications,
			(i < covers.size()) ? covers[i] : QString(),
			sideLimit);
	}
	Storage::ApplyModifications(list, false);
	const auto compress = way.sendImagesAsPhotos();
	const auto broadcast = peer->asBroadcast();
	const auto price = (draft.price > 0
		&& broadcast
		&& broadcast->canPostPaidMedia()
		&& list.canChangePrice(way.groupFiles() && compress, compress))
		? draft.price
		: uint64();
	auto perFile = false;
	for (auto i = 0; i != int(list.files.size()); ++i) {
		list.files[i].spoiler = draft.files[i].spoiler && !price;
		list.files[i].sendLargePhotos = way.sendLargePhotos();
		list.files[i].caption = draft.files[i].caption;
		list.files[i].ttlSeconds = way.sendImagesAsPhotos()
			? draft.files[i].ttl
			: 0;
		perFile = perFile || !draft.files[i].caption.text.isEmpty();
	}
	auto groupsWay = way;
	if (ranges::any_of(list.files, &Ui::PreparedFile::ttlSeconds)) {
		groupsWay.setGroupFiles(false);
	}
	auto bundle = Ui::PrepareFilesBundle(
		Ui::DivideByGroups(std::move(list), groupsWay, false),
		way,
		false);
	if (Data::ShowSendError(show, peer, *bundle)) {
		return false;
	}
	auto caption = draft.text;
	const auto limit = Data::PremiumLimits(session).captionLengthCurrent();
	if (caption.text.size() > limit) {
		auto message = Api::MessageToSend(action);
		message.textWithTags = base::take(caption);
		message.webPage = draft.webpage;
		session->api().sendMessage(std::move(message));
	}
	if (!bundle->groups.empty()) {
		auto &group = perFile
			? bundle->groups.front()
			: bundle->groups.back();
		auto &files = group.list.files;
		if (!files.empty()) {
			auto &captioned = (perFile
				|| group.type == Ui::AlbumType::PhotoVideo)
				? files.front()
				: files.back();
			if ((!captioned.isSticker() || way.sendImagesAsPhotos())
				&& !caption.text.isEmpty()) {
				captioned.caption = std::move(caption);
			}
		}
	}
	action.options.invertCaption = draft.invertCaption;
	action.options.price = price;
	const auto type = way.sendImagesAsPhotos()
		? SendMediaType::Photo
		: SendMediaType::File;
	for (auto &group : bundle->groups) {
		const auto album = (group.type != Ui::AlbumType::None)
			? std::make_shared<SendingAlbum>()
			: nullptr;
		session->api().sendFiles(std::move(group.list), type, album, action);
	}
	return true;
}

bool SendDraft(
		not_null<Window::SessionController*> controller,
		uint64 id,
		DraftsThread target,
		Api::SendOptions options,
		Fn<void()> sent) {
	const auto session = &controller->session();
	const auto draft = Drafts(session).find(id);
	const auto thread = ResolveDraftsThread(session, target);
	if (!draft || !thread) {
		ShowTeleToast(controller, Lower(u"This chat is unavailable."_q));
		return false;
	}
	const auto peer = thread->peer();
	const auto files = !draft->files.empty();
	if (peer->starsPerMessageChecked() > 0) {
		ShowTeleToast(controller, Lower(
			u"This chat charges for messages, send the draft from the "
			"chat itself."_q));
		return false;
	} else if (files
		? !Data::CanSendAnyOf(thread, Data::FilesSendRestrictions())
		: !Data::CanSendTexts(thread)) {
		ShowTeleToast(controller, Lower(
			u"You can't send this to the chat."_q));
		return false;
	} else if (Drafts(session).broken(*draft)) {
		ShowTeleToast(controller, Lower(draft->files.empty()
			? u"This rich message draft can't be read."_q
			: u"Some files of this draft are missing."_q));
		return false;
	}
	if (session->sendAsPeers().chosen(peer)) {
		options.sendAs = session->sendAsPeers().resolveChosen(peer);
	}
	auto action = Api::SendAction(thread, options);
	action.clearDraft = false;
	action.replyTo.monoforumPeerId = thread->monoforumPeerId();
	if (draft->thread == target && draft->reply.replying()) {
		action.replyTo.messageId = draft->reply.messageId;
		action.replyTo.quote = draft->reply.quote;
		action.replyTo.quoteOffset = draft->reply.quoteOffset;
		action.replyTo.storyId = draft->reply.storyId;
		action.replyTo.todoItemId = draft->reply.todoItemId;
		action.replyTo.pollOption = draft->reply.pollOption;
	}
	if (const auto page = draft->rich) {
		if (!session->premium() && Iv::RichPageUsesPremiumFormatting(*page)) {
			Iv::Editor::ShowRichMessagesPremiumToast(controller->uiShow());
			return false;
		}
		const auto serialized = Iv::SerializeInputRichMessage(
			session,
			*page,
			Iv::SerializeInputRichMessageMode::FinalSubmit);
		using Status = Iv::SerializeInputRichMessageStatus;
		if (serialized.status != Status::Success || !serialized.value) {
			ShowTeleToast(
				controller,
				((serialized.status == Status::EmptyContent)
					? tr::lng_article_submit_empty(tr::now)
					: tr::lng_attach_failed(tr::now)));
			return false;
		}
		session->api().sendRichMessage(
			page,
			Iv::FlattenRichPageSummary(page),
			*serialized.value,
			action);
		sent();
		return true;
	} else if (!files) {
		auto message = Api::MessageToSend(action);
		message.textWithTags = draft->text;
		message.webPage = draft->webpage;
		session->api().sendMessage(std::move(message));
		sent();
		return true;
	}
	const auto copy = *draft;
	auto exported = copy.files;
	auto coverAt = std::vector<int>();
	for (const auto &file : copy.files) {
		const auto cover = SavedDraftFile{
			.name = u"cover.png"_q,
			.stored = file.cover,
		};
		if (!file.cover.isEmpty() && !Drafts(session).fileMissing(cover)) {
			coverAt.push_back(int(exported.size()));
			exported.push_back(cover);
		} else {
			coverAt.push_back(-1);
		}
	}
	const auto count = int(exported.size());
	const auto show = controller->uiShow();
	Drafts(session).exportFiles(exported, crl::guard(controller, [=](
			QStringList all) {
		if (all.size() != count) {
			ShowTeleToast(controller, Lower(
				u"Couldn't read the files of this draft."_q));
			return;
		}
		const auto paths = all.mid(0, int(copy.files.size()));
		auto covers = QStringList();
		for (const auto index : coverAt) {
			covers.push_back((index >= 0) ? all[index] : QString());
		}
		if (SendDraftFiles(show, copy, paths, covers, action)) {
			sent();
		}
	}));
	return true;
}

void RenameDraftBox(
		not_null<Ui::GenericBox*> box,
		not_null<Main::Session*> session,
		uint64 id) {
	const auto draft = Drafts(session).find(id);
	box->setTitle(rpl::single(Lower(u"Draft name"_q)));
	const auto field = box->addRow(object_ptr<Ui::InputField>(
		box,
		st::defaultInputField,
		rpl::single(Lower(u"Name"_q)),
		draft ? draft->name : QString()));
	box->setFocusCallback([=] {
		field->setFocusFast();
	});
	const auto save = [=] {
		if (const auto current = Drafts(session).find(id)) {
			auto copy = *current;
			copy.name = field->getLastText().trimmed();
			Drafts(session).update(std::move(copy));
		}
		box->closeBox();
	};
	field->submits() | rpl::on_next(save, field->lifetime());
	box->addButton(tr::lng_settings_save(), save);
	box->addButton(tr::lng_cancel(), [=] { box->closeBox(); });
}

void SendDraftsBox(
		not_null<Ui::GenericBox*> box,
		not_null<Window::SessionController*> controller,
		std::vector<uint64> ids,
		DraftsThread target,
		Fn<void()> done) {
	const auto session = &controller->session();
	const auto thread = ResolveDraftsThread(session, target);
	auto drafts = std::vector<SavedDraft>();
	for (const auto id : ids) {
		if (const auto draft = Drafts(session).find(id)) {
			drafts.push_back(*draft);
		}
	}
	ranges::sort(drafts, ranges::less(), &SavedDraft::edited);
	box->setWidth(st::boxWideWidth);
	box->setTitle(rpl::single((drafts.size() > 1)
		? Lower(Plural(
			u"Send %1 draft"_q,
			u"Send %1 drafts"_q,
			int(drafts.size()))).arg(drafts.size())
		: Lower(u"Send draft"_q)));
	const auto container = box->verticalLayout();
	if (drafts.empty() || !thread) {
		AddInfoLine(container, Lower(u"This chat is unavailable."_q));
		box->addButton(tr::lng_close(), [=] { box->closeBox(); });
		return;
	}
	AddInfoLine(
		container,
		Lower(u"To: %1"_q).arg(DraftsThreadName(session, target)));
	if (drafts.size() == 1) {
		const auto &draft = drafts.front();
		if (draft.thread == target && draft.reply.replying()) {
			AddInfoLine(
				container,
				Lower(u"Reply to: %1"_q).arg(ReplyText(session, draft.reply)));
		}
		if (const auto webpage = WebPageText(draft.webpage)
			; !webpage.isEmpty()) {
			AddInfoLine(container, webpage);
		}
		if (draft.rich) {
			AddInfoLine(container, Lower(u"Rich message"_q));
		}
		if (!draft.files.empty()) {
			AddInfoLine(container, FilesLine(draft));
			if (Drafts(session).broken(draft)) {
				AddInfoLine(
					container,
					Lower(u"Some files are missing, the draft can't be "
						"sent."_q));
			}
		}
		Ui::AddSkip(container);
		Ui::AddDivider(container);
		Ui::AddSkip(container);
		const auto text = container->add(
			object_ptr<Ui::FlatLabel>(container, st::boxLabel),
			st::boxRowPadding);
		text->setMarkedText(TextWithEntities{
			draft.text.text,
			TextUtilities::ConvertTextTagsToEntities(draft.text.tags),
		});
		text->setSelectable(true);
	} else {
		AddInfoLine(
			container,
			Lower(u"They go out one by one, oldest first."_q));
	}
	Ui::AddSkip(container);
	Ui::AddDivider(container);
	Ui::AddSkip(container);

	const auto peer = thread->peer();
	const auto silent = peer->isSelf()
		? nullptr
		: container->add(
			object_ptr<Ui::Checkbox>(
				container,
				Lower(u"Send without sound"_q),
				false,
				st::defaultBoxCheckbox),
			st::boxRowPadding);
	if (silent) {
		Ui::AddSkip(container);
	}
	const auto remove = container->add(
		object_ptr<Ui::Checkbox>(
			container,
			Lower((drafts.size() > 1)
				? u"Delete the drafts after sending"_q
				: u"Delete the draft after sending"_q),
			true,
			st::defaultBoxCheckbox),
		st::boxRowPadding);

	auto ordered = std::vector<uint64>();
	for (const auto &draft : drafts) {
		ordered.push_back(draft.id);
	}
	const auto send = [=](Api::SendOptions options) {
		options.silent = options.silent || (silent && silent->checked());
		const auto deleting = remove->checked();
		auto any = false;
		for (const auto id : ordered) {
			const auto sent = [=] {
				if (deleting) {
					Drafts(session).remove(id);
				}
			};
			if (SendDraft(controller, id, target, options, sent)) {
				any = true;
			}
		}
		if (any) {
			if (done) {
				done();
			}
			box->closeBox();
		}
	};
	box->addButton(rpl::single(Lower(u"Send"_q)), [=] {
		send({});
	});
	box->addButton(rpl::single(Lower(u"Schedule"_q)), [=] {
		const auto details = SendMenu::Details{
			.type = (peer->isSelf()
				? SendMenu::Type::Reminder
				: SendMenu::Type::Scheduled),
			.barePeerId = peer->id.value,
		};
		controller->show(HistoryView::PrepareScheduleBox(
			box,
			controller->uiShow(),
			details,
			send));
	});
	box->addButton(tr::lng_cancel(), [=] { box->closeBox(); });
}

class ChatsController final : public PeerListController {
public:
	explicit ChatsController(
		not_null<Window::SessionController*> window);

	Main::Session &session() const override;
	void prepare() override;
	void rowClicked(not_null<PeerListRow*> row) override;

private:
	class Row final : public PeerListRow {
	public:
		Row(
			not_null<PeerData*> peer,
			PeerListRowId id,
			DraftsThread thread,
			QString name)
		: PeerListRow(peer, id)
		, _thread(thread)
		, _name(std::move(name)) {
		}

		QString generateName() override {
			return _name;
		}
		QString generateShortName() override {
			return _name;
		}
		[[nodiscard]] DraftsThread thread() const {
			return _thread;
		}

	private:
		DraftsThread _thread;
		QString _name;

	};

	void refreshRows();

	const not_null<Window::SessionController*> _window;

};

ChatsController::ChatsController(
	not_null<Window::SessionController*> window)
: _window(window) {
}

Main::Session &ChatsController::session() const {
	return _window->session();
}

void ChatsController::prepare() {
	delegate()->peerListSetTitle(rpl::single(Lower(u"Saved drafts"_q)));
	refreshRows();
	Drafts(&session()).changes(
	) | rpl::on_next([=] {
		refreshRows();
	}, lifetime());
}

void ChatsController::refreshRows() {
	const auto session = &this->session();
	for (auto i = delegate()->peerListFullRowsCount(); i != 0;) {
		delegate()->peerListRemoveRow(delegate()->peerListRowAt(--i));
	}
	struct Counts {
		int saved = 0;
		int discarded = 0;
		TimeId edited = 0;
	};
	auto threads = base::flat_map<DraftsThread, Counts>();
	for (const auto &draft : Drafts(session).list()) {
		auto &counts = threads[draft.thread];
		++(draft.discarded ? counts.discarded : counts.saved);
		counts.edited = std::max(counts.edited, draft.edited);
	}
	auto ordered = std::vector<std::pair<DraftsThread, Counts>>();
	for (const auto &[thread, counts] : threads) {
		ordered.emplace_back(thread, counts);
	}
	ranges::sort(ordered, ranges::greater(), [](const auto &pair) {
		return pair.second.edited;
	});
	auto id = PeerListRowId();
	for (const auto &[thread, counts] : ordered) {
		const auto peer = session->data().peerLoaded(thread.peer);
		if (!peer) {
			continue;
		}
		auto row = std::make_unique<Row>(
			peer,
			++id,
			thread,
			DraftsThreadName(session, thread));
		auto status = QStringList();
		if (counts.saved) {
			status.push_back(Lower(Plural(
				u"%1 draft"_q,
				u"%1 drafts"_q,
				counts.saved)).arg(counts.saved));
		}
		if (counts.discarded) {
			status.push_back(Lower(Plural(
				u"%1 discarded"_q,
				u"%1 discarded"_q,
				counts.discarded)).arg(counts.discarded));
		}
		row->setCustomStatus(status.join(u", "_q));
		delegate()->peerListAppendRow(std::move(row));
	}
	setDescriptionText(!id
		? Lower(u"No saved drafts yet, save one with Ctrl+S or a "
			"right-click on the send button."_q)
		: QString());
	delegate()->peerListRefreshRows();
}

void ChatsController::rowClicked(not_null<PeerListRow*> row) {
	const auto thread = static_cast<Row*>(row.get())->thread();
	const auto window = _window;
	crl::on_main(window, [=] {
		window->hideLayer();
		ShowDraftsSection(window, thread);
	});
}

} // namespace

void ShowSendDraftsBox(
		not_null<Window::SessionController*> controller,
		std::vector<uint64> ids,
		DraftsThread target,
		Fn<void()> done) {
	controller->show(Box(
		SendDraftsBox,
		controller,
		std::move(ids),
		target,
		std::move(done)));
}

void ShowSendDraftElsewhere(
		not_null<Window::SessionController*> controller,
		uint64 id) {
	const auto chosen = std::make_shared<DraftsThread>();
	Window::ShowChooseRecipientBox(
		controller,
		[=](not_null<Data::Thread*> thread) {
			*chosen = DraftsThread::From(thread);
			return true;
		},
		rpl::single(Lower(u"Send draft to"_q)),
		[=] {
			if (*chosen) {
				ShowSendDraftsBox(controller, { id }, *chosen);
			}
		});
}

void ShowRenameDraftBox(
		not_null<Window::SessionController*> controller,
		uint64 id) {
	controller->show(Box(RenameDraftBox, &controller->session(), id));
}

void ConfirmDeleteDrafts(
		not_null<Window::SessionController*> controller,
		std::vector<uint64> ids,
		Fn<void()> done) {
	const auto session = &controller->session();
	controller->show(Ui::MakeConfirmBox({
		.text = ((ids.size() > 1)
			? Lower(Plural(
				u"Delete %1 draft?"_q,
				u"Delete %1 drafts?"_q,
				int(ids.size()))).arg(ids.size())
			: Lower(u"Delete this draft?"_q)),
		.confirmed = [=](Fn<void()> close) {
			for (const auto id : ids) {
				Drafts(session).remove(id);
			}
			if (done) {
				done();
			}
			close();
		},
		.confirmText = Lower(u"Delete"_q),
		.confirmStyle = &st::attentionBoxButton,
	}));
}

void EditDraft(
		not_null<Window::SessionController*> controller,
		uint64 id) {
	const auto session = &controller->session();
	const auto draft = Drafts(session).find(id);
	if (!draft) {
		return;
	}
	const auto copy = *draft;
	if (!ResolveDraftsThread(session, copy.thread)) {
		ShowTeleToast(controller, Lower(u"This chat is unavailable."_q));
		return;
	}
	StartDraftEditing(session, copy.thread, copy.id);
	if (!LoadDraftIntoField(controller, copy, false)) {
		Drafts(session).stopEditing(copy.thread);
		return;
	}
	if (copy.files.empty()) {
		return;
	}
	auto files = std::vector<SavedDraftFile>();
	for (const auto &file : copy.files) {
		if (!Drafts(session).fileMissing(file)) {
			files.push_back(file);
		}
	}
	if (files.size() != copy.files.size()) {
		ShowTeleToast(controller, Lower(
			u"Some files of this draft are missing."_q));
	}
	if (files.empty()) {
		return;
	} else if (DockedLoadDraft(session, copy)) {
		if (const auto thread = ResolveDraftsThread(session, copy.thread)) {
			controller->showThread(
				thread,
				ShowAtTheEndMsgId,
				Window::SectionShow::Way::ClearStack);
		}
		return;
	}
	auto exported = files;
	auto coverAt = std::vector<int>();
	for (const auto &file : files) {
		const auto cover = SavedDraftFile{
			.name = u"cover.png"_q,
			.stored = file.cover,
		};
		if (!file.cover.isEmpty() && !Drafts(session).fileMissing(cover)) {
			coverAt.push_back(int(exported.size()));
			exported.push_back(cover);
		} else {
			coverAt.push_back(-1);
		}
	}
	const auto count = int(exported.size());
	Drafts(session).exportFiles(exported, crl::guard(controller, [=](
			QStringList all) {
		const auto thread = ResolveDraftsThread(session, copy.thread);
		if (all.size() != count || !thread) {
			ShowTeleToast(controller, Lower(
				u"Couldn't read the files of this draft."_q));
			return;
		}
		const auto paths = all.mid(0, int(files.size()));
		for (auto i = 0; i != int(files.size()); ++i) {
			Drafts(session).rememberExportedEdits(
				paths[i],
				files[i],
				(coverAt[i] >= 0) ? all[coverAt[i]] : QString());
		}
		controller->content()->sendPaths(thread, paths);
	}));
}

void RestoreDraft(
		not_null<Window::SessionController*> controller,
		uint64 id) {
	const auto session = &controller->session();
	const auto draft = Drafts(session).find(id);
	if (!draft) {
		return;
	}
	const auto copy = *draft;
	if (copy.files.empty()) {
		if (LoadDraftIntoField(controller, copy, true)) {
			Drafts(session).remove(copy.id);
		}
		return;
	} else if (!DockedRestoreDraft(session, copy)) {
		KeepDraft(session, copy.id);
		ShowTeleToast(controller, Lower(u"Kept in saved drafts."_q));
		return;
	} else if (!copy.text.text.isEmpty()) {
		LoadDraftIntoField(controller, copy, true);
	}
	Drafts(session).remove(copy.id);
	if (const auto thread = ResolveDraftsThread(session, copy.thread)) {
		controller->showThread(
			thread,
			ShowAtTheEndMsgId,
			Window::SectionShow::Way::ClearStack);
	}
}

void KeepDraft(not_null<Main::Session*> session, uint64 id) {
	if (const auto draft = Drafts(session).find(id)) {
		auto copy = *draft;
		copy.discarded = false;
		Drafts(session).update(std::move(copy));
	}
}

void ShowAllDraftsBox(not_null<Window::SessionController*> controller) {
	auto init = [=](not_null<PeerListBox*> box) {
		box->addButton(tr::lng_close(), [=] { box->closeBox(); });
	};
	controller->show(Box<PeerListBox>(
		std::make_unique<ChatsController>(controller),
		std::move(init)));
}

void ShowDraftSavedToast(
		std::shared_ptr<ChatHelpers::Show> show,
		DraftsThread thread,
		bool updated) {
	auto text = TextWithEntities{ Lower(updated
		? u"Draft updated. "_q
		: u"Saved as draft. "_q) };
	text.append(Ui::Text::Link(Lower(u"Open"_q)));
	const auto weak = std::weak_ptr<ChatHelpers::Show>(show);
	ShowTeleToast(show, {
		.text = std::move(text),
		.filter = [=](const ClickHandlerPtr &, Qt::MouseButton button) {
			if (button != Qt::LeftButton) {
				return false;
			} else if (const auto strong = weak.lock()) {
				if (const auto window = strong->resolveWindow()) {
					ShowDraftsSection(window, thread);
				}
			}
			return true;
		},
		.duration = 3 * crl::time(1000),
	});
}

bool LoadDraftIntoField(
		not_null<Window::SessionController*> controller,
		const SavedDraft &draft,
		bool noteReplaced) {
	const auto session = &controller->session();
	const auto thread = ResolveDraftsThread(session, draft.thread);
	if (!thread) {
		ShowTeleToast(controller, Lower(u"This chat is unavailable."_q));
		return false;
	}
	const auto history = thread->owningHistory();
	const auto reply = NormalizeDraftReply(draft.reply, draft.thread);
	if (noteReplaced) {
		NoteLocalDraftReplace(
			history,
			reply.topicRootId,
			reply.monoforumPeerId,
			&draft.text);
	}
	if (draft.rich) {
		history->setLocalDraft(std::make_unique<Data::Draft>(
			TextWithTags(),
			reply,
			SuggestOptions(),
			MessageCursor(),
			Data::WebPageDraft()));
		auto rich = Data::Draft(
			TextWithTags(),
			reply,
			SuggestOptions(),
			MessageCursor(),
			Data::WebPageDraft());
		rich.richMessage = draft.rich;
		rich.richMessageSummary = Iv::FlattenRichPageSummary(draft.rich);
		history->createCloudDraft(
			reply.topicRootId,
			reply.monoforumPeerId,
			&rich);
	} else {
		const auto size = int(draft.text.text.size());
		history->setLocalDraft(std::make_unique<Data::Draft>(
			draft.text,
			reply,
			SuggestOptions(),
			MessageCursor{ size, size, Ui::kQFixedMax },
			draft.webpage));
		const auto cloud = history->cloudDraft(
			reply.topicRootId,
			reply.monoforumPeerId);
		if (!noteReplaced && cloud && cloud->hasRichMessage()) {
			history->clearCloudDraft(
				reply.topicRootId,
				reply.monoforumPeerId);
		}
	}
	history->clearLocalEditDraft(reply.topicRootId, reply.monoforumPeerId);
	session->changes().entryUpdated(
		thread,
		Data::EntryUpdate::Flag::LocalDraftSet);
	return true;
}

} // namespace Tele
