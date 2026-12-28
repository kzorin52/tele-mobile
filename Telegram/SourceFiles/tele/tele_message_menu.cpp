#include "tele/scripting/tele_script_hooks.h"
#include "tele/scripting/tele_script_quick.h"
#include "tele/tele_message_menu.h"

#include "data/data_document.h"
#include "data/data_media_types.h"
#include "data/data_peer.h"
#include "data/stickers/data_custom_emoji.h"
#include "history/history.h"
#include "history/history_item.h"
#include "history/view/history_view_cursor_state.h"
#include "history/view/history_view_element.h"
#include "lang/lang_keys.h"
#include "layout/layout_selection.h"
#include "main/session/session_show.h"
#include "tele/tele_lowercase.h"
#include "tele/tele_menu_apply.h"
#include "tele/tele_mtp_inspector.h"
#include "tele/tele_notices.h"
#include "tele/tele_options.h"
#include "tele/tele_view_tl.h"
#include "ui/text/text_entity.h"
#include "ui/text/text_isolated_emoji.h"
#include "ui/toast/toast.h"
#include "ui/widgets/menu/menu_action.h"
#include "ui/widgets/menu/menu_common.h"
#include "ui/widgets/popup_menu.h"
#include "styles/style_chat_helpers.h"
#include "styles/style_menu_icons.h"

#include <QtGui/QClipboard>
#include <QtGui/QGuiApplication>
#include <QtCore/QDir>

