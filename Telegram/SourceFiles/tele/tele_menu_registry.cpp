#include "tele/tele_menu_registry.h"

#include "base/platform/base_platform_info.h"
#include "lang/lang_keys.h"
#include "tele/mobile/mobile_mode.h"
#include "tele/mobile/mobile_texts.h"
#include "tele/tele_lowercase.h"
#include "tele/tele_mtp_inspector.h"
#include "tele/tele_options.h"
#include "tele/tele_translations.h"
#include "tele/tele_view_tl.h"
#include "styles/style_chat_helpers.h"
#include "styles/style_menu_icons.h"
#include "styles/style_wallet.h"

namespace Tele {
namespace {

using TextFn = QString(*)(int);

constexpr auto kOwn = uint32(1 << 0);
constexpr auto kOthers = uint32(1 << 1);
constexpr auto kMedia = uint32(1 << 2);
constexpr auto kPost = uint32(1 << 3);
constexpr auto kService = uint32(1 << 4);
constexpr auto kSelection = uint32(1 << 5);
constexpr auto kText = kOwn | kOthers;
constexpr auto kMessage = kOwn | kOthers | kMedia | kPost;

constexpr auto kPrivate = uint32(1 << 0);
constexpr auto kGroup = uint32(1 << 1);
constexpr auto kChannel = uint32(1 << 2);
constexpr auto kBot = uint32(1 << 3);
constexpr auto kTopic = uint32(1 << 4);
constexpr auto kUsers = kPrivate | kBot;
constexpr auto kChats = kGroup | kChannel;

constexpr auto kFolder = uint32(1 << 0);
constexpr auto kAllChats = uint32(1 << 1);

constexpr auto kSendText = uint32(1 << 0);
constexpr auto kSendMedia = uint32(1 << 1);
constexpr auto kSendDraft = uint32(1 << 2);

constexpr auto kFieldText = uint32(1 << 0);

[[nodiscard]] MenuPhrase P(TextFn text, const style::icon &icon) {
	return { .text = text, .icon = &icon };
}

[[nodiscard]] MenuPhrase Counted(TextFn text, const style::icon &icon) {
	return { .text = text, .icon = &icon, .counted = true };
}

[[nodiscard]] MenuPhrase Prefix(TextFn text, const style::icon &icon) {
	return { .text = text, .icon = &icon, .prefix = true };
}

[[nodiscard]] MenuPhrase Compose(
		TextFn text,
		const style::icon *(*compose)(const style::ComposeIcons &icons)) {
	return {
		.text = text,
		.icon = compose(st::defaultComposeIcons),
		.compose = compose,
	};
}

[[nodiscard]] MenuPhrase Named(const char *name, TextFn text) {
	return { .text = text, .name = name };
}

[[nodiscard]] MenuPhrase ViewTl() {
	return P([](int) { return ViewTlText(); }, st::menuIconInfo);
}

[[nodiscard]] MenuPhrase Inspector() {
	return P([](int) { return MtpInspectorActionText(); }, st::menuIconSearch);
}

[[nodiscard]] MenuItemInfo Tagged(
		QString key,
		QString (*label)(),
		const style::icon *icon,
		uint32 contexts,
		const char *gate = nullptr,
		MenuItemFlags flags = {}) {
	return {
		.key = std::move(key),
		.label = label,
		.icon = icon,
		.contexts = contexts,
		.gate = gate,
		.flags = flags,
	};
}

[[nodiscard]] std::vector<MenuPhrase> InfoPhrases() {
	return {
		P([](int) { return tr::lng_context_view_profile(tr::now); },
			st::menuIconProfile),
		P([](int) { return tr::lng_context_view_group(tr::now); },
			st::menuIconInfo),
		P([](int) { return tr::lng_context_view_channel(tr::now); },
			st::menuIconInfo),
		P([](int) { return tr::lng_context_view_community(tr::now); },
			st::menuIconInfo),
		P([](int) { return tr::lng_context_view_topic(tr::now); },
			st::menuIconInfo),
		P([](int) { return tr::lng_context_view_thread(tr::now); },
			st::menuIconInfo),
	};
}

[[nodiscard]] std::vector<MenuPhrase> MutePhrases() {
	return {
		P([](int) { return tr::lng_context_mute(tr::now); },
			st::menuIconMute),
		Prefix([](int) { return tr::lng_context_unmute(tr::now); },
			st::menuIconUnmute),
	};
}

[[nodiscard]] std::vector<MenuPhrase> TopicClosePhrases() {
	return {
		P([](int) { return tr::lng_forum_topic_close(tr::now); },
			st::menuIconBlock),
		P([](int) { return tr::lng_forum_topic_reopen(tr::now); },
			st::menuIconRestartBot),
	};
}

[[nodiscard]] std::vector<MenuPhrase> BlockPhrases() {
	return {
		P([](int) { return tr::lng_profile_block_user(tr::now); },
			st::menuIconBlock),
		P([](int) { return tr::lng_profile_unblock_user(tr::now); },
			st::menuIconUnblock),
		P([](int) { return tr::lng_profile_block_bot(tr::now); },
			st::menuIconBlock),
		P([](int) { return tr::lng_profile_restart_bot(tr::now); },
			st::menuIconRestartBot),
	};
}

[[nodiscard]] std::vector<MenuPhrase> BanPhrases() {
	return {
		P([](int) { return tr::lng_context_monoforum_ban(tr::now); },
			st::menuIconBlock),
		P([](int) { return tr::lng_context_monoforum_unban(tr::now); },
			st::menuIconUnblock),
	};
}

[[nodiscard]] std::vector<MenuPhrase> DeleteChatPhrases() {
	return {
		P([](int) { return tr::lng_profile_delete_conversation(tr::now); },
			st::menuIconDeleteAttention),
		P([](int) { return tr::lng_profile_clear_and_exit(tr::now); },
			st::menuIconDeleteAttention),
	};
}

[[nodiscard]] std::vector<MenuPhrase> LeavePhrases() {
	return {
		P([](int) { return tr::lng_profile_leave_group(tr::now); },
			st::menuIconLeaveAttention),
		P([](int) { return tr::lng_profile_leave_channel(tr::now); },
			st::menuIconLeaveAttention),
	};
}

[[nodiscard]] std::vector<MenuPhrase> ManagePhrases() {
	return {
		P([](int) { return tr::lng_manage_group_title(tr::now); },
			st::menuIconManage),
		P([](int) { return tr::lng_manage_channel_title(tr::now); },
			st::menuIconManage),
		P([](int) { return tr::lng_manage_bot_title(tr::now); },
			st::menuIconManage),
	};
}

[[nodiscard]] std::vector<MenuPhrase> ExportPhrases() {
	return {
		P([](int) { return tr::lng_profile_export_chat(tr::now); },
			st::menuIconExport),
		P([](int) { return tr::lng_profile_export_topic(tr::now); },
			st::menuIconExport),
	};
}

[[nodiscard]] std::vector<MenuPhrase> NoForwardsPhrases() {
	return {
		P([](int) { return tr::lng_disable_sharing(tr::now); },
			st::menuIconShareOff),
		P([](int) { return tr::lng_enable_sharing(tr::now); },
			st::menuIconShareOn),
	};
}

[[nodiscard]] std::vector<MenuPhrase> ManageTopicPhrases() {
	return {
		P([](int) { return tr::lng_forum_topic_edit(tr::now); },
			st::menuIconEdit),
		P([](int) { return tr::lng_bot_thread_edit(tr::now); },
			st::menuIconEdit),
	};
}

[[nodiscard]] MenuItemInfo AliasItem(uint32 contexts) {
	return {
		.key = u"alias"_q,
		.phrases = { P([](int) {
			return Lower(u"Add alias"_q) + QChar(0x2026);
		}, st::menuIconUsername) },
		.contexts = contexts,
		.gate = kOptionAliasMenu,
	};
}

[[nodiscard]] MenuItemInfo LocalNameItem() {
	return {
		.key = u"local_name"_q,
		.phrases = { P([](int) {
			return Lower(u"Set a name for me"_q) + QChar(0x2026);
		}, st::menuIconEdit) },
		.contexts = kUsers,
		.gate = kOptionLocalNameMenu,
	};
}

[[nodiscard]] MenuItemInfo OnlineNotifyItem() {
	return {
		.key = u"online_notify"_q,
		.phrases = { P([](int) {
			return Lower(u"Notify when online"_q);
		}, st::menuIconNotifications) },
		.contexts = kPrivate,
		.gate = kOptionOnlineNotify,
	};
}

[[nodiscard]] MenuItemInfo PeekLastSeenItem() {
	return {
		.key = u"peek_last_seen"_q,
		.phrases = { P([](int) {
			return Lower(u"Peek last seen"_q);
		}, st::menuIconWhenOnline) },
		.contexts = kPrivate,
		.gate = kOptionPeekLastSeen,
	};
}

[[nodiscard]] MenuItemInfo SecretStartItem() {
	return {
		.key = u"secret_start"_q,
		.phrases = { P([](int) {
			return Lower(u"Start secret chat"_q);
		}, st::menuIconLock) },
		.contexts = kPrivate,
		.gate = kOptionSecretChats,
	};
}

[[nodiscard]] MenuItemInfo KeptDeleteChatItem() {
	return Tagged(
		u"kept_delete_chat"_q,
		[] { return Lower(u"Delete kept chat"_q); },
		&st::menuIconDeleteAttention,
		kChats,
		kOptionKeepDeletedChats);
}

[[nodiscard]] MenuItemInfo KeptDeleteTopicItem() {
	return Tagged(
		u"kept_delete_topic"_q,
		[] { return Lower(u"Delete kept topic"_q); },
		&st::menuIconDeleteAttention,
		kTopic,
		kOptionKeepDeletedChats);
}

[[nodiscard]] MenuItemInfo RemoveMineItem() {
	return Tagged(
		u"remove_mine"_q,
		[] { return Lower(u"Remove my messages"_q); },
		&st::menuIconDelete,
		kPrivate | kGroup | kTopic,
		kOptionRemoveMyMessages);
}

[[nodiscard]] MenuItemInfo ViewTlItem(uint32 contexts = 0) {
	return {
		.key = u"view_as_tl"_q,
		.phrases = { ViewTl() },
		.contexts = contexts,
		.gate = kOptionViewAsTl,
	};
}

[[nodiscard]] MenuItemInfo PinnedBarItem() {
	return {
		.key = u"pinned_bar"_q,
		.label = [] { return Lower(u"Show or hide pinned messages"_q); },
		.phrases = {
			P([](int) { return Lower(u"Hide pinned messages"_q); },
				st::menuIconUnpin),
			P([](int) { return Lower(u"Show pinned messages"_q); },
				st::menuIconPin),
		},
		.contexts = kUsers | kChats | kTopic,
		.gate = kOptionPinnedBarMenu,
	};
}

[[nodiscard]] MenuItemInfo HiddenWordsItem() {
	return {
		.key = u"hidden_words"_q,
		.phrases = {
			P([](int) { return Lower(u"Hidden words"_q) + QChar(0x2026); },
				st::menuIconCaptionHide),
		},
		.contexts = kUsers | kChats,
	};
}

[[nodiscard]] MenuItemInfo BackgroundItem() {
	return {
		.key = u"background"_q,
		.phrases = {
			P([](int) { return Lower(u"Background for me"_q); },
				st::menuIconPhoto),
		},
		.contexts = kUsers | kChats | kTopic,
		.gate = kOptionBackgroundMenu,
		.flags = MenuItemFlag::Submenu,
	};
}

[[nodiscard]] MenuItemInfo DownloadFolderItem() {
	return {
		.key = u"download_folder"_q,
		.phrases = {
			P([](int) { return Lower(u"Download folder"_q); },
				st::menuIconDownload),
			P([](int) {
				return Lower(u"Download folder"_q) + QChar(0x2026);
			}, st::menuIconDownload),
		},
		.contexts = kUsers | kChats,
		.gate = kOptionDownloadsPerChat,
	};
}

[[nodiscard]] MenuItemInfo InspectorItem(uint32 contexts = 0) {
	return {
		.key = u"mtp_inspector"_q,
		.phrases = { Inspector() },
		.contexts = contexts,
	};
}

void AddSelectText(MenuInfo &menu) {
	menu.items.push_back({ .key = u"select_text"_q, .phrases = {
		P([](int) { return Mobile::SelectTextText(); }, st::menuIconSelect),
	}, .contexts = kMessage });
	for (const auto layout : {
		&menu.defaults,
		&menu.upstream,
		&menu.minimal,
		&menu.power,
	}) {
		layout->replace(u",select,"_q, u",select_text,select,"_q);
	}
}

[[nodiscard]] MenuInfo MessageMenu() {
	auto result = MenuInfo{
		.kind = MenuKind::Message,
		.id = u"message"_q,
		.name = [] { return Lower(u"Message menu"_q); },
		.contexts = {
			[] { return Lower(u"Own text"_q); },
			[] { return Lower(u"Others' text"_q); },
			[] { return Lower(u"Media"_q); },
			[] { return Lower(u"Channel post"_q); },
			[] { return Lower(u"Service"_q); },
			[] { return Lower(u"Selection"_q); },
		},
	};
	result.items = {
		Tagged(
			u"reactions"_q,
			[] { return Lower(u"Reactions"_q); },
			&st::menuIconReactions,
			kMessage,
			nullptr,
			MenuItemFlag::Strip),
		{ .key = u"retry_failed"_q, .phrases = {
			P([](int) {
				return LowerOnly(tr::lng_bot_download_retry(tr::now));
			}, st::menuIconRestore),
		}, .contexts = kOwn | kMedia },
		{ .key = u"retry_all_failed"_q, .phrases = {
			P([](int) { return Lower(u"Retry all failed in this chat"_q); },
				st::menuIconRestore),
		}, .contexts = kOwn | kMedia },
		{ .key = u"reply"_q, .phrases = {
			P([](int) { return tr::lng_context_reply_msg(tr::now); },
				st::menuIconReply),
			P([](int) { return tr::lng_context_quote_and_reply(tr::now); },
				st::menuIconReply),
			P([](int) { return tr::lng_context_reply_to_task(tr::now); },
				st::menuIconReply),
		}, .contexts = kMessage },
		{ .key = u"add_tasks"_q, .phrases = {
			P([](int) { return tr::lng_todo_add_title(tr::now); },
				st::menuIconAdd),
		}, .contexts = kText },
		{ .key = u"copy_selected"_q, .phrases = {
			P([](int) { return tr::lng_context_copy_selected(tr::now); },
				st::menuIconCopy),
			P([](int) {
				return tr::lng_context_copy_selected_items(tr::now);
			}, st::menuIconCopy),
		}, .contexts = kText | kPost | kSelection },
		{ .key = u"translate_selected"_q, .phrases = {
			P([](int) {
				return tr::lng_context_translate_selected(tr::now);
			}, st::menuIconTranslate),
		}, .contexts = kText | kPost },
		{ .key = u"go_to_message"_q, .phrases = {
			P([](int) { return tr::lng_context_to_msg(tr::now); },
				st::menuIconShowInChat),
		}, .contexts = kMessage },
		{ .key = u"view_replies"_q, .label = [] {
			return Lower(u"View replies"_q);
		}, .phrases = {
			P([](int) { return tr::lng_replies_view_topic(tr::now); },
				st::menuIconViewReplies),
			Counted([](int count) {
				return tr::lng_replies_view(tr::now, lt_count, count);
			}, st::menuIconViewReplies),
		}, .contexts = kMessage },
		{ .key = u"edit"_q, .phrases = {
			P([](int) { return tr::lng_context_edit_msg(tr::now); },
				st::menuIconEdit),
		}, .contexts = kOwn | kMedia | kPost },
		{ .key = u"edit_history"_q, .phrases = {
			P([](int) { return Lower(u"Edit history"_q); },
				st::menuIconGroupLog),
		}, .contexts = kMessage, .gate = kOptionEditHistory },
		{ .key = u"mark_viewed"_q, .phrases = {
			P([](int) { return Lower(u"Mark as viewed"_q); },
				st::menuIconMarkRead),
		}, .contexts = kMedia, .gate = kOptionKeepSecretMedia },
		{ .key = u"mark_read"_q, .phrases = {
			P([](int) { return Lower(u"Mark as read up to here"_q); },
				st::menuIconMarkRead),
		}, .contexts = kOthers | kMedia | kPost, .gate = kOptionGhostRead },
		{ .key = u"rename_bookmark"_q, .phrases = {
			P([](int) { return Lower(u"Rename bookmark"_q); },
				st::menuIconTagRename),
		}, .contexts = kMessage, .gate = kOptionBookmarks },
		{ .key = u"bookmark"_q, .phrases = {
			P([](int) { return Lower(u"Bookmark"_q); },
				st::menuIconSavedMessages),
			P([](int) { return Lower(u"Remove bookmark"_q); },
				st::menuIconTagRemove),
		}, .contexts = kMessage, .gate = kOptionBookmarks },
		{ .key = u"factcheck"_q, .phrases = {
			P([](int) { return tr::lng_context_add_factcheck(tr::now); },
				st::menuIconFactcheck),
			P([](int) { return tr::lng_context_edit_factcheck(tr::now); },
				st::menuIconFactcheck),
		}, .contexts = kPost },
		{ .key = u"pin"_q, .phrases = {
			P([](int) { return tr::lng_context_pin_msg(tr::now); },
				st::menuIconPin),
			P([](int) { return tr::lng_context_unpin_msg(tr::now); },
				st::menuIconUnpin),
			P([](int) { return tr::lng_context_unpin_selected(tr::now); },
				st::menuIconUnpin),
		}, .contexts = kMessage | kService | kSelection },
		{ .key = u"statistics"_q, .phrases = {
			P([](int) { return tr::lng_stats_title(tr::now); },
				st::menuIconStats),
		}, .contexts = kPost },
		{ .key = u"poll_results"_q, .phrases = {
			P([](int) { return tr::lng_polls_view_stats(tr::now); },
				st::menuIconStats),
		}, .contexts = kText },
		{ .key = u"poll_retract"_q, .phrases = {
			P([](int) { return tr::lng_polls_retract(tr::now); },
				st::menuIconRetractVote),
		}, .contexts = kText },
		{ .key = u"poll_stop"_q, .phrases = {
			P([](int) { return tr::lng_polls_stop(tr::now); },
				st::menuIconRemove),
		}, .contexts = kOwn },
		{ .key = u"cancel_download"_q, .phrases = {
			P([](int) { return tr::lng_context_cancel_download(tr::now); },
				st::menuIconCancel),
		}, .contexts = kMedia },
		{ .key = u"open_gif"_q, .phrases = {
			P([](int) { return tr::lng_context_open_gif(tr::now); },
				st::menuIconShowInChat),
		}, .contexts = kMedia },
		{ .key = u"save_gif"_q, .phrases = {
			P([](int) { return tr::lng_context_save_gif(tr::now); },
				st::menuIconGif),
		}, .contexts = kMedia },
		{ .key = u"sticker_set"_q, .phrases = {
			P([](int) { return tr::lng_context_pack_info(tr::now); },
				st::menuIconStickers),
			P([](int) { return tr::lng_context_pack_add(tr::now); },
				st::menuIconStickers),
		}, .contexts = kMedia },
		{ .key = u"fave_sticker"_q, .phrases = {
			P([](int) { return tr::lng_faved_stickers_add(tr::now); },
				st::menuIconFave),
			P([](int) { return tr::lng_faved_stickers_remove(tr::now); },
				st::menuIconUnfave),
		}, .contexts = kMedia },
		{ .key = u"show_in_folder"_q, .phrases = {
			P([](int) {
				return ::Platform::IsMobile()
					? Mobile::ShowInFolderText()
					: tr::lng_context_show_in_folder(tr::now);
			},
				st::menuIconShowInFolder),
			P([](int) { return tr::lng_context_show_in_finder(tr::now); },
				st::menuIconShowInFolder),
		}, .contexts = kMedia },
		{ .key = u"save_sound"_q, .phrases = {
			P([](int) { return tr::lng_context_save_custom_sound(tr::now); },
				st::menuIconSoundAdd),
		}, .contexts = kMedia },
		{ .key = u"save_as"_q, .phrases = {
			P([](int) { return tr::lng_context_save_image(tr::now); },
				st::menuIconSaveImage),
			P([](int) { return tr::lng_context_save_file(tr::now); },
				st::menuIconDownload),
			P([](int) { return tr::lng_context_save_video(tr::now); },
				st::menuIconDownload),
			P([](int) { return tr::lng_context_save_audio(tr::now); },
				st::menuIconDownload),
			P([](int) { return tr::lng_context_save_audio_file(tr::now); },
				st::menuIconDownload),
		}, .contexts = kMedia },
		{ .key = u"copy_image"_q, .phrases = {
			P([](int) { return tr::lng_context_copy_image(tr::now); },
				st::menuIconCopy),
		}, .contexts = kMedia },
		{ .key = u"copy_filename"_q, .phrases = {
			P([](int) { return tr::lng_context_copy_filename(tr::now); },
				st::menuIconCopy),
		}, .contexts = kMedia },
		{ .key = u"copy_file_path"_q, .phrases = {
			P([](int) { return Lower(u"Copy file path"_q); },
				st::menuIconCopy),
		}, .contexts = kMedia, .gate = kOptionCopyFilePath },
		{ .key = u"attached_stickers"_q, .phrases = {
			P([](int) {
				return tr::lng_context_attached_stickers(tr::now);
			}, st::menuIconStickers),
		}, .contexts = kMedia },
		{ .key = u"send_as_gif"_q, .label = [] {
			return Lower(u"Send as GIF or video"_q);
		}, .phrases = {
			P([](int) { return Lower(u"Send as GIF"_q); }, st::menuIconGif),
			P([](int) { return Lower(u"Send as video"_q); },
				st::menuIconVideoChat),
		}, .contexts = kMedia, .gate = kOptionGifVideo },
		{ .key = u"copy_phone"_q, .phrases = {
			P([](int) { return tr::lng_profile_copy_phone(tr::now); },
				st::menuIconCopy),
		}, .contexts = kText },
		{ .key = u"send_gift"_q, .phrases = {
			P([](int) { return tr::lng_context_gift_send(tr::now); },
				st::menuIconGiftPremium),
		}, .contexts = kOwn | kService },
		{ .key = u"send_money"_q, .phrases = {
			P([](int) { return tr::lng_wallet_profile_send_money(tr::now); },
				st::walletMenuIcon),
		}, .contexts = kService },
		{ .key = u"copy_tx_link"_q, .phrases = {
			P([](int) { return Lower(u"Copy Transaction Link"_q); },
				st::menuIconLink),
		}, .contexts = kService },
		{ .key = u"view_in_explorer"_q, .phrases = {
			P([](int) {
				return tr::lng_channel_earn_history_out_button(tr::now);
			}, st::menuIconSearch),
		}, .contexts = kService },
		{ .key = u"copy_text"_q, .phrases = {
			P([](int) { return tr::lng_context_copy_text(tr::now); },
				st::menuIconCopy),
		}, .contexts = kMessage | kService },
		{ .key = u"copy_markdown"_q, .phrases = {
			P([](int) { return Lower(u"Copy as Markdown"_q); },
				st::menuIconCopy),
		}, .contexts = kMessage | kSelection, .gate = kOptionCopyMarkdown },
		{ .key = u"copy_html"_q, .phrases = {
			P([](int) { return Lower(u"Copy as HTML"_q); },
				st::menuIconCopy),
		}, .contexts = kMessage | kSelection, .gate = kOptionCopyMarkdown },
		{ .key = u"translate"_q, .phrases = {
			P([](int) { return tr::lng_context_translate(tr::now); },
				st::menuIconTranslate),
		}, .contexts = kText | kPost },
		{ .key = u"copy_link"_q, .label = [] {
			return Lower(u"Copy link under the cursor"_q);
		}, .phrases = {
			P([](int) { return tr::lng_context_copy_link(tr::now); },
				st::menuIconCopy),
			P([](int) { return tr::lng_context_copy_email(tr::now); },
				st::menuIconCopy),
			P([](int) { return tr::lng_context_copy_mention(tr::now); },
				st::menuIconCopy),
			P([](int) { return tr::lng_context_copy_hashtag(tr::now); },
				st::menuIconCopy),
		}, .contexts = kText | kPost },
		{ .key = u"open_uncleaned"_q, .phrases = {
			P([](int) { return Lower(u"Open without cleaning"_q); },
				st::menuIconLink),
		}, .contexts = kText | kPost, .gate = kOptionCleanOpenedLinks },
		{ .key = u"open_username"_q, .label = [] {
			return Lower(u"Open the real @username"_q);
		}, .phrases = {
			Prefix([](int) {
				return Lower(u"Open the real %1"_q).arg(u"@"_q);
			}, st::menuIconUsername),
		}, .contexts = kText | kPost },
		Tagged(
			u"alias_copy"_q,
			[] { return Lower(u"Copy alias"_q); },
			&st::menuIconCopy,
			kText | kPost,
			kOptionAliasMenu),
		Tagged(
			u"alias_open"_q,
			[] { return Lower(u"Open profile from alias"_q); },
			&st::menuIconProfile,
			kText | kPost,
			kOptionAliasMenu),
		Tagged(
			u"alias_delete"_q,
			[] { return Lower(u"Delete alias"_q); },
			&st::menuIconDelete,
			kText | kPost,
			kOptionAliasMenu),
		{ .key = u"copy_button_data"_q, .label = [] {
			return Lower(u"Copy button data"_q);
		}, .phrases = {
			P([](int) { return Lower(u"Copy Callback Data"_q); },
				st::menuIconCopy),
			P([](int) { return Lower(u"Copy Callback Data as hex"_q); },
				st::menuIconCopy),
			P([](int) { return Lower(u"Copy inline query"_q); },
				st::menuIconCopy),
			P([](int) { return Lower(u"Copy web app URL"_q); },
				st::menuIconCopy),
			P([](int) { return Lower(u"Copy text from button"_q); },
				st::menuIconCopy),
			P([](int) { return Lower(u"Copy user ID"_q); },
				st::menuIconCopy),
		}, .contexts = kOthers, .gate = kOptionCopyButtonData },
		{ .key = u"copy_message_link"_q, .phrases = {
			P([](int) { return tr::lng_context_copy_message_link(tr::now); },
				st::menuIconLink),
			P([](int) { return tr::lng_context_copy_post_link(tr::now); },
				st::menuIconLink),
		}, .contexts = kMessage },
		{ .key = u"copy_id"_q, .phrases = {
			P([](int) { return Lower(u"Copy message ID"_q); },
				st::menuIconCopy),
		}, .contexts = kMessage | kService, .gate = kOptionMessageIdMenu },
		{ .key = u"forward"_q, .phrases = {
			P([](int) { return tr::lng_context_forward_msg(tr::now); },
				st::menuIconForward),
			P([](int) { return tr::lng_context_forward_selected(tr::now); },
				st::menuIconForward),
		}, .contexts = kMessage | kSelection },
		{ .key = u"add_offer"_q, .phrases = {
			P([](int) { return tr::lng_context_add_offer(tr::now); },
				st::menuIconTagSell),
		}, .contexts = kPost },
		{ .key = u"send_now"_q, .phrases = {
			P([](int) { return tr::lng_context_send_now_msg(tr::now); },
				st::menuIconSend),
			P([](int) { return tr::lng_context_send_now_selected(tr::now); },
				st::menuIconSend),
		}, .contexts = kOwn | kMedia | kSelection },
		{ .key = u"ghost_cancel"_q, .phrases = {
			P([](int) { return Lower(u"Cancel sending"_q); },
				st::menuIconCancel),
		}, .contexts = kOwn | kMedia | kPost,
			.gate = kOptionGhostSchedulePending },
		{ .key = u"edit_caption"_q, .phrases = {
			P([](int) {
				return tr::lng_context_upload_edit_caption(tr::now);
			}, st::menuIconEdit),
		}, .contexts = kMedia },
		{ .key = u"cancel_upload"_q, .phrases = {
			P([](int) { return tr::lng_context_cancel_upload(tr::now); },
				st::menuIconCancel),
		}, .contexts = kMedia },
		{ .key = u"delete"_q, .phrases = {
			P([](int) { return tr::lng_context_delete_msg(tr::now); },
				st::menuIconDelete),
			P([](int) { return tr::lng_context_delete_selected(tr::now); },
				st::menuIconDelete),
		}, .contexts = kMessage | kService | kSelection },
		{ .key = u"download_selected"_q, .phrases = {
			P([](int) {
				return tr::lng_context_save_documents_selected(tr::now);
			}, st::menuIconDownload),
			P([](int) {
				return tr::lng_context_save_images_selected(tr::now);
			}, st::menuIconSaveImage),
			Counted([](int count) {
				return Lower(Plural(
					u"Save %1 file to folder…"_q,
					u"Save %1 files to folder…"_q,
					count)).arg(count);
			}, st::menuIconShowInFolder),
			Counted([](int count) {
				return Lower(Plural(
					u"Save %1 file as ZIP…"_q,
					u"Save %1 files as ZIP…"_q,
					count)).arg(count);
			}, st::menuIconArchive),
		}, .contexts = kSelection },
		{ .key = u"save_html"_q, .phrases = {
			P([](int) { return tr::lng_context_save_html(tr::now); },
				st::menuIconExport),
		}, .contexts = kSelection },
		{ .key = u"shot"_q, .phrases = {
			P([](int) { return Lower(u"Shot"_q); }, st::menuIconPhoto),
		}, .contexts = kMessage | kSelection, .gate = kOptionShot },
		{ .key = u"report"_q, .phrases = {
			P([](int) { return tr::lng_context_report_msg(tr::now); },
				st::menuIconReport),
		}, .contexts = kOthers | kMedia | kPost | kSelection },
		{ .key = u"block_user"_q, .phrases = {
			P([](int) { return tr::lng_profile_block_user(tr::now); },
				st::menuIconBlock),
		}, .contexts = kOthers },
		{ .key = u"restrict"_q, .phrases = {
			P([](int) { return tr::lng_context_restrict_user(tr::now); },
				st::menuIconPermissions),
		}, .contexts = kOthers, .gate = kOptionRestrictMenu },
		{ .key = u"select"_q, .phrases = {
			P([](int) { return tr::lng_context_select_msg(tr::now); },
				st::menuIconSelect),
		}, .contexts = kMessage | kService },
		{ .key = u"select_up_to"_q, .phrases = {
			P([](int) { return tr::lng_context_select_msg_bulk(tr::now); },
				st::menuIconSelect),
		}, .contexts = kMessage | kService },
		{ .key = u"clear_selection"_q, .phrases = {
			P([](int) { return tr::lng_context_clear_selection(tr::now); },
				st::menuIconSelect),
		}, .contexts = kSelection },
		{ .key = u"reschedule"_q, .phrases = {
			P([](int) { return tr::lng_context_reschedule(tr::now); },
				st::menuIconReschedule),
			P([](int) {
				return tr::lng_context_reschedule_selected(tr::now);
			}, st::menuIconReschedule),
		}, .contexts = kOwn | kMedia | kSelection },
		ViewTlItem(kMessage | kService),
		InspectorItem(kMessage | kService),
		{ .key = u"copy_emoji_id"_q, .phrases = {
			P([](int) { return Lower(u"Copy emoji ID"_q); },
				st::menuIconCopy),
		}, .contexts = kText | kPost, .gate = kOptionCopyEmojiId },
		Tagged(
			u"info.packs"_q,
			[] { return Lower(u"Emoji packs used"_q); },
			&st::menuIconEmoji,
			kText | kPost,
			nullptr,
			MenuItemFlag::Fixed | MenuItemFlag::Expanded),
		Tagged(
			u"info.restriction"_q,
			[] { return Lower(u"Copy restriction note"_q); },
			&st::menuIconBlock,
			kMessage,
			nullptr,
			MenuItemFlag::Fixed | MenuItemFlag::Expanded),
		Tagged(
			u"info.read"_q,
			[] { return Lower(u"Seen and read times"_q); },
			&st::menuIconMarkRead,
			kOwn | kMedia,
			nullptr,
			MenuItemFlag::Fixed | MenuItemFlag::Expanded),
		Tagged(
			u"info.forwarded"_q,
			[] { return Lower(u"Original date of a forward"_q); },
			&st::menuIconForward,
			kMessage,
			nullptr,
			MenuItemFlag::Fixed | MenuItemFlag::Expanded),
		Tagged(
			u"info.edited"_q,
			[] { return Lower(u"Edit date"_q); },
			&st::menuIconEdit,
			kMessage,
			nullptr,
			MenuItemFlag::Fixed | MenuItemFlag::Expanded),
		Tagged(
			u"info.author"_q,
			[] { return Lower(u"Message author"_q); },
			&st::menuIconProfile,
			kPost,
			nullptr,
			MenuItemFlag::Fixed | MenuItemFlag::Expanded),
		Tagged(
			u"info.id"_q,
			[] { return Lower(u"Message ID"_q); },
			nullptr,
			kMessage | kService,
			kOptionMessageIdMenu,
			MenuItemFlag::Expanded),
	};
	result.defaults = u""
		"reactions,"
		"reply,go_to_message,edit,forward,pin,send_now,ghost_cancel,"
		"reschedule,|,"
		"save_as,copy_image,show_in_folder,sticker_set,fave_sticker,"
		"attached_stickers,send_as_gif,open_gif,save_gif,save_sound,"
		"cancel_download,edit_caption,cancel_upload,download_selected,"
		"save_html,|,"
		"poll_results,poll_retract,poll_stop,add_tasks,send_gift,send_money,"
		"view_in_explorer,view_replies,factcheck,statistics,add_offer,|,"
		"copy_selected,copy_text,[Copy#copy:copy_markdown,copy_html,"
		"copy_link,copy_tx_link,alias_copy,copy_message_link,copy_id,"
		"copy_emoji_id,"
		"copy_button_data,copy_filename,copy_file_path,copy_phone],"
		"translate_selected,"
		"translate,open_uncleaned,open_username,alias_open,alias_delete,|,"
		"[tele#tele:[Bookmark#bookmark:bookmark,rename_bookmark],mark_read,"
		"edit_history,shot,mark_viewed],|,"
		"select,select_up_to,clear_selection,|,"
		"delete,report,block_user,restrict,|,"
		"[Tools#tools:view_as_tl,mtp_inspector],|,"
		"info.packs,info.restriction,info.read,info.forwarded,info.edited,"
		"info.author,info.id"_q;
	result.upstream = u""
		"reactions,"
		"reply,add_tasks,copy_selected,copy_markdown,copy_html,"
		"translate_selected,go_to_message,view_replies,edit,edit_history,"
		"mark_viewed,mark_read,rename_bookmark,bookmark,factcheck,pin,"
		"statistics,poll_results,poll_retract,poll_stop,cancel_download,"
		"open_gif,save_gif,sticker_set,fave_sticker,show_in_folder,"
		"save_sound,save_as,copy_image,copy_filename,copy_file_path,"
		"attached_stickers,"
		"copy_phone,send_gift,send_money,copy_tx_link,view_in_explorer,"
		"copy_text,translate,copy_link,"
		"open_uncleaned,open_username,alias_copy,alias_open,alias_delete,"
		"copy_button_data,copy_message_link,"
		"forward,add_offer,send_now,ghost_cancel,edit_caption,cancel_upload,"
		"delete,"
		"download_selected,save_html,report,block_user,restrict,select,"
		"select_up_to,clear_selection,reschedule,|,"
		"info.packs,info.restriction,info.read,info.forwarded,info.edited,"
		"info.author,shot,send_as_gif,|,"
		"view_as_tl,mtp_inspector,copy_emoji_id,copy_id,|,"
		"info.id"_q;
	result.minimal = u""
		"reactions,"
		"reply,edit,forward,pin,|,"
		"save_as,cancel_download,cancel_upload,|,"
		"copy_selected,copy_text,copy_link,translate,|,"
		"select,clear_selection,|,"
		"delete,|,"
		"info.read,info.forwarded,info.edited"_q;
	result.power = u""
		"reactions,"
		"reply,go_to_message,edit,forward,pin,send_now,ghost_cancel,"
		"reschedule,|,"
		"save_as,copy_image,show_in_folder,sticker_set,fave_sticker,"
		"attached_stickers,send_as_gif,open_gif,save_gif,save_sound,"
		"cancel_download,edit_caption,cancel_upload,download_selected,"
		"save_html,|,"
		"poll_results,poll_retract,poll_stop,add_tasks,send_gift,send_money,"
		"view_in_explorer,view_replies,factcheck,statistics,add_offer,|,"
		"copy_selected,copy_text,copy_markdown,copy_html,copy_link,"
		"copy_tx_link,alias_copy,copy_message_link,copy_id,copy_emoji_id,"
		"copy_button_data,copy_filename,copy_file_path,copy_phone,"
		"translate_selected,"
		"translate,open_uncleaned,open_username,alias_open,alias_delete,|,"
		"bookmark,rename_bookmark,mark_read,edit_history,shot,mark_viewed,|,"
		"select,select_up_to,clear_selection,|,"
		"delete,report,block_user,restrict,|,"
		"view_as_tl,mtp_inspector,|,"
		"info.packs,info.restriction,info.read,info.forwarded,info.edited,"
		"info.author,info.id"_q;
	if (Mobile::Enabled()) {
		AddSelectText(result);
	}
	return result;
}

[[nodiscard]] std::vector<QString (*)()> PeerContexts() {
	return {
		[] { return Lower(u"Private chat"_q); },
		[] { return Lower(u"Group"_q); },
		[] { return Lower(u"Channel"_q); },
		[] { return Lower(u"Bot"_q); },
		[] { return Lower(u"Topic"_q); },
	};
}

[[nodiscard]] MenuInfo ChatMenu() {
	auto result = MenuInfo{
		.kind = MenuKind::Chat,
		.id = u"chat"_q,
		.name = [] { return Lower(u"Chat menu"_q); },
		.contexts = PeerContexts(),
	};
	result.items = {
		{ .key = u"mute"_q, .phrases = MutePhrases(),
			.contexts = kUsers | kChats | kTopic,
			.flags = MenuItemFlag::Submenu | MenuItemFlag::TopLevel },
		{ .key = u"ghost"_q, .label = [] {
			return Lower(u"Ghost mode in this chat"_q);
		}, .phrases = {
			P([](int) { return Lower(u"Ghost mode in this chat"_q); },
				st::menuIconStealth),
			P([](int) { return Lower(u"Always ghost here"_q); },
				st::menuIconStealth),
		}, .contexts = kUsers | kChats, .flags = MenuItemFlag::Submenu },
		{ .key = u"silent"_q, .phrases = {
			P([](int) { return Lower(u"Send silently"_q); },
				st::menuIconMute),
		}, .contexts = kUsers | kChats, .gate = kOptionSilentPerChat },
		OnlineNotifyItem(),
		PeekLastSeenItem(),
		{ .key = u"create_topic"_q, .phrases = {
			P([](int) { return tr::lng_forum_create_topic(tr::now); },
				st::menuIconDiscussion),
		}, .contexts = kGroup },
		{ .key = u"info"_q, .label = [] {
			return Lower(u"View info"_q);
		}, .phrases = InfoPhrases(), .contexts = kUsers | kChats | kTopic },
		SecretStartItem(),
		{ .key = u"jump_first"_q, .phrases = {
			P([](int) { return Lower(u"Jump to the first message"_q); },
				st::menuIconShowInChat),
		}, .contexts = kUsers | kChats | kTopic, .gate = kOptionJumpToFirst },
		{ .key = u"bookmarks"_q, .phrases = {
			P([](int) { return Lower(u"Bookmarks"_q); },
				st::menuIconSavedMessages),
		}, .contexts = kUsers | kChats | kTopic, .gate = kOptionBookmarks },
		PinnedBarItem(),
		AliasItem(kUsers | kChats),
		LocalNameItem(),
		HiddenWordsItem(),
		{ .key = u"view_as_topics"_q, .phrases = {
			P([](int) { return tr::lng_forum_view_as_topics(tr::now); },
				st::menuIconAsTopics),
		}, .contexts = kGroup },
		{ .key = u"manage"_q, .phrases = ManagePhrases(),
			.contexts = kChats | kBot },
		{ .key = u"story_archive"_q, .phrases = {
			P([](int) { return tr::lng_stories_archive_button(tr::now); },
				st::menuIconStoriesArchiveSection),
		}, .contexts = kChannel },
		{ .key = u"support_info"_q, .phrases = {
			P([](int) { return u"Edit support info"_q; }, st::menuIconEdit),
		}, .contexts = kPrivate, .flags = MenuItemFlag::SupportOnly },
		{ .key = u"boost"_q, .phrases = {
			P([](int) { return tr::lng_boost_group_button(tr::now); },
				st::menuIconBoosts),
			P([](int) { return tr::lng_boost_channel_button(tr::now); },
				st::menuIconBoosts),
		}, .contexts = kChats | kTopic },
		{ .key = u"create_poll"_q, .phrases = {
			P([](int) { return tr::lng_polls_create(tr::now); },
				st::menuIconCreatePoll),
		}, .contexts = kChats | kTopic },
		{ .key = u"create_todo"_q, .phrases = {
			P([](int) { return tr::lng_todo_create(tr::now); },
				st::menuIconCreateTodoList),
		}, .contexts = kUsers | kChats | kTopic },
		{ .key = u"theme"_q, .phrases = {
			P([](int) { return tr::lng_chat_theme_wallpaper(tr::now); },
				st::menuIconChangeColors),
		}, .contexts = kUsers },
		BackgroundItem(),
		DownloadFolderItem(),
		{ .key = u"no_forwards"_q, .phrases = NoForwardsPhrases(),
			.contexts = kPrivate },
		{ .key = u"discussion"_q, .phrases = {
			P([](int) { return tr::lng_profile_view_discussion(tr::now); },
				st::menuIconDiscussion),
		}, .contexts = kChannel },
		{ .key = u"direct_messages"_q, .phrases = {
			P([](int) { return tr::lng_profile_direct_messages(tr::now); },
				st::menuIconChatDiscuss),
		}, .contexts = kChannel },
		{ .key = u"export"_q, .phrases = ExportPhrases(),
			.contexts = kUsers | kChats | kTopic },
		{ .key = u"deleted"_q, .label = [] {
			return Lower(u"Deleted messages"_q);
		}, .phrases = {
			Counted([](int count) {
				return Lower(u"Deleted messages (%1)"_q).arg(count);
			}, st::menuIconDelete),
		}, .contexts = kUsers | kChats, .gate = kOptionKeepDeleted },
		{ .key = u"translate"_q, .phrases = {
			P([](int) { return tr::lng_context_translate(tr::now); },
				st::menuIconTranslate),
		}, .contexts = kUsers | kChats },
		{ .key = u"report"_q, .phrases = {
			P([](int) { return tr::lng_profile_report(tr::now); },
				st::menuIconReport),
		}, .contexts = kChats | kBot },
		RemoveMineItem(),
		{ .key = u"clear_history"_q, .phrases = {
			P([](int) { return tr::lng_profile_clear_history(tr::now); },
				st::menuIconClear),
		}, .contexts = kUsers | kGroup },
		{ .key = u"delete_chat"_q, .phrases = DeleteChatPhrases(),
			.contexts = kUsers | kChats },
		{ .key = u"leave"_q, .phrases = LeavePhrases(),
			.contexts = kChats },
		KeptDeleteChatItem(),
		{ .key = u"manage_topic"_q, .phrases = ManageTopicPhrases(),
			.contexts = kTopic },
		{ .key = u"close_topic"_q, .phrases = TopicClosePhrases(),
			.contexts = kTopic },
		{ .key = u"delete_topic"_q, .phrases = {
			P([](int) { return tr::lng_forum_topic_delete(tr::now); },
				st::menuIconDeleteAttention),
		}, .contexts = kTopic },
		KeptDeleteTopicItem(),
		ViewTlItem(),
		InspectorItem(),
	};
	result.defaults = u""
		"mute,silent,online_notify,peek_last_seen,ghost,|,"
		"info,secret_start,create_topic,view_as_topics,jump_first,bookmarks,"
		"deleted,pinned_bar,discussion,direct_messages,translate,|,"
		"[For me#forme:alias,local_name,hidden_words,background,"
		"download_folder],|,"
		"manage,manage_topic,boost,story_archive,create_poll,create_todo,"
		"theme,export,no_forwards,support_info,close_topic,|,"
		"report,remove_mine,clear_history,delete_chat,leave,kept_delete_chat,"
		"delete_topic,kept_delete_topic,|,"
		"[Tools#tools:view_as_tl,mtp_inspector]"_q;
	result.upstream = u""
		"mute,|,"
		"ghost,silent,online_notify,peek_last_seen,create_topic,info,"
		"secret_start,jump_first,bookmarks,"
		"pinned_bar,manage_topic,alias,local_name,hidden_words,"
		"view_as_topics,manage,story_archive,support_info,boost,"
		"create_poll,create_todo,theme,background,download_folder,"
		"no_forwards,discussion,direct_messages,export,deleted,translate,"
		"report,remove_mine,clear_history,delete_chat,leave,kept_delete_chat,"
		"close_topic,delete_topic,kept_delete_topic,"
		"view_as_tl,mtp_inspector"_q;
	result.minimal = u""
		"mute,|,"
		"info,manage,manage_topic,|,"
		"clear_history,delete_chat,leave,kept_delete_chat,delete_topic,"
		"kept_delete_topic"_q;
	result.power = u""
		"mute,silent,online_notify,peek_last_seen,ghost,|,"
		"info,secret_start,create_topic,view_as_topics,jump_first,bookmarks,"
		"deleted,pinned_bar,discussion,direct_messages,translate,|,"
		"alias,local_name,hidden_words,background,download_folder,|,"
		"manage,manage_topic,boost,story_archive,create_poll,create_todo,"
		"theme,export,no_forwards,support_info,close_topic,|,"
		"report,remove_mine,clear_history,delete_chat,leave,kept_delete_chat,"
		"delete_topic,kept_delete_topic,|,"
		"view_as_tl,mtp_inspector"_q;
	return result;
}

[[nodiscard]] MenuInfo ChatRowMenu() {
	auto result = MenuInfo{
		.kind = MenuKind::ChatRow,
		.id = u"chat-row"_q,
		.name = [] { return Lower(u"Chat list menu"_q); },
		.contexts = PeerContexts(),
	};
	result.items = {
		{ .key = u"new_window"_q, .phrases = {
			P([](int) { return tr::lng_context_new_window(tr::now); },
				st::menuIconNewWindow),
		}, .contexts = kUsers | kChats | kTopic },
		{ .key = u"ungroup"_q, .phrases = {
			P([](int) { return tr::lng_community_ungroup(tr::now); },
				st::menuIconExpand),
		}, .contexts = kGroup },
		{ .key = u"hide_promotion"_q, .phrases = {
			P([](int) { return tr::lng_context_hide_psa(tr::now); },
				st::menuIconRemove),
		}, .contexts = kChannel },
		{ .key = u"archive"_q, .phrases = {
			P([](int) { return tr::lng_archived_add(tr::now); },
				st::menuIconArchive),
			P([](int) { return tr::lng_archived_remove(tr::now); },
				st::menuIconUnarchive),
		}, .contexts = kUsers | kChats },
		{ .key = u"pin"_q, .phrases = {
			P([](int) { return tr::lng_context_pin_to_top(tr::now); },
				st::menuIconPin),
			P([](int) { return tr::lng_context_unpin_from_top(tr::now); },
				st::menuIconUnpin),
		}, .contexts = kUsers | kChats | kTopic },
		{ .key = u"info"_q, .label = [] {
			return Lower(u"View info"_q);
		}, .phrases = InfoPhrases(), .contexts = kUsers | kChats | kTopic },
		{ .key = u"mute"_q, .phrases = MutePhrases(),
			.contexts = kUsers | kChats | kTopic,
			.flags = MenuItemFlag::Submenu | MenuItemFlag::TopLevel },
		{ .key = u"mark_read"_q, .phrases = {
			P([](int) { return tr::lng_context_mark_read(tr::now); },
				st::menuIconMarkRead),
			P([](int) { return tr::lng_context_mark_unread(tr::now); },
				st::menuIconMarkUnread),
		}, .contexts = kUsers | kChats | kTopic },
		{ .key = u"close_topic"_q, .phrases = TopicClosePhrases(),
			.contexts = kTopic },
		{ .key = u"add_to_folder"_q, .phrases = {
			P([](int) { return tr::lng_filters_menu_add(tr::now); },
				st::menuIconAddToFolder),
		}, .contexts = kUsers | kChats,
			.flags = MenuItemFlag::Submenu | MenuItemFlag::TopLevel },
		{ .key = u"block"_q, .phrases = BlockPhrases(), .contexts = kUsers },
		{ .key = u"ban"_q, .phrases = BanPhrases(), .contexts = kPrivate },
		RemoveMineItem(),
		{ .key = u"clear_history"_q, .phrases = {
			P([](int) { return tr::lng_profile_clear_history(tr::now); },
				st::menuIconClear),
		}, .contexts = kUsers | kGroup },
		{ .key = u"delete_chat"_q, .phrases = DeleteChatPhrases(),
			.contexts = kUsers | kChats },
		{ .key = u"leave"_q, .phrases = LeavePhrases(),
			.contexts = kChats },
		{ .key = u"delete_topic"_q, .phrases = {
			P([](int) { return tr::lng_forum_topic_delete(tr::now); },
				st::menuIconDeleteAttention),
		}, .contexts = kTopic },
		KeptDeleteChatItem(),
		KeptDeleteTopicItem(),
		ViewTlItem(),
		InspectorItem(),
	};
	result.upstream = u""
		"new_window,|,"
		"ungroup,hide_promotion,archive,pin,info,mute,mark_read,"
		"close_topic,add_to_folder,block,ban,remove_mine,clear_history,"
		"delete_chat,leave,delete_topic,kept_delete_chat,kept_delete_topic,"
		"view_as_tl,mtp_inspector"_q;
	result.defaults = u""
		"new_window,|,"
		"ungroup,hide_promotion,archive,pin,info,mute,mark_read,"
		"close_topic,add_to_folder,block,ban,remove_mine,clear_history,"
		"delete_chat,leave,kept_delete_chat,delete_topic,kept_delete_topic,|,"
		"[Tools#tools:view_as_tl,mtp_inspector]"_q;
	result.minimal = u""
		"pin,mute,mark_read,|,"
		"archive,delete_chat,leave,kept_delete_chat,delete_topic,"
		"kept_delete_topic"_q;
	result.power = u""
		"new_window,|,"
		"pin,mark_read,mute,archive,add_to_folder,info,|,"
		"ungroup,hide_promotion,close_topic,|,"
		"block,ban,remove_mine,clear_history,delete_chat,leave,"
		"kept_delete_chat,delete_topic,kept_delete_topic,|,"
		"view_as_tl,mtp_inspector"_q;
	return result;
}

[[nodiscard]] MenuInfo FolderMenu() {
	auto result = MenuInfo{
		.kind = MenuKind::FolderTab,
		.id = u"folder"_q,
		.name = [] { return Lower(u"Folder menu"_q); },
		.contexts = {
			[] { return Lower(u"Folder"_q); },
			[] { return Lower(u"All chats"_q); },
		},
	};
	result.items = {
		{ .key = u"mark_read"_q, .phrases = {
			P([](int) { return tr::lng_context_mark_read(tr::now); },
				st::menuIconMarkRead),
		}, .contexts = kFolder | kAllChats },
		{ .key = u"mute_folder"_q, .label = [] {
			return Lower(u"Mute folder"_q);
		}, .phrases = {
			P([](int) { return Lower(u"Mute folder"_q); }, st::menuIconMute),
			P([](int) { return Lower(u"Unmute folder"_q); },
				st::menuIconUnmute),
		}, .contexts = kFolder, .gate = kOptionMuteFolders },
		{ .key = u"edit_folder"_q, .phrases = {
			P([](int) { return tr::lng_filters_context_edit(tr::now); },
				st::menuIconEdit),
		}, .contexts = kFolder },
		{ .key = u"edit_folders"_q, .phrases = {
			P([](int) { return tr::lng_filters_setup_menu(tr::now); },
				st::menuIconEdit),
		}, .contexts = kAllChats },
		{ .key = u"remove"_q, .phrases = {
			P([](int) { return tr::lng_filters_context_remove(tr::now); },
				st::menuIconDeleteAttention),
		}, .contexts = kFolder },
		ViewTlItem(kFolder | kAllChats),
	};
	result.defaults = u""
		"mark_read,mute_folder,edit_folder,edit_folders,|,"
		"remove,|,"
		"[Tools#tools:view_as_tl]"_q;
	result.upstream = u""
		"edit_folder,mark_read,mute_folder,remove,edit_folders,"
		"view_as_tl"_q;
	result.minimal = u""
		"mark_read,edit_folder,edit_folders,|,"
		"remove"_q;
	result.power = u""
		"mark_read,mute_folder,edit_folder,edit_folders,|,"
		"remove,|,"
		"view_as_tl"_q;
	return result;
}

[[nodiscard]] MenuInfo ProfileMenu() {
	auto result = MenuInfo{
		.kind = MenuKind::Profile,
		.id = u"profile"_q,
		.name = [] { return Lower(u"Profile menu"_q); },
		.contexts = PeerContexts(),
	};
	result.items = {
		{ .key = u"ttl"_q, .phrases = {
			Prefix([](int) {
				return tr::lng_manage_messages_ttl_menu(tr::now);
			}, st::menuIconTTL),
		}, .contexts = kUsers | kChats },
		{ .key = u"support_info"_q, .phrases = {
			P([](int) { return u"Edit support info"_q; }, st::menuIconEdit),
		}, .contexts = kPrivate, .flags = MenuItemFlag::SupportOnly },
		{ .key = u"add_contact"_q, .phrases = {
			P([](int) { return tr::lng_info_add_as_contact(tr::now); },
				st::menuIconInvite),
		}, .contexts = kPrivate },
		{ .key = u"share_contact"_q, .phrases = {
			P([](int) { return tr::lng_info_share_contact(tr::now); },
				st::menuIconShare),
		}, .contexts = kPrivate },
		{ .key = u"edit_contact"_q, .phrases = {
			P([](int) { return tr::lng_info_edit_contact(tr::now); },
				st::menuIconEdit),
		}, .contexts = kPrivate },
		SecretStartItem(),
		AliasItem(kUsers | kChats),
		LocalNameItem(),
		HiddenWordsItem(),
		BackgroundItem(),
		DownloadFolderItem(),
		OnlineNotifyItem(),
		PeekLastSeenItem(),
		PinnedBarItem(),
		{ .key = u"bot_to_group"_q, .phrases = {
			P([](int) { return tr::lng_profile_invite_to_group(tr::now); },
				st::menuIconInvite),
			P([](int) { return tr::lng_profile_invite_to_channel(tr::now); },
				st::menuIconInvite),
			P([](int) { return tr::lng_profile_add_bot_as_admin(tr::now); },
				st::menuIconInvite),
		}, .contexts = kBot },
		{ .key = u"add_members"_q, .phrases = {
			P([](int) { return tr::lng_channel_add_members(tr::now); },
				st::menuIconInvite),
			P([](int) { return tr::lng_channel_add_users(tr::now); },
				st::menuIconInvite),
		}, .contexts = kChats },
		{ .key = u"send_gift"_q, .phrases = {
			P([](int) { return tr::lng_profile_gift_premium(tr::now); },
				st::menuIconGiftPremium),
		}, .contexts = kPrivate | kChannel },
		{ .key = u"send_money"_q, .phrases = {
			P([](int) { return tr::lng_wallet_profile_send_money(tr::now); },
				st::walletMenuIcon),
		}, .contexts = kPrivate },
		{ .key = u"statistics"_q, .phrases = {
			P([](int) { return tr::lng_stats_title(tr::now); },
				st::menuIconStats),
		}, .contexts = kChats },
		{ .key = u"boosts"_q, .phrases = {
			P([](int) { return tr::lng_boosts_title(tr::now); },
				st::menuIconBoosts),
		}, .contexts = kChats },
		{ .key = u"earn"_q, .phrases = {
			P([](int) { return tr::lng_channel_earn_title(tr::now); },
				st::menuIconEarn),
		}, .contexts = kChannel },
		{ .key = u"story_archive"_q, .phrases = {
			P([](int) { return tr::lng_stories_archive_button(tr::now); },
				st::menuIconStoriesArchiveSection),
		}, .contexts = kChannel },
		{ .key = u"manage"_q, .phrases = ManagePhrases(),
			.contexts = kChats | kBot },
		{ .key = u"personal_channel"_q, .phrases = {
			P([](int) {
				return tr::lng_edit_channel_personal_channel(tr::now);
			}, st::menuIconProfile),
		}, .contexts = kChannel },
		{ .key = u"topic_link"_q, .phrases = {
			P([](int) { return tr::lng_context_copy_topic_link(tr::now); },
				st::menuIconCopy),
		}, .contexts = kTopic },
		{ .key = u"manage_topic"_q, .phrases = ManageTopicPhrases(),
			.contexts = kTopic },
		{ .key = u"close_topic"_q, .phrases = TopicClosePhrases(),
			.contexts = kTopic },
		{ .key = u"discussion"_q, .phrases = {
			P([](int) { return tr::lng_profile_view_discussion(tr::now); },
				st::menuIconDiscussion),
		}, .contexts = kChannel },
		{ .key = u"direct_messages"_q, .phrases = {
			P([](int) { return tr::lng_profile_direct_messages(tr::now); },
				st::menuIconChatDiscuss),
		}, .contexts = kChannel },
		{ .key = u"export"_q, .phrases = ExportPhrases(),
			.contexts = kUsers | kChats | kTopic },
		{ .key = u"no_forwards"_q, .phrases = NoForwardsPhrases(),
			.contexts = kPrivate },
		{ .key = u"add_to_folder"_q, .phrases = {
			P([](int) { return tr::lng_filters_menu_add(tr::now); },
				st::menuIconAddToFolder),
		}, .contexts = kUsers | kChats,
			.flags = MenuItemFlag::Submenu | MenuItemFlag::TopLevel },
		{ .key = u"block"_q, .phrases = BlockPhrases(), .contexts = kUsers },
		{ .key = u"ban"_q, .phrases = BanPhrases(), .contexts = kPrivate },
		{ .key = u"report"_q, .phrases = {
			P([](int) { return tr::lng_profile_report(tr::now); },
				st::menuIconReport),
		}, .contexts = kChats | kBot },
		{ .key = u"leave"_q, .phrases = LeavePhrases(),
			.contexts = kChats },
		{ .key = u"delete_contact"_q, .phrases = {
			P([](int) { return tr::lng_info_delete_contact(tr::now); },
				st::menuIconDeleteAttention),
		}, .contexts = kPrivate },
		{ .key = u"delete_topic"_q, .phrases = {
			P([](int) { return tr::lng_forum_topic_delete(tr::now); },
				st::menuIconDeleteAttention),
		}, .contexts = kTopic },
		ViewTlItem(),
		InspectorItem(),
	};
	result.defaults = u""
		"ttl,|,"
		"add_contact,share_contact,edit_contact,secret_start,send_gift,"
		"send_money,bot_to_group,add_members,|,"
		"online_notify,peek_last_seen,pinned_bar,[For me#forme:alias,"
		"local_name,"
		"hidden_words,background,download_folder],|,"
		"manage,statistics,boosts,earn,story_archive,personal_channel,"
		"add_to_folder,export,no_forwards,discussion,direct_messages,"
		"topic_link,manage_topic,close_topic,support_info,|,"
		"block,ban,report,leave,delete_contact,delete_topic,|,"
		"[Tools#tools:view_as_tl,mtp_inspector]"_q;
	result.upstream = u""
		"ttl,|,"
		"support_info,add_contact,share_contact,edit_contact,secret_start,"
		"alias,"
		"local_name,hidden_words,background,download_folder,"
		"online_notify,peek_last_seen,pinned_bar,bot_to_group,add_members,"
		"send_gift,send_money,"
		"statistics,boosts,earn,story_archive,manage,personal_channel,"
		"topic_link,manage_topic,close_topic,discussion,direct_messages,"
		"export,no_forwards,add_to_folder,block,ban,report,leave,"
		"delete_contact,delete_topic,view_as_tl,mtp_inspector"_q;
	result.minimal = u""
		"add_contact,share_contact,edit_contact,|,"
		"manage,manage_topic,|,"
		"block,leave,delete_contact,delete_topic"_q;
	result.power = u""
		"ttl,|,"
		"add_contact,share_contact,edit_contact,secret_start,send_gift,"
		"send_money,bot_to_group,add_members,|,"
		"online_notify,peek_last_seen,pinned_bar,alias,local_name,"
		"hidden_words,"
		"background,download_folder,|,"
		"manage,statistics,boosts,earn,story_archive,personal_channel,"
		"add_to_folder,export,no_forwards,discussion,direct_messages,"
		"topic_link,manage_topic,close_topic,support_info,|,"
		"block,ban,report,leave,delete_contact,delete_topic,|,"
		"view_as_tl,mtp_inspector"_q;
	return result;
}

[[nodiscard]] MenuInfo SendMenu() {
	auto result = MenuInfo{
		.kind = MenuKind::Send,
		.id = u"send"_q,
		.name = [] { return Lower(u"Send menu"_q); },
		.contexts = {
			[] { return Lower(u"Message"_q); },
			[] { return Lower(u"Media"_q); },
			[] { return Lower(u"Editing a draft"_q); },
		},
	};
	const auto media = kSendMedia;
	const auto all = kSendText | kSendMedia | kSendDraft;
	result.items = {
		{ .key = u"silent"_q, .phrases = {
			Compose([](int) { return tr::lng_send_silent_message(tr::now); },
				[](const style::ComposeIcons &i) { return &i.menuMute; }),
			P([](int) { return Lower(u"Send with sound"_q); },
				st::menuIconUnmute),
		}, .contexts = all },
		{ .key = u"schedule"_q, .phrases = {
			Compose([](int) { return tr::lng_schedule_message(tr::now); },
				[](const style::ComposeIcons &i) { return &i.menuSchedule; }),
			Compose([](int) { return tr::lng_reminder_message(tr::now); },
				[](const style::ComposeIcons &i) { return &i.menuSchedule; }),
		}, .contexts = all },
		{ .key = u"when_online"_q, .phrases = {
			Compose([](int) {
				return tr::lng_scheduled_send_until_online(tr::now);
			}, [](const style::ComposeIcons &i) {
				return &i.menuWhenOnline;
			}),
		}, .contexts = kSendText | kSendMedia },
		{ .key = u"no_calc"_q, .phrases = {
			P([](int) { return Lower(u"Send without calculating"_q); },
				st::menuIconSend),
		}, .contexts = kSendText, .gate = kOptionCalcmula },
		{ .key = u"no_merge"_q, .phrases = {
			P([](int) { return Lower(u"Send as new message"_q); },
				st::menuIconAsMessages),
		}, .contexts = kSendText, .gate = kOptionMergeMessages },
		{ .key = u"attach"_q, .phrases = {
			P([](int) { return Lower(u"Attach"_q); }, st::menuIconAdd),
		}, .contexts = kSendText, .gate = kOptionDockedAttachments },
		{ .key = u"hd"_q, .phrases = {
			Compose([](int) { return tr::lng_send_high_quality(tr::now); },
				[](const style::ComposeIcons &i) {
					return &i.menuQualityHigh;
				}),
		}, .contexts = media,
			.flags = MenuItemFlag::Fixed | MenuItemFlag::Expanded },
		{ .key = u"spoiler"_q, .phrases = {
			Compose([](int) {
				return tr::lng_context_spoiler_effect(tr::now);
			}, [](const style::ComposeIcons &i) { return &i.menuSpoiler; }),
		}, .contexts = media,
			.flags = MenuItemFlag::Fixed | MenuItemFlag::Expanded },
		{ .key = u"caption"_q, .phrases = {
			Compose([](int) { return tr::lng_caption_move_up(tr::now); },
				[](const style::ComposeIcons &i) { return &i.menuAbove; }),
			Compose([](int) { return tr::lng_caption_move_down(tr::now); },
				[](const style::ComposeIcons &i) { return &i.menuBelow; }),
		}, .contexts = media, .flags = MenuItemFlag::Expanded },
		{ .key = u"cover"_q, .phrases = {
			Compose([](int) { return tr::lng_context_edit_cover(tr::now); },
				[](const style::ComposeIcons &i) { return &i.menuCover; }),
		}, .contexts = media, .flags = MenuItemFlag::Expanded },
		{ .key = u"clear_cover"_q, .phrases = {
			Compose([](int) { return tr::lng_context_clear_cover(tr::now); },
				[](const style::ComposeIcons &i) {
					return &i.menuCoverRemove;
				}),
		}, .contexts = media, .flags = MenuItemFlag::Expanded },
		{ .key = u"price"_q, .phrases = {
			Compose([](int) { return tr::lng_context_make_paid(tr::now); },
				[](const style::ComposeIcons &i) { return &i.menuPrice; }),
			Compose([](int) { return tr::lng_context_change_price(tr::now); },
				[](const style::ComposeIcons &i) { return &i.menuPrice; }),
		}, .contexts = media, .flags = MenuItemFlag::Expanded },
		{ .key = u"translate"_q, .phrases = {
			P([](int) { return Lower(u"Translate\u2026"_q); },
				st::menuIconTranslate),
		}, .contexts = kSendText | kSendDraft, .gate = kOptionTranslateOut },
		{ .key = u"draft_send"_q, .phrases = {
			P([](int) { return Lower(u"Send and remove draft"_q); },
				st::menuIconSend),
		}, .contexts = kSendDraft, .gate = kOptionDraftsMenu },
		{ .key = u"draft_silent"_q, .phrases = {
			P([](int) {
				return Lower(u"Send without sound and remove draft"_q);
			}, st::menuIconMute),
		}, .contexts = kSendDraft, .gate = kOptionDraftsMenu },
		{ .key = u"draft_schedule"_q, .phrases = {
			P([](int) { return Lower(u"Schedule and remove draft"_q); },
				st::menuIconSchedule),
		}, .contexts = kSendDraft, .gate = kOptionDraftsMenu },
		{ .key = u"save_draft"_q, .phrases = {
			P([](int) { return Lower(u"Save as draft"_q); },
				st::menuIconArchive),
			P([](int) { return Lower(u"Save as new draft"_q); },
				st::menuIconArchive),
		}, .contexts = all, .gate = kOptionDraftsMenu },
		{ .key = u"saved_drafts"_q, .label = [] {
			return Lower(u"Saved drafts"_q);
		}, .phrases = {
			Counted([](int count) {
				return Lower(u"Saved drafts (%1)"_q).arg(count);
			}, st::menuIconArchiveOpen),
		}, .contexts = all, .gate = kOptionDraftsMenu },
		{ .key = u"discarded"_q, .label = [] {
			return Lower(u"Recently discarded"_q);
		}, .phrases = {
			Counted([](int count) {
				return Lower(u"Recently discarded (%1)"_q).arg(count);
			}, st::menuIconRestore),
		}, .contexts = all, .gate = kOptionDraftsMenu },
	};
	result.defaults = u""
		"silent,schedule,when_online,no_calc,attach,|,"
		"hd,spoiler,caption,cover,clear_cover,price,|,"
		"translate,|,"
		"[Drafts#drafts:save_draft,saved_drafts,discarded,draft_send,"
		"draft_silent,draft_schedule]"_q;
	result.upstream = u""
		"silent,schedule,when_online,|,"
		"hd,spoiler,caption,cover,clear_cover,price,|,"
		"draft_send,draft_silent,draft_schedule,save_draft,saved_drafts,"
		"discarded,no_calc,translate,attach"_q;
	result.minimal = u""
		"silent,schedule,when_online,|,"
		"hd,spoiler,caption,cover,clear_cover,price"_q;
	result.power = u""
		"silent,schedule,when_online,no_calc,attach,|,"
		"hd,spoiler,caption,cover,clear_cover,price,|,"
		"translate,|,"
		"draft_send,draft_silent,draft_schedule,save_draft,saved_drafts,"
		"discarded"_q;
	return result;
}

[[nodiscard]] MenuInfo FieldMenu() {
	auto result = MenuInfo{
		.kind = MenuKind::Field,
		.id = u"field"_q,
		.name = [] { return Lower(u"Message field menu"_q); },
		.contexts = {
			[] { return Lower(u"With text"_q); },
			[] { return Lower(u"Empty"_q); },
		},
	};
	result.items = {
		{ .key = u"undo"_q, .phrases = {
			Named("edit-undo", [](int) { return Lower(u"Undo"_q); }),
		} },
		{ .key = u"redo"_q, .phrases = {
			Named("edit-redo", [](int) { return Lower(u"Redo"_q); }),
		} },
		{ .key = u"cut"_q, .phrases = {
			Named("edit-cut", [](int) { return Lower(u"Cut"_q); }),
		}, .contexts = kFieldText },
		{ .key = u"copy"_q, .phrases = {
			Named("edit-copy", [](int) { return Lower(u"Copy"_q); }),
		}, .contexts = kFieldText },
		{ .key = u"paste"_q, .phrases = {
			Named("edit-paste", [](int) { return Lower(u"Paste"_q); }),
		} },
		{ .key = u"delete"_q, .phrases = {
			Named("edit-delete", [](int) { return Lower(u"Delete"_q); }),
		}, .contexts = kFieldText },
		{ .key = u"select_all"_q, .phrases = {
			Named("select-all", [](int) { return Lower(u"Select all"_q); }),
		}, .contexts = kFieldText },
		{ .key = u"formatting"_q, .phrases = {
			{ .text = [](int) { return tr::lng_menu_formatting(tr::now); } },
		}, .contexts = kFieldText,
			.flags = MenuItemFlag::Submenu | MenuItemFlag::TopLevel },
		{ .key = u"translate"_q, .phrases = {
			{ .text = [](int) { return Lower(u"Translate\u2026"_q); } },
		}, .contexts = kFieldText, .gate = kOptionTranslateOut },
		{ .key = u"link_preview"_q, .phrases = {
			{ .text = [](int) { return Lower(u"Add a link preview…"_q); } },
		}, .contexts = kFieldText, .gate = kOptionLinkPreviewMenu },
	};
	result.defaults = u""
		"undo,redo,|,"
		"cut,copy,paste,delete,|,"
		"select_all,|,"
		"formatting,|,"
		"translate,link_preview"_q;
	result.upstream = u""
		"undo,redo,|,"
		"cut,copy,paste,delete,|,"
		"select_all,|,"
		"formatting,|,"
		"translate,|,"
		"link_preview"_q;
	result.minimal = u""
		"undo,redo,|,"
		"cut,copy,paste,delete,|,"
		"select_all,|,"
		"formatting"_q;
	if (Mobile::Enabled()) {
		result.items.push_back({ .key = u"select"_q, .phrases = {
			Named("select-word", [](int) { return Lower(u"Select"_q); }),
		}, .contexts = kFieldText });
		const auto all = u"select_all"_q;
		const auto both = u"select,select_all"_q;
		result.defaults.replace(all, both);
		result.upstream.replace(all, both);
		result.minimal.replace(all, both);
	}
	result.power = result.defaults;
	return result;
}

[[nodiscard]] MenuItemInfo SideItem(
		QString key,
		QString (*label)(),
		const style::icon &icon,
		const char *gate = nullptr,
		MenuItemFlags flags = {}) {
	return Tagged(std::move(key), label, &icon, 0, gate, flags);
}

[[nodiscard]] MenuInfo SideMenu() {
	auto result = MenuInfo{
		.kind = MenuKind::Side,
		.id = u"side"_q,
		.name = [] { return Lower(u"Side menu"_q); },
	};
	result.items = {
		SideItem(
			u"archive"_q,
			[] { return tr::lng_archived_name(tr::now); },
			st::menuIconArchiveOpen),
		SideItem(
			u"my_profile"_q,
			[] { return tr::lng_menu_my_profile(tr::now); },
			st::menuIconProfile),
		SideItem(
			u"bots"_q,
			[] { return Lower(u"Menu bots"_q); },
			st::menuIconBot,
			nullptr,
			MenuItemFlag::Group),
		SideItem(
			u"new_group"_q,
			[] { return tr::lng_create_group_title(tr::now); },
			st::menuIconGroups),
		SideItem(
			u"new_channel"_q,
			[] { return tr::lng_create_channel_title(tr::now); },
			st::menuIconChannel),
		SideItem(
			u"contacts"_q,
			[] { return tr::lng_menu_contacts(tr::now); },
			st::menuIconUserShow),
		SideItem(
			u"calls"_q,
			[] { return tr::lng_menu_calls(tr::now); },
			st::menuIconPhone),
		SideItem(
			u"saved"_q,
			[] { return tr::lng_saved_messages(tr::now); },
			st::menuIconSavedMessages),
		SideItem(
			u"money"_q,
			[] { return tr::lng_wallet_menu(tr::now); },
			st::walletMenuIcon),
		SideItem(
			u"news"_q,
			[] { return tr::lng_menu_news(tr::now); },
			st::menuIconNews),
		SideItem(
			u"settings"_q,
			[] { return tr::lng_menu_settings(tr::now); },
			st::menuIconSettings),
		SideItem(
			u"night_mode"_q,
			[] { return tr::lng_menu_night_mode(tr::now); },
			st::menuIconNightMode),
		SideItem(
			u"notifications"_q,
			[] { return Lower(u"Notifications"_q); },
			st::menuIconNotifications,
			kOptionNotices),
		SideItem(
			u"ghost"_q,
			[] { return Lower(u"Ghost mode"_q); },
			st::menuIconStealth,
			kOptionGhostInMenu,
			MenuItemFlag::DefaultGate),
		SideItem(
			u"streamer"_q,
			[] { return Lower(u"Streamer mode"_q); },
			st::menuIconStartStream,
			kOptionStreamerModeInMenu,
			MenuItemFlag::DefaultGate),
		SideItem(
			u"gift_studio"_q,
			[] { return Lower(u"Gift studio"_q); },
			st::menuIconPalette,
			kOptionGiftStudioMainMenu,
			MenuItemFlag::DefaultGate),
		SideItem(
			u"scripts"_q,
			[] { return Lower(u"Script items"_q); },
			st::menuIconExperimental,
			nullptr,
			MenuItemFlag::Group),
	};
	result.defaults = u""
		"archive,|,"
		"my_profile,bots,|,"
		"new_group,new_channel,contacts,calls,saved,money,news,settings,"
		"night_mode,|,"
		"notifications,ghost,streamer,gift_studio,|,"
		"scripts"_q;
	result.upstream = result.defaults;
	result.minimal = u""
		"archive,|,"
		"my_profile,|,"
		"contacts,saved,|,"
		"settings,night_mode"_q;
	result.power = result.defaults;
	return result;
}

[[nodiscard]] MenuInfo TrayMenu() {
	auto result = MenuInfo{
		.kind = MenuKind::Tray,
		.id = u"tray"_q,
		.name = [] { return Lower(u"Tray menu"_q); },
	};
	auto accounts = Tagged(
		u"accounts"_q,
		[] { return Lower(u"Accounts"_q); },
		nullptr,
		0,
		nullptr,
		MenuItemFlag::Group);
	accounts.active = Platform::IsMac();
	result.items = {
		Tagged(
			u"show_hide"_q,
			[] {
				return tr::lng_minimize_to_tray(tr::now)
					+ u" / "_q
					+ tr::lng_open_from_tray(tr::now);
			},
			nullptr,
			0),
		Tagged(
			u"notifications"_q,
			[] {
				return tr::lng_disable_notifications_from_tray(tr::now)
					+ u" / "_q
					+ tr::lng_enable_notifications_from_tray(tr::now);
			},
			nullptr,
			0),
		Tagged(
			u"scripts"_q,
			[] { return Lower(u"Script items"_q); },
			nullptr,
			0,
			nullptr,
			MenuItemFlag::Group),
		Tagged(
			u"quit"_q,
			[] { return tr::lng_quit_from_tray(tr::now); },
			nullptr,
			0),
		std::move(accounts),
	};
	result.defaults = u"show_hide,notifications,scripts,quit,accounts"_q;
	result.upstream = result.defaults;
	result.minimal = u"show_hide,quit"_q;
	result.power = result.defaults;
	return result;
}

[[nodiscard]] std::vector<MenuInfo> &Menus() {
	static auto result = std::vector<MenuInfo>{
		MessageMenu(),
		ChatMenu(),
		ChatRowMenu(),
		FolderMenu(),
		ProfileMenu(),
		SendMenu(),
		FieldMenu(),
		SideMenu(),
		TrayMenu(),
	};
	return result;
}

} // namespace

const std::vector<MenuKind> &MenuKinds() {
	static const auto result = std::vector<MenuKind>{
		MenuKind::Message,
		MenuKind::Chat,
		MenuKind::ChatRow,
		MenuKind::FolderTab,
		MenuKind::Profile,
		MenuKind::Send,
		MenuKind::Field,
		MenuKind::Side,
		MenuKind::Tray,
	};
	return result;
}

const MenuInfo &LookupMenu(MenuKind kind) {
	const auto &menus = Menus();
	const auto i = ranges::find(menus, kind, &MenuInfo::kind);
	Assert(i != end(menus));
	return *i;
}

const MenuInfo *LookupMenu(const QString &id) {
	const auto &menus = Menus();
	const auto i = ranges::find(menus, id, &MenuInfo::id);
	return (i != end(menus)) ? &*i : nullptr;
}

const MenuItemInfo *LookupMenuItem(MenuKind kind, const QString &key) {
	const auto &items = LookupMenu(kind).items;
	const auto i = ranges::find(items, key, &MenuItemInfo::key);
	return (i != end(items)) ? &*i : nullptr;
}

QString MenuSubmenuTitle(const QString &title) {
	const auto known = {
		u"Submenu"_q,
		u"For me"_q,
		u"Tools"_q,
		u"Drafts"_q,
	};
	return ranges::contains(known, title) ? Lower(title) : LowerOnly(title);
}

QString MenuItemLabel(const MenuItemInfo &item) {
	if (item.label) {
		return item.label();
	} else if (!item.text.isEmpty()) {
		return item.text;
	} else if (!item.phrases.empty() && item.phrases.front().text) {
		return item.phrases.front().text(1);
	}
	return item.key;
}

const style::icon *MenuItemIcon(const MenuItemInfo &item) {
	if (item.icon) {
		return item.icon;
	} else if (IsScriptMenuKey(item.key)) {
		return &st::menuIconExperimental;
	}
	return item.phrases.empty() ? nullptr : item.phrases.front().icon;
}

bool IsScriptMenuKey(const QString &key) {
	return key.startsWith(u"script."_q);
}

void SetScriptMenuItem(
		MenuKind kind,
		const QString &key,
		const QString &text,
		bool active,
		const style::icon *icon) {
	auto &menus = Menus();
	const auto menu = ranges::find(menus, kind, &MenuInfo::kind);
	if (menu == end(menus) || !IsScriptMenuKey(key)) {
		return;
	}
	auto &items = menu->items;
	const auto i = ranges::find(items, key, &MenuItemInfo::key);
	if (i != end(items)) {
		i->text = text;
		i->active = active;
		if (active) {
			i->icon = icon;
		}
	} else if (active) {
		items.push_back(MenuItemInfo{
			.key = key,
			.text = text,
			.icon = icon,
		});
	}
}

const style::icon *MenuSubmenuIcon(const QString &name) {
	if (name == u"copy"_q) {
		return &st::menuIconCopy;
	} else if (name == u"tele"_q) {
		return &st::menuIconExperimental;
	} else if (name == u"tools"_q) {
		return &st::menuIconSettings;
	} else if (name == u"forme"_q) {
		return &st::menuIconPersonal;
	} else if (name == u"drafts"_q) {
		return &st::menuIconArchiveOpen;
	} else if (name == u"bookmark"_q) {
		return &st::menuIconSavedMessages;
	}
	return nullptr;
}

} // namespace Tele