namespace Tele {
namespace {

[[nodiscard]] QString CopyMessageIdText() {
	return Lower(u"Copy message ID"_q);
}

void CopyMessageId(std::shared_ptr<Main::SessionShow> show, MsgId id) {
	const auto text = QString::number(id.bare);
	QGuiApplication::clipboard()->setText(text);
	ShowCopiedToast(show, {
		.text = { Lower(u"Message ID copied to clipboard."_q) },
		.iconLottie = u"toast/copy"_q,
		.iconLottieSize = st::toastLottieIconSize,
	}, { text });
}

[[nodiscard]] base::unique_qptr<Ui::Menu::ItemBase> MakeIdAction(
		not_null<Ui::PopupMenu*> menu,
		std::shared_ptr<Main::SessionShow> show,
		MsgId id) {
	const auto parent = menu->menu();
	return base::make_unique_q<Ui::Menu::Action>(
		parent,
		st::whoSentItem,
		Lower(u"ID: %1"_q).arg(id.bare),
		[=] { CopyMessageId(show, id); },
		nullptr,
		nullptr);
}

void CopyEmojiIdToClipboard(
		std::shared_ptr<Main::SessionShow> show,
		DocumentId id) {
	const auto text = QString::number(id);
	QGuiApplication::clipboard()->setText(text);
	ShowCopiedToast(show, {
		.text = { Lower(u"Emoji ID copied to clipboard."_q) },
		.iconLottie = u"toast/copy"_q,
		.iconLottieSize = st::toastLottieIconSize,
	}, { text });
}

[[nodiscard]] QString CopyEmojiIdText() {
	return Lower(u"Copy emoji ID"_q);
}

[[nodiscard]] DocumentId CustomEmojiAt(
		HistoryView::Element *view,
		QPoint point) {
	if (!view) {
		return 0;
	}
	auto request = HistoryView::StateRequest();
	request.flags |= Ui::Text::StateRequest::Flag::LookupSymbol;
	const auto state = view->textState(point, request);
	if (state.cursor == HistoryView::CursorState::Text
		&& state.symbol < 0xFFFF) {
		const auto text = view->selectedText(
			TextSelection{ state.symbol, uint16(state.symbol + 1) });
		for (const auto &entity : text.rich.entities) {
			if (entity.type() == EntityType::CustomEmoji) {
				return Data::ParseCustomEmojiData(entity.data());
			}
		}
	}
	if (!view->isOnlyCustomEmoji()
		|| view->pointState(point) == HistoryView::PointState::Outside) {
		return 0;
	}
	auto result = DocumentId();
	for (const auto &line : view->onlyCustomEmoji().lines) {
		for (const auto &emoji : line) {
			const auto id = Data::ParseCustomEmojiData(emoji.entityData);
			if (!id || (result && result != id)) {
				return 0;
			}
			result = id;
		}
	}
	return result;
}

void AppendTools(
		not_null<Ui::PopupMenu*> menu,
		std::shared_ptr<Main::SessionShow> show,
		not_null<HistoryItem*> item,
		HistoryView::Element *view,
		QPoint point) {
	const auto server = IsServerMsgId(item->id);
	if (server && ViewAsTl()) {
		const auto peer = item->history()->peer;
		const auto id = item->id;
		menu->addAction(
			ViewTlText(),
			[=] { ViewMessageTl(show, peer, id); },
			&st::menuIconInfo);
	}
	if (server && Logs::DebugEnabled()) {
		const auto query = MtpInspectorQuery(item);
		menu->addAction(
			MtpInspectorActionText(),
			[=] { ShowMtpInspector(show, query); },
			&st::menuIconSearch);
	}
	if (CopyEmojiId()) {
		if (const auto id = CustomEmojiAt(view, point)) {
			menu->addAction(
				CopyEmojiIdText(),
				[=] { CopyEmojiIdToClipboard(show, id); },
				&st::menuIconCopy);
		}
	}
	if (server && MessageIdMenu()) {
		const auto id = item->id;
		menu->addAction(
			CopyMessageIdText(),
			[=] { CopyMessageId(show, id); },
			&st::menuIconCopy);
		TagMenuAction(
			menu->addAction(MakeIdAction(menu, show, id)),
			u"info.id"_q);
	}
}

[[nodiscard]] int MessageContext(HistoryItem *item) {
	if (!item) {
		return -1;
	} else if (item->isService()) {
		return 4;
	} else if (item->history()->peer->isBroadcast()) {
		return 3;
	}
	const auto media = item->media();
	if (media && (media->photo() || media->document())) {
		return 2;
	}
	return item->out() ? 0 : 1;
}

} // namespace

void InsertMessageTools(
		not_null<Ui::PopupMenu*> menu,
		std::shared_ptr<Main::SessionShow> show,
		HistoryItem *item,
		HistoryView::Element *view,
		QPoint point) {
	if (menu->empty()) {
		return;
	}
	if (item) {
		AppendTools(menu, show, item, view, point);
		Scripting::AppendScriptActions(
			menu,
			MenuKind::Message,
			item->history()->peer,
			item->id,
			item->originalText().text,
			item->history()->peer->isForum() ? item->topicRootId() : MsgId(),
			item->sublistPeerId());
		Scripting::AppendQuickActions(menu, item);
	}
	ApplyMenuLayout(menu, {
		.kind = MenuKind::Message,
		.context = MessageContext(item),
	});
}

bool MessageMenuReactions() {
	return !MenuLayoutHides(MenuKind::Message, u"reactions"_q);
}

void AddCopyEmojiIdAction(
		not_null<Ui::PopupMenu*> menu,
		std::shared_ptr<Main::SessionShow> show,
		DocumentData *document) {
	if (!CopyEmojiId() || !document) {
		return;
	}
	const auto id = document->id;
	menu->addAction(
		CopyEmojiIdText(),
		[=] { CopyEmojiIdToClipboard(show, id); },
		&st::menuIconCopy);
}

void AddCopyFilePathAction(
		not_null<Ui::PopupMenu*> menu,
		not_null<DocumentData*> document,
		Fn<bool()> showCopyRestriction) {
	if (!CopyFilePath()) {
		return;
	}
	const auto path = document->filepath(true);
	if (path.isEmpty()) {
		return;
	}
	const auto text = QDir::toNativeSeparators(path);
	menu->addAction(Lower(u"Copy file path"_q), [=] {
		if (!showCopyRestriction()) {
			QGuiApplication::clipboard()->setText(text);
		}
	}, &st::menuIconCopy);
}

bool AddCopyServiceTextAction(
		not_null<Ui::PopupMenu*> menu,
		not_null<const HistoryView::Element*> view,
		Fn<bool()> showCopyRestriction) {
	if (!view->data()->isService()) {
		return false;
	}
	const auto text = view->selectedText(FullSelection);
	if (text.empty()) {
		return false;
	}
	menu->addAction(tr::lng_context_copy_text(tr::now), [=] {
		if (!showCopyRestriction()) {
			TextUtilities::SetClipboardText(text);
		}
	}, &st::menuIconCopy);
	return true;
}

} // namespace Tele
