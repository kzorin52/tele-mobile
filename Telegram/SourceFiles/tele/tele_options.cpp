#include "tele/tele_options.h"

#include "base/options.h"
#include "base/platform/base_platform_info.h"
#include "tele/tele_title_template.h"

namespace Tele {

const char kOptionHideStories[] = "tele-hide-stories";
const char kOptionInvisibleStories[] = "tele-invisible-stories";
const char kOptionNoReadMetrics[] = "tele-no-read-metrics";
const char kOptionHideBotPreviews[] = "tele-hide-bot-previews";
const char kOptionGhost[] = "tele-ghost";
const char kOptionGhostInMenu[] = "tele-ghost-in-menu";
const char kOptionGhostRead[] = "tele-ghost-read";
const char kOptionGhostReadOnReply[] = "tele-ghost-read-on-reply";
const char kOptionGhostTyping[] = "tele-ghost-typing";
const char kOptionGhostOnline[] = "tele-ghost-online";
const char kOptionGhostSchedule[] = "tele-ghost-schedule";
const char kOptionGhostSchedulePending[] = "tele-ghost-schedule-pending";
const char kOptionGhostStories[] = "tele-ghost-stories";
const char kOptionGhostChats[] = "tele-ghost-chats";
const char kOptionButtonPayloads[] = "tele-button-payloads";
const char kOptionCopyButtonData[] = "tele-copy-button-data";
const char kOptionAutoUpdate[] = "tele-auto-update";
const char kOptionClassicUpdateButton[] = "tele-classic-update-button";
const char kOptionShowChangelog[] = "tele-show-changelog";
const char kOptionChangelogShown[] = "tele-changelog-shown";
const char kOptionChangelogAccounts[] = "tele-changelog-accounts";
const char kOptionKnownSettings[] = "tele-known-settings";
const char kOptionGroupQuickReplies[] = "tele-group-quick-replies";
const char kOptionQuickRepliesByName[] = "tele-quick-replies-by-name";
const char kOptionRegexSearch[] = "tele-regex-search";
const char kOptionSearchTypes[] = "tele-search-types";
const char kOptionPlainSearchCalendar[] = "tele-plain-search-calendar";
const char kOptionCalendarFirstMessage[] = "tele-calendar-first-message";
const char kOptionReturnAfterJumps[] = "tele-return-after-jumps";
const char kOptionMutualContactMark[] = "tele-mutual-contact-mark";
const char kOptionTranslitGlobalSearch[] = "tele-translit-global-search";
const char kOptionBubbleBadges[] = "tele-bubble-badges";
const char kOptionOnlineInBigGroups[] = "tele-online-in-big-groups";
const char kOptionHideCalls[] = "tele-hide-calls";
const char kOptionCallButton[] = "tele-call-button";
const char kOptionGroupCallButton[] = "tele-group-call-button";
const char kOptionLowercase[] = "tele-lowercase";
const char kOptionScaleOnePercent[] = "tele-scale-1";
const char kOptionSmallWindow[] = "tele-small-window";
const char kOptionRoundedWindowCorners[] = "tele-rounded-window-corners";
const char kOptionAvatarShape[] = "tele-avatar-shape";
const char kOptionFontFix[] = "tele-font-fix";
const char kOptionClassicOpenSans[] = "tele-classic-open-sans";
const char kOptionForceWallet[] = "tele-force-wallet";
const char kOptionWalletRotate[] = "tele-wallet-rotate";
const char kOptionWalletKeepOld[] = "tele-wallet-keep-old";
const char kOptionWalletPrivateKeys[] = "tele-wallet-private-keys";
const char kOptionWalletCopyWords[] = "tele-wallet-copy-words";
const char kOptionSecretChats[] = "tele-secret-chats";
const char kOptionHideSponsored[] = "tele-hide-sponsored";
const char kOptionHideProxySponsor[] = "tele-hide-proxy-sponsor";
const char kOptionNoLinkWarning[] = "tele-no-link-warning";
const char kOptionOpenLinksInApps[] = "tele-open-links-in-apps";
const char kOptionAppLinks[] = "tele-app-links";
const char kOptionCleanOpenedLinks[] = "tele-clean-opened-links";
const char kOptionCleanSentLinks[] = "tele-clean-sent-links";
const char kOptionRemoveInvisibleCopyLinks[] = "tele-remove-invisible-copy-links";
const char kOptionLinkPreviews[] = "tele-link-previews";
const char kOptionLinkPreviewMenu[] = "tele-link-preview-menu";
const char kOptionHideAllChats[] = "tele-hide-all-chats";
const char kOptionHideCommunities[] = "tele-hide-communities";
const char kOptionHideGiftOffers[] = "tele-hide-gift-offers";
const char kOptionHideSimilar[] = "tele-hide-similar";
const char kOptionHideSimilarJoin[] = "tele-hide-similar-join";
const char kOptionHideSimilarProfile[] = "tele-hide-similar-profile";
const char kOptionJumpToFirst[] = "tele-jump-to-first";
const char kOptionStaticUserpicsList[] = "tele-static-userpics-list";
const char kOptionHideListPreviews[] = "tele-hide-list-previews";
const char kOptionChatListNoReorderAnimation[] = "tele-chat-list-no-reorder-animation";
const char kOptionReduceMotion[] = "tele-reduce-motion";
const char kOptionReduceMotionSaved[] = "tele-reduce-motion-saved";
const char kOptionSnow[] = "tele-snow";
const char kOptionSettingsLinkPreviews[] = "tele-settings-link-previews";
const char kOptionRichMessageLength[] = "tele-rich-message-length";
const char kOptionRichShowMore[] = "tele-rich-show-more";
const char kOptionTonSitesInBrowser[] = "tele-ton-sites-in-browser";
const char kOptionTonAddressExplorer[] = "tele-ton-address-explorer";
const char kOptionChatListPlaceholder[] = "tele-placeholder-chats";
const char kOptionFoldersPlaceholder[] = "tele-placeholder-folders";
const char kOptionPackPlaceholders[] = "tele-placeholder-packs";
const char kOptionLinkPreviewShine[] = "tele-placeholder-link-preview";
const char kOptionPeopleListPlaceholders[] = "tele-placeholder-people";
const char kOptionLoadingPlaceholders[] = "tele-placeholder-loading";
const char kOptionListKeys[] = "tele-list-keys";
const char kOptionSmoothScroll[] = "tele-smooth-scroll";
const char kOptionScrollStats[] = "tele-scroll-stats";
const char kOptionScrollZoom[] = "tele-scroll-zoom";
const char kOptionViewerMouseBack[] = "tele-viewer-mouse-back";
const char kOptionStaticUserpicsChats[] = "tele-static-userpics-chats";
const char kOptionHideMentionsButton[] = "tele-hide-mentions-button";
const char kOptionHideReactionsButton[] = "tele-hide-reactions-button";
const char kOptionReactionsStripCount[] = "tele-reactions-strip-count";
const char kOptionReactionsOrder[] = "tele-reactions-order";
const char kOptionNoAi[] = "tele-no-ai";
const char kOptionNoMoney[] = "tele-no-money";
const char kOptionNoWidgets[] = "tele-no-widgets";
const char kOptionNoNews[] = "tele-no-news";
const char kOptionMoneyHideBalances[] = "tele-money-hide-balances";
const char kOptionIncomingTransfersNotify[] = "tele-money-incoming-notify";
const char kOptionIncomingTransfersBadge[] = "tele-money-incoming-badge";
const char kOptionHideStakingOffer[] = "tele-hide-staking-offer";
const char kOptionEmojiPanelClick[] = "tele-emoji-panel-click";
const char kOptionAttachMenuClick[] = "tele-attach-menu-click";
const char kOptionPinSets[] = "tele-pin-sets";
const char kOptionStickerZip[] = "tele-sticker-zip";
const char kOptionStickerZipSettings[] = "tele-sticker-zip-settings";
const char kOptionFileNameTemplate[] = "tele-file-name";
const char kOptionMediaPastLimit[] = "tele-media-past-limit";
const char kOptionStickerFormats[] = "tele-sticker-formats";
const char kOptionShowGiftIds[] = "tele-show-gift-ids";
const char kOptionShowRegularGiftIds[] = "tele-show-regular-gift-ids";
const char kOptionGiftQuantity[] = "tele-gift-quantity";
const char kOptionSeeTgButton[] = "tele-seetg-button";
const char kOptionGiftSearch[] = "tele-gift-search";
const char kOptionStarsTools[] = "tele-stars-tools";
const char kOptionNoCollectibleTooltip[] = "tele-no-collectible-tooltip";
const char kOptionGiftHiddenDim[] = "tele-gift-hidden-dim";
const char kOptionGiftSelect[] = "tele-gift-select";
const char kOptionGiftStudioMenu[] = "tele-gift-studio-menu";
const char kOptionGiftStudioMainMenu[] = "tele-gift-studio-main-menu";
const char kOptionGiftFakeUpgrade[] = "tele-gift-fake-upgrade";
const char kOptionPeerIdsWithoutSpaces[] = "tele-peer-ids-without-spaces";
const char kOptionBotApiPeerIds[] = "tele-bot-api-peer-ids";
const char kOptionStickerSetOwner[] = "tele-sticker-set-owner";
const char kOptionShowDc[] = "tele-show-dc";
const char kOptionMergeIdDc[] = "tele-merge-id-dc";
const char kOptionMediaUploadDate[] = "tele-media-upload-date";
const char kOptionMessageIdMenu[] = "tele-message-id-menu";
const char kOptionShortMediaPosition[] = "tele-short-media-position";
const char kOptionMusicQuality[] = "tele-music-quality";
const char kOptionEditTime[] = "tele-edit-time";
const char kOptionForwardOriginalDate[] = "tele-forward-original-date";
const char kOptionHideIgnored[] = "tele-hide-ignored";
const char kOptionMuteIgnored[] = "tele-mute-ignored";
const char kOptionIgnoreInMenu[] = "tele-ignore-in-menu";
const char kOptionIgnoredUsers[] = "tele-ignored-users";
const char kOptionHiddenWords[] = "tele-hidden-words";
const char kOptionMessageSeconds[] = "tele-message-seconds";
const char kOptionEditHistory[] = "tele-edit-history";
const char kOptionEditHistoryPersist[] = "tele-edit-history-persist";
const char kOptionReadLog[] = "tele-read-log";
const char kOptionKeepDeleted[] = "tele-keep-deleted";
const char kOptionKeepDeletedBots[] = "tele-keep-deleted-bots";
const char kOptionKeepDeletedSaved[] = "tele-keep-deleted-saved";
const char kOptionKeepDeletedOwn[] = "tele-keep-deleted-own";
const char kOptionKeepDeletedChats[] = "tele-keep-deleted-chats";
const char kOptionRecoverForwarded[] = "tele-recover-forwarded";
const char kOptionKeepDeletedPersist[] = "tele-keep-deleted-persist";
const char kOptionDeletedIcon[] = "tele-deleted-icon";
const char kOptionDeletedOutOfLists[] = "tele-deleted-out-of-lists";
const char kOptionDeletedReply[] = "tele-deleted-reply";
const char kOptionDeletedQuoteName[] = "tele-deleted-quote-name";
const char kOptionSavedHistoryPeriod[] = "tele-saved-history-period";
const char kOptionRevealSpoilers[] = "tele-reveal-spoilers";
const char kOptionCodeLineNumbers[] = "tele-code-line-numbers";
const char kOptionHideBubbleTails[] = "tele-hide-bubble-tails";
const char kOptionBubblePadding[] = "tele-bubble-padding";
const char kOptionNoEmojiOutline[] = "tele-no-emoji-outline";
const char kOptionBiggerRoundVideos[] = "tele-bigger-round-videos";
const char kOptionRoundSeekAnywhere[] = "tele-round-seek-anywhere";
const char kOptionCopyProtected[] = "tele-copy-protected";
const char kOptionRichQuote[] = "tele-rich-quote";
const char kOptionMultiQuote[] = "tele-multi-quote";
const char kOptionPromoteReplyQuotes[] = "tele-promote-reply-quotes";
const char kOptionKeepSecretMedia[] = "tele-keep-secret-media";
const char kOptionScreenshotSecretMedia[] = "tele-screenshot-secret-media";
const char kOptionAllowScreenCapture[] = "tele-allow-screen-capture";
const char kOptionStreamerMode[] = "tele-streamer-mode";
const char kOptionStreamerModeInMenu[] = "tele-streamer-mode-in-menu";
const char kOptionViewAsTl[] = "tele-view-as-tl";
const char kOptionParallelUploads[] = "tele-parallel-uploads";
const char kOptionCalcmula[] = "tele-calcmula";
const char kOptionCalcmulaPreview[] = "tele-calcmula-preview";
const char kOptionCalcmulaInline[] = "tele-calcmula-inline";
const char kOptionTranslateOut[] = "tele-translate-out";
const char kOptionCopyEmojiId[] = "tele-copy-emoji-id";
const char kOptionCopyFilePath[] = "tele-copy-file-path";
const char kOptionRestrictMenu[] = "tele-restrict-menu";
const char kOptionCopyMarkdown[] = "tele-copy-markdown";
const char kOptionRmbBesideBubble[] = "tele-rmb-beside-bubble";
const char kOptionSideMenuRightClick[] = "tele-side-menu-right-click";
const char kOptionShot[] = "tele-shot";
const char kOptionShotView[] = "tele-shot-view";
const char kOptionServerUrl[] = "tele-server-url";
const char kOptionServerUsernames[] = "tele-server-usernames";
const char kOptionNoticesServer[] = "tele-notices-server";
const char kOptionTitleTemplate[] = "tele-title";
const char kOptionWindowTitleTemplate[] = "tele-window-title";
const char kOptionTitleBuildHash[] = "tele-title-build-hash";
const char kOptionMenuLayouts[] = "tele-menu-layouts";
const char kOptionMessageMenuLegacy[] = "tele-message-menu";
const char kOptionSentToBottom[] = "tele-sent-to-bottom";
const char kOptionNoTextSendingAnimation[] = "tele-no-text-sending-animation";
const char kOptionQueueBehindMedia[] = "tele-queue-behind-media";
const char kOptionSendOlderReplies[] = "tele-send-older-replies";
const char kOptionDoubleEnterSend[] = "tele-double-enter-send";
const char kOptionInlineWithoutVia[] = "tele-inline-without-via";
const char kOptionInlineAsText[] = "tele-inline-as-text";
const char kOptionStartParam[] = "tele-start-param";
const char kOptionHideBotEdited[] = "tele-hide-bot-edited";
const char kOptionTrustedAppLinks[] = "tele-trusted-app-links";
const char kOptionWebAppsNoFullscreen[] = "tele-webapps-no-fullscreen";
const char kOptionNoRichPastePrompt[] = "tele-no-rich-paste-prompt";
const char kOptionLiveMarkdown[] = "tele-live-markdown";
const char kOptionWrapSelectedText[] = "tele-wrap-selected-text";
const char kOptionAutoCloseBrackets[] = "tele-auto-close-brackets";
const char kOptionKeepIndentation[] = "tele-keep-indentation";
const char kOptionIndentSelectedLines[] = "tele-indent-selected-lines";
const char kOptionComposerIndentation[] = "tele-composer-indentation";
const char kOptionCycleCodeFormatting[] = "tele-cycle-code-formatting";
const char kOptionMergeMessages[] = "tele-merge-messages";
const char kOptionMergeWindow[] = "tele-merge-window";
const char kOptionMergeSeparator[] = "tele-merge-separator";
const char kOptionMergeCustomSeparator[] = "tele-merge-custom-separator";
const char kOptionHideGiftButton[] = "tele-hide-gift-button";
const char kOptionHideBirthdays[] = "tele-hide-birthdays";
const char kOptionSilentByDefault[] = "tele-silent-by-default";
const char kOptionSilentPerChat[] = "tele-silent-per-chat";
const char kOptionOnlineNotify[] = "tele-online-notify";
const char kOptionPeekLastSeen[] = "tele-peek-last-seen";
const char kOptionObservedActivity[] = "tele-observed-activity";
const char kOptionTypingHiddenLastSeen[] = "tele-typing-hidden-last-seen";
const char kOptionNotices[] = "tele-notices";
const char kOptionNoticesLimits[] = "tele-notices-limits";
const char kOptionNoticesLogLimits[] = "tele-notices-log-limits";
const char kOptionNoticesTeleToasts[] = "tele-notices-tele-toasts";
const char kOptionNoticesCopies[] = "tele-notices-copies";
const char kOptionNoticesMentions[] = "tele-notices-mentions";
const char kOptionNoticesScripts[] = "tele-notices-scripts";
const char kOptionSilenceChats[] = "tele-silence-chats";
const char kOptionMuteFolders[] = "tele-mute-folders";
const char kOptionVoiceQuality[] = "tele-voice-quality";
const char kOptionConfirmSend[] = "tele-confirm-send";
const char kOptionConfirmStickers[] = "tele-confirm-stickers";
const char kOptionConfirmGifs[] = "tele-confirm-gifs";
const char kOptionConfirmVoice[] = "tele-confirm-voice";
const char kOptionPunctualScheduled[] = "tele-punctual-scheduled";
const char kOptionHdPhotos[] = "tele-hd-photos";
const char kOptionPadPhotos[] = "tele-pad-photos";
const char kOptionPhotoQuality[] = "tele-photo-quality";
const char kOptionThinBrush[] = "tele-thin-brush";
const char kOptionGifVideo[] = "tele-gif-video";
const char kOptionSilentVideoAs[] = "tele-silent-video-as";
const char kOptionAudioVoice[] = "tele-audio-voice";
const char kOptionDownloadsPerChat[] = "tele-downloads-per-chat";
const char kOptionDownloadsMaxAge[] = "tele-downloads-max-age";
const char kOptionDownloadsMaxSize[] = "tele-downloads-max-size";
const char kOptionChatBackgrounds[] = "tele-chat-backgrounds";
const char kOptionBackgroundMenu[] = "tele-background-menu";
const char kOptionUsernameAliases[] = "tele-username-aliases";
const char kOptionAliasMenu[] = "tele-alias-menu";
const char kOptionPinnedBarMenu[] = "tele-pinned-bar-menu";
const char kOptionSelectMany[] = "tele-select-many";
const char kOptionQuickView[] = "tele-quick-view";
const char kOptionSaveSelected[] = "tele-save-selected";
const char kOptionSaveSelectedFolder[] = "tele-save-selected-folder";
const char kOptionNoPhoneInHeader[] = "tele-no-phone-in-header";
const char kOptionNftPurchasePrice[] = "tele-nft-purchase-price";
const char kOptionLinkRewrites[] = "tele-link-rewrites";
const char kOptionRewritePreviewOnly[] = "tele-rewrite-preview-only";
const char kOptionLocalNames[] = "tele-local-names";
const char kOptionLocalNameMenu[] = "tele-local-name-menu";
const char kOptionAppIcon[] = "tele-app-icon";
const char kOptionTrayIcon[] = "tele-tray-icon";
const char kOptionLanguage[] = "tele-language";
const char kOptionLocalDrafts[] = "tele-local-drafts";
const char kOptionDraftsMenu[] = "tele-drafts-menu";
const char kOptionLocalPins[] = "tele-local-pins";
const char kOptionDockedAttachments[] = "tele-docked-attachments";
const char kOptionDockedGrid[] = "tele-docked-grid";
const char kOptionResizableField[] = "tele-resizable-field";
const char kOptionFieldHeight[] = "tele-field-height";
const char kOptionLocalFolders[] = "tele-local-folders";
const char kOptionUnsortedFolder[] = "tele-unsorted-folder";
const char kOptionCompactFolders[] = "tele-compact-folders";
const char kOptionSelectChats[] = "tele-select-chats";
const char kOptionFullChatPreview[] = "tele-full-chat-preview";
const char kOptionListDates[] = "tele-list-dates";
const char kOptionBookmarks[] = "tele-bookmarks";
const char kOptionReturnPoint[] = "tele-return-point";
const char kOptionNoGestures[] = "tele-no-gestures";
const char kOptionNoSwipeReply[] = "tele-no-swipe-reply";
const char kOptionNoSwipeBack[] = "tele-no-swipe-back";
const char kOptionHideCounters[] = "tele-hide-counters";
const char kOptionHideFolderCounters[] = "tele-hide-folder-counters";
const char kOptionHideAppCounter[] = "tele-hide-app-counter";
const char kOptionCounterSkipArchive[] = "tele-counter-skip-archive";
const char kOptionCounterAccounts[] = "tele-counter-accounts";
const char kOptionBigExport[] = "tele-big-export";
const char kOptionUncountedAccounts[] = "tele-uncounted-accounts";
const char kOptionViewerLoop[] = "tele-viewer-loop";
const char kOptionTranslateOutTo[] = "tele-translate-out-to";
const char kOptionHidePhoneInProfile[] = "tele-hide-phone-in-profile";
const char kOptionStickerCaptionsShow[] = "tele-sticker-captions-show";
const char kOptionStickerCaptionsSend[] = "tele-sticker-captions-send";
const char kOptionChainMentions[] = "tele-chain-mentions";
const char kOptionLocalPassword[] = "tele-local-password";
const char kOptionLocalPasswordTransfer[] = "tele-local-password-transfer";
const char kOptionLocalPasswordConvert[] = "tele-local-password-convert";
const char kOptionLocalPasswordSell[] = "tele-local-password-sell";
const char kOptionLocalPasswordUpgrade[] = "tele-local-password-upgrade";
const char kOptionLocalPasswordBuy[] = "tele-local-password-buy";
const char kOptionLocalPasswordSend[] = "tele-local-password-send";
const char kOptionLocalPasswordReactions[] = "tele-local-password-reactions";
const char kOptionLocalPasswordPaidMedia[] = "tele-local-password-paid-media";
const char kOptionLocalPasswordPaidMessages[] = "tele-local-password-paid-messages";
const char kOptionLocalPasswordSubscriptions[] = "tele-local-password-subscriptions";
const char kOptionLocalPasswordBotPayments[] = "tele-local-password-bot-payments";
const char kOptionLocalPasswordStaking[] = "tele-local-password-staking";
const char kOptionLocalPasswordGrams[] = "tele-local-password-grams";
const char kOptionInvisibleNames[] = "tele-invisible-names";
const char kOptionInvisibleNamesFallback[] = "tele-invisible-names-fallback";
const char kOptionInvisibleNamesPhrase[] = "tele-invisible-names-phrase";
const char kOptionShowHiddenChars[] = "tele-show-hidden-chars";
const char kOptionForwardOneByOne[] = "tele-forward-one-by-one";
const char kOptionProfilePhotoBg[] = "tele-profile-photo-bg";
const char kOptionProfilePhotoBgWhole[] = "tele-profile-photo-bg-whole";
const char kOptionRemoveMyMessages[] = "tele-remove-my-messages";

namespace {

base::options::toggle HideStoriesOption({
	.id = kOptionHideStories,
	.name = "Hide stories",
	.restartRequired = true,
});

base::options::toggle InvisibleStoriesOption({
	.id = kOptionInvisibleStories,
	.name = "Watch stories invisibly",
	.description = "Reactions, replies and live stories still reveal you.",
});

base::options::toggle NoReadMetricsOption({
	.id = kOptionNoReadMetrics,
	.name = "Don't send post reading statistics",
	.description = "Telegram records how long you look at each channel post, "
		"forwarded ones included.",
});

base::options::toggle HideBotPreviewsOption({
	.id = kOptionHideBotPreviews,
	.name = "Hide bot previews",
	.description = "The screenshots and videos bots show on their profile.",
});

base::options::toggle GhostOption({
	.id = kOptionGhost,
	.name = "Ghost mode",
});

base::options::toggle GhostInMenuOption({
	.id = kOptionGhostInMenu,
	.name = "Ghost mode in the main menu",
});

base::options::toggle GhostReadOption({
	.id = kOptionGhostRead,
	.name = "Don't send read receipts",
	.description = "Chats look read only in tele, right-click a message to "
		"read for real.",
	.defaultValue = true,
});

base::options::toggle GhostReadOnReplyOption({
	.id = kOptionGhostReadOnReply,
	.name = "Mark as read when I reply",
	.defaultValue = true,
});

base::options::toggle GhostTypingOption({
	.id = kOptionGhostTyping,
	.name = "Don't send typing",
	.description = "Also hides recording, uploading and choosing a sticker.",
	.defaultValue = true,
});

base::options::toggle GhostOnlineOption({
	.id = kOptionGhostOnline,
	.name = "Don't go online",
	.description = "After sending a message, tele sets you offline right "
		"away.",
	.defaultValue = true,
});

base::options::toggle GhostScheduleOption({
	.id = kOptionGhostSchedule,
	.name = "Send messages as scheduled",
	.description = "You stay offline, messages arrive a few seconds late.",
});

base::options::toggle GhostSchedulePendingOption({
	.id = kOptionGhostSchedulePending,
	.name = "Show waiting messages in the chat",
	.description = "Right-click one to send it now or cancel it.",
});

base::options::toggle GhostStoriesOption({
	.id = kOptionGhostStories,
	.name = "Don't mark stories as viewed",
	.defaultValue = true,
});

base::options::option<QString> GhostChatsOption({
	.id = kOptionGhostChats,
	.name = "Ghost mode in chats",
	.description = "Also set in a chat's menu.",
});

base::options::toggle ButtonPayloadsOption({
	.id = kOptionButtonPayloads,
	.name = "Show bot button payloads",
	.description = "Hover a bot button to see its callback data or link.",
});

base::options::toggle CopyButtonDataOption({
	.id = kOptionCopyButtonData,
	.name = "Copy bot button data",
	.description = "Right-click a bot button in a message.",
	.defaultValue = true,
});

base::options::toggle AutoUpdateOption({
	.id = kOptionAutoUpdate,
	.name = "Update automatically",
	.description = "Checks the GitHub releases every 3 hours.",
	.defaultValue = true,
});

base::options::toggle ClassicUpdateButtonOption({
	.id = kOptionClassicUpdateButton,
	.name = "Classic update button",
	.description = "Use the full gradient background in dark themes.",
});

base::options::toggle ShowChangelogOption({
	.id = kOptionShowChangelog,
	.name = "Show what's new after updates",
	.description = "Posted to a local tele chat when you open each "
		"account, gone after a restart.",
	.defaultValue = true,
});

base::options::option<int> ChangelogShownOption({
	.id = kOptionChangelogShown,
	.name = "Last shown changelog",
	.description = "The tele build whose changes were shown last, before "
		"they were tracked per account.",
});

base::options::option<QString> ChangelogAccountsOption({
	.id = kOptionChangelogAccounts,
	.name = "Changelog per account",
	.description = "The tele build whose changes each account was shown.",
});

base::options::option<QString> KnownSettingsOption({
	.id = kOptionKnownSettings,
	.name = "Known settings",
	.description = "The tele settings this device has seen, to show the "
		"new ones after an update.",
});

base::options::toggle GroupQuickRepliesOption({
	.id = kOptionGroupQuickReplies,
	.name = "Quick replies in groups and channels",
	.description = "Sent as ordinary messages, without keyboards and effects.",
});

base::options::toggle QuickRepliesByNameOption({
	.id = kOptionQuickRepliesByName,
	.name = "Send quick replies by name",
	.description = "A message that is exactly /name sends that quick reply.",
});

base::options::toggle RegexSearchOption({
	.id = kOptionRegexSearch,
	.name = "Regex search in chats",
	.description = "Matches only messages already loaded, without asking "
		"the server.",
});

base::options::toggle SearchTypesOption({
	.id = kOptionSearchTypes,
	.name = "Message type filter in chat search",
	.description = "With an empty query it lists every message of that "
		"type.",
});

base::options::toggle PlainSearchCalendarOption({
	.id = kOptionPlainSearchCalendar,
	.name = "Plain search calendar",
	.description = "Without photo and video thumbnails on its days.",
});

base::options::toggle CalendarFirstMessageOption({
	.id = kOptionCalendarFirstMessage,
	.name = "Go to the first message from the calendar",
});

base::options::toggle ReturnAfterJumpsOption({
	.id = kOptionReturnAfterJumps,
	.name = "Return after jumps",
	.description = "The down button also returns after the pinned bar, search results and the calendar.",
});

base::options::toggle MutualContactMarkOption({
	.id = kOptionMutualContactMark,
	.name = "Show mutual contacts in profiles",
});

base::options::toggle TranslitGlobalSearchOption({
	.id = kOptionTranslitGlobalSearch,
	.name = "Global search in Latin too",
	.description = "Cyrillic queries also look up their Latin spelling on Telegram's servers.",
});

base::options::toggle LowercaseOption({
	.id = kOptionLowercase,
	.name = "Lowercase everything",
	.description = "Messages and names stay as they are.",
	.restartRequired = true,
});

base::options::toggle ScaleOnePercentOption({
	.id = kOptionScaleOnePercent,
	.name = "Interface scale in 1% steps",
});

base::options::toggle SmallWindowOption({
	.id = kOptionSmallWindow,
	.name = "Smaller minimum window size",
	.description = "256x256 px instead of 380x480.",
});

base::options::toggle RoundedWindowCornersOption({
	.id = kOptionRoundedWindowCorners,
	.name = "Rounded window corners β",
	.scope = base::options::windows,
});

base::options::option<QString> AvatarShapeOption({
	.id = kOptionAvatarShape,
	.name = "Avatar shape",
	.restartRequired = true,
});

base::options::toggle ClassicOpenSansOption({
	.id = kOptionClassicOpenSans,
	.name = "Classic Open Sans",
	.description = "The interface font as it was before Telegram 7.4.6.",
	.restartRequired = true,
});

base::options::toggle FontFixOption({
	.id = kOptionFontFix,
	.name = "Fix fonts picked in chat settings",
	.description = "For fonts that come out shifted or cut off.",
	.scope = base::options::windows,
	.restartRequired = true,
});

base::options::toggle ForceWalletOption({
	.id = kOptionForceWallet,
	.name = "Wallet before telegram turns it on",
	.description = "The server may still refuse it for your account.",
	.restartRequired = true,
});

base::options::toggle WalletRotateOption({
	.id = kOptionWalletRotate,
	.name = "Update the secret phrase without a backup",
	.description = "The old words stop working and the network takes "
		"a small fee.",
});

base::options::toggle WalletKeepOldOption({
	.id = kOptionWalletKeepOld,
	.name = "Use your wallet while an old one stays on this device",
	.description = "Only when this device holds your current wallet's key.",
});

base::options::toggle WalletPrivateKeysOption({
	.id = kOptionWalletPrivateKeys,
	.name = "Import wallets from private keys",
});

base::options::toggle WalletCopyWordsOption({
	.id = kOptionWalletCopyWords,
	.name = "Copy secret words without waiting",
	.defaultValue = true,
});

base::options::toggle SecretChatsOption({
	.id = kOptionSecretChats,
	.name = "Secret chats β",
	.description = "Needs the passcode lock at startup, turning it off "
		"deletes the chats.",
	.restartRequired = true,
});

base::options::toggle HideCallsOption({
	.id = kOptionHideCalls,
});

base::options::option<QString> CallButtonOption({
	.id = kOptionCallButton,
	.name = "Call button",
	.description = "Private chats and profiles.",
});

base::options::option<QString> GroupCallButtonOption({
	.id = kOptionGroupCallButton,
	.name = "Voice chat button",
	.description = "Voice and video chats in groups and channels.",
});

base::options::toggle BubbleBadgesOption({
	.id = kOptionBubbleBadges,
	.name = "Badges next to names in messages",
	.description = "Checkmarks and custom verification.",
});

base::options::toggle OnlineInBigGroupsOption({
	.id = kOptionOnlineInBigGroups,
	.name = "Show online members in big groups",
});

base::options::toggle HideSponsoredOption({
	.id = kOptionHideSponsored,
	.name = "Hide sponsored messages",
	.description = "Also ads in channel videos, News and sponsored search "
		"results.",
});

base::options::toggle HideProxySponsorOption({
	.id = kOptionHideProxySponsor,
	.name = "Hide the proxy sponsor channel",
});

base::options::toggle NoLinkWarningOption({
	.id = kOptionNoLinkWarning,
	.name = "Open links without confirmation",
	.description = "Bot login and permission prompts still ask.",
});

base::options::toggle OpenLinksInAppsOption({
	.id = kOptionOpenLinksInApps,
	.name = "Open links in their desktop apps",
	.description = "Spotify, Steam, Discord, Zoom and more, when the app is installed.",
});

base::options::option<QString> AppLinksOption({
	.id = kOptionAppLinks,
	.name = "Open links in apps",
});

base::options::toggle CleanOpenedLinksOption({
	.id = kOptionCleanOpenedLinks,
	.name = "SUPER MAGA PALANTIR ICE PETER THIEL AI DATA HARVESTER 9000 "
		"remover (opened links)",
	.description = "Strips tracking like utm, fbclid and si from links "
		"you open.",
});

base::options::toggle CleanSentLinksOption({
	.id = kOptionCleanSentLinks,
	.name = "SUPER MAGA PALANTIR ICE PETER THIEL AI DATA HARVESTER 9000 "
		"remover (sent links)",
	.description = "Strips the same tracking from links in messages and "
		"captions you send.",
});

base::options::toggle RemoveInvisibleCopyLinksOption({
	.id = kOptionRemoveInvisibleCopyLinks,
	.name = "Remove invisible links when copying",
});

base::options::option<QString> LinkPreviewsOption({
	.id = kOptionLinkPreviews,
	.name = "Automatic link previews",
	.description = "Previews you add by hand are always sent.",
});

base::options::toggle LinkPreviewMenuOption({
	.id = kOptionLinkPreviewMenu,
	.name = "Link preview item in the field menu",
	.defaultValue = true,
});

base::options::toggle HideAllChatsOption({
	.id = kOptionHideAllChats,
	.name = "Hide the All chats folder",
	.description = "The chat list opens on your first folder.",
});

base::options::toggle HideCommunitiesOption({
	.id = kOptionHideCommunities,
	.name = "Hide communities",
	.description = "Their chats stay in the list as regular chats.",
});

base::options::toggle HideGiftOffersOption({
	.id = kOptionHideGiftOffers,
	.name = "Hide gift offers",
	.description = "Offers to buy your gifts, with their notifications.",
});

base::options::toggle HideSimilarOption({
	.id = kOptionHideSimilar,
	.name = "Hide similar channels",
});

base::options::toggle HideSimilarJoinOption({
	.id = kOptionHideSimilarJoin,
	.name = "After joining",
});

base::options::toggle HideSimilarProfileOption({
	.id = kOptionHideSimilarProfile,
	.name = "In profiles",
});

base::options::toggle JumpToFirstOption({
	.id = kOptionJumpToFirst,
	.name = "Jump to the first message",
	.description = "Adds it to the chat menu in the top bar.",
});

base::options::toggle StaticUserpicsListOption({
	.id = kOptionStaticUserpicsList,
	.name = "Static userpics in the chat list",
	.description = "Also in folders and search results.",
});

base::options::toggle HideListPreviewsOption({
	.id = kOptionHideListPreviews,
	.name = "Hide message previews in the chat list",
	.description = "Rows shrink to a single line.",
});

base::options::toggle ChatListNoReorderAnimationOption({
	.id = kOptionChatListNoReorderAnimation,
	.name = "Move chats instantly in the list",
	.description = "No pause while the mouse is over the list, except while "
		"a chat is pressed.",
});

base::options::toggle ReduceMotionOption({
	.id = kOptionReduceMotion,
	.name = "Reduce motion",
	.description = "Switches on every limit in Battery and animations and "
		"stops sticker loops until it's turned off.",
});

base::options::option<QString> ReduceMotionSavedOption({
	.id = kOptionReduceMotionSaved,
	.name = "Reduce motion saved state",
	.description = "Animation settings to restore when reduce motion is "
		"turned off.",
});

base::options::toggle SnowOption({
	.id = kOptionSnow,
	.name = "Snow",
});

base::options::option<QString> RichMessageLengthOption({
	.id = kOptionRichMessageLength,
	.name = "Rich message length",
});

base::options::toggle TonSitesInBrowserOption({
	.id = kOptionTonSitesInBrowser,
	.name = "Open .ton sites via ton.run",
	.description = "In your browser instead of Telegram's.",
});

base::options::option<QString> TonAddressExplorerOption({
	.id = kOptionTonAddressExplorer,
	.name = "Open wallet addresses in",
	.description = "gram.org can't open .ton names, so they open in Tonviewer.",
});

base::options::option<QString> RichShowMoreOption({
	.id = kOptionRichShowMore,
	.name = "Show more opens",
});

base::options::toggle SettingsLinkPreviewsOption({
	.id = kOptionSettingsLinkPreviews,
	.name = "Settings link previews",
	.description = "A link to a setting shows it in a card instead of opening Settings.",
	.defaultValue = true,
});

base::options::toggle ChatListPlaceholderOption({
	.id = kOptionChatListPlaceholder,
	.name = "Chat list at startup",
	.defaultValue = true,
});

base::options::toggle FoldersPlaceholderOption({
	.id = kOptionFoldersPlaceholder,
	.name = "Folders sidebar at startup",
	.defaultValue = true,
});

base::options::toggle PackPlaceholdersOption({
	.id = kOptionPackPlaceholders,
	.name = "Sticker and emoji packs",
	.defaultValue = true,
});

base::options::toggle LinkPreviewShineOption({
	.id = kOptionLinkPreviewShine,
	.name = "Link preview shine",
	.defaultValue = true,
});

base::options::toggle PeopleListPlaceholdersOption({
	.id = kOptionPeopleListPlaceholders,
	.name = "People lists",
	.defaultValue = true,
});

base::options::toggle LoadingPlaceholdersOption({
	.id = kOptionLoadingPlaceholders,
	.name = "Search, AI and translation",
	.defaultValue = true,
});

base::options::toggle ListKeysOption({
	.id = kOptionListKeys,
	.name = "Easier scrolling in lists",
	.description = "Page Up, Page Down, Home and End scroll boxes and "
		"sections, and a click just outside a box doesn't close it.",
});

base::options::toggle SmoothScrollOption({
	.id = kOptionSmoothScroll,
	.name = "Smooth wheel scrolling",
	.description = "Eases each mouse wheel step, like profiles already do.",
});

base::options::toggle ScrollStatsOption({
	.id = kOptionScrollStats,
	.name = "Log scroll frame rate",
	.description = "Writes one line per smooth wheel glide to log.txt.",
});

base::options::toggle ScrollZoomOption({
	.id = kOptionScrollZoom,
	.name = "Scroll to zoom in the media viewer",
	.description = "Hold Ctrl or Cmd while scrolling to switch photos.",
});

base::options::toggle ViewerMouseBackOption({
	.id = kOptionViewerMouseBack,
	.name = "Close the media viewer with mouse back",
});

base::options::toggle StaticUserpicsChatsOption({
	.id = kOptionStaticUserpicsChats,
	.name = "Static userpics in chats and profiles",
	.description = "Opening the photo still plays it.",
});

base::options::toggle HideMentionsButtonOption({
	.id = kOptionHideMentionsButton,
	.name = "Hide unread mention markers",
});

base::options::toggle HideReactionsButtonOption({
	.id = kOptionHideReactionsButton,
	.name = "Hide unread reaction markers",
});

base::options::option<QString> ReactionsStripCountOption({
	.id = kOptionReactionsStripCount,
	.name = "Reactions in the menu",
	.description = "How many reactions sit above the message menu and "
		"which come first.",
});

base::options::option<QString> ReactionsOrderOption({
	.id = kOptionReactionsOrder,
	.name = "Reaction order",
	.description = "These come first in reaction menus, the rest keep the "
		"chat's order.",
});

base::options::toggle NoAiOption({
	.id = kOptionNoAi,
	.name = "Turn off AI features",
});

base::options::toggle NoMoneyOption({
	.id = kOptionNoMoney,
	.name = "Turn off Money",
	.restartRequired = true,
});

base::options::toggle IncomingTransfersNotifyOption({
	.id = kOptionIncomingTransfersNotify,
	.name = "Incoming transfers in notifications",
	.description = "Listed on tele's Notifications page.",
});

base::options::toggle IncomingTransfersBadgeOption({
	.id = kOptionIncomingTransfersBadge,
	.name = "New transfers badge",
	.description = "A +N pill next to Money in the main menu until you "
		"open it.",
});

base::options::toggle NoWidgetsOption({
	.id = kOptionNoWidgets,
	.name = "Turn off widgets",
	.description = "The code that bots put into their messages and "
		"profiles does not run.",
});

base::options::toggle NoNewsOption({
	.id = kOptionNoNews,
	.name = "Turn off News",
	.restartRequired = true,
});

base::options::toggle MoneyHideBalancesOption({
	.id = kOptionMoneyHideBalances,
	.name = "Hide other balances",
	.description = "Hides the \"You also have\" rows above the Money card.",
});

base::options::toggle EmojiPanelClickOption({
	.id = kOptionEmojiPanelClick,
	.name = "Open the emoji panel by click only",
});

base::options::toggle AttachMenuClickOption({
	.id = kOptionAttachMenuClick,
	.name = "Open the attach menu by click only",
	.description = "Applies to chats opened after the change.",
});

base::options::toggle PinSetsOption({
	.id = kOptionPinSets,
	.name = "Pin sticker and emoji sets",
	.description = "Right-click a set in the panel footer.",
});

base::options::toggle StickerZipOption({
	.id = kOptionStickerZip,
	.name = "Sticker downloads",
	.description = "Download sticker and emoji sets as ZIP and save single "
		"stickers from their menu.",
});

base::options::option<QString> StickerZipSettingsOption({
	.id = kOptionStickerZipSettings,
	.name = "Sticker ZIP settings",
});

base::options::option<QString> FileNameTemplateOption({
	.id = kOptionFileNameTemplate,
	.name = "File name template",
	.description = "Names and sorts downloaded files, empty keeps "
		"Telegram's names.",
});

base::options::toggle MediaPastLimitOption({
	.id = kOptionMediaPastLimit,
	.name = "Saved GIFs and stickers past the limit",
	.description = "Extra ones stay on this device.",
});

base::options::toggle StickerFormatsOption({
	.id = kOptionStickerFormats,
	.name = "Filter stickers and emoji by format",
	.description = "In your sets and the panel's search.",
});

base::options::toggle ShowGiftIdsOption({
	.id = kOptionShowGiftIds,
	.name = "IDs on collectible gifts",
	.description = "Click to copy.",
});

base::options::toggle ShowRegularGiftIdsOption({
	.id = kOptionShowRegularGiftIds,
	.name = "IDs on regular gifts",
	.description = "The gift type ID, click to copy.",
});

base::options::toggle GiftQuantityOption({
	.id = kOptionGiftQuantity,
	.name = "Send several gifts at once",
});

base::options::toggle SeeTgButtonOption({
	.id = kOptionSeeTgButton,
	.name = "See.tg button on collectible gifts",
	.description = "Opens the gift in the see.tg mini app.",
});

base::options::toggle GiftSearchOption({
	.id = kOptionGiftSearch,
	.name = "Search gifts",
	.description = "Covers collectible gifts only.",
});

base::options::toggle StarsToolsOption({
	.id = kOptionStarsTools,
	.name = "Search and export star transactions",
	.description = "Search and filters load the whole history first.",
});

base::options::toggle NoCollectibleTooltipOption({
	.id = kOptionNoCollectibleTooltip,
	.name = "No tooltip for collectible statuses",
});

base::options::toggle GiftHiddenDimOption({
	.id = kOptionGiftHiddenDim,
	.name = "Dim hidden gifts",
});

base::options::toggle GiftSelectOption({
	.id = kOptionGiftSelect,
	.name = "Select several gifts",
	.description = "Select gifts is in the menu of your gift list.",
});

base::options::toggle GiftStudioMenuOption({
	.id = kOptionGiftStudioMenu,
	.name = "Gift studio item in gift menus",
	.description = "Open in gift studio on collectibles, "
		"Open in gift grid on profile gift lists and collections.",
	.defaultValue = true,
});

base::options::toggle GiftStudioMainMenuOption({
	.id = kOptionGiftStudioMainMenu,
	.name = "Gift studio in the main menu",
});

base::options::toggle GiftFakeUpgradeOption({
	.id = kOptionGiftFakeUpgrade,
	.name = "Fake upgrade in gift menus",
	.description = "Opens the real upgrade box for a regular gift and "
		"rolls the result locally. Nothing is bought or sent.",
	.defaultValue = true,
});

base::options::toggle PeerIdsWithoutSpacesOption({
	.id = kOptionPeerIdsWithoutSpaces,
	.name = "IDs without spaces",
});

base::options::toggle BotApiPeerIdsOption({
	.id = kOptionBotApiPeerIds,
	.name = "Bot API style IDs",
	.description = "Like -100 in front of channel and supergroup IDs.",
});

base::options::toggle StickerSetOwnerOption({
	.id = kOptionStickerSetOwner,
	.name = "Copy the owner ID of sticker sets",
	.description = "From the menu of a sticker or emoji set.",
});

base::options::toggle ShowDcOption({
	.id = kOptionShowDc,
	.name = "Show data center",
	.description = "From the profile photo in profiles, from the file in the media viewer.",
});

base::options::toggle MergeIdDcOption({
	.id = kOptionMergeIdDc,
	.name = "ID and DC in one row",
});

base::options::toggle MediaUploadDateOption({
	.id = kOptionMediaUploadDate,
	.name = "Show when photos and files were uploaded",
	.description = "In the media viewer, when it differs from the message date.",
});

base::options::toggle MessageIdMenuOption({
	.id = kOptionMessageIdMenu,
	.name = "Show message ID in the message menu",
	.description = "Click it to copy.",
});

base::options::toggle HideIgnoredOption({
	.id = kOptionHideIgnored,
	.name = "Hide ignored messages completely",
	.description = "When off, they are shown faded.",
});

base::options::toggle MuteIgnoredOption({
	.id = kOptionMuteIgnored,
	.name = "Mute ignored messages",
});

base::options::toggle IgnoreInMenuOption({
	.id = kOptionIgnoreInMenu,
	.name = "Ignore from the userpic menu",
	.defaultValue = true,
});

base::options::option<QString> IgnoredUsersOption({
	.id = kOptionIgnoredUsers,
	.name = "Ignored users",
	.description = "Right-click a userpic in a group to ignore someone.",
});

base::options::option<QString> HiddenWordsOption({
	.id = kOptionHiddenWords,
	.name = "Hidden words",
});

base::options::toggle MusicQualityOption({
	.id = kOptionMusicQuality,
	.name = "Cleaner music sound",
	.description = "Loud tracks distort less, starting with the next one.",
});

base::options::toggle ShortMediaPositionOption({
	.id = kOptionShortMediaPosition,
	.name = "Remember where shorter media stopped",
	.description = "Videos, music and voice messages over 10 seconds resume where you left off.",
});

base::options::toggle EditTimeOption({
	.id = kOptionEditTime,
	.name = "Show the edit time on edited messages",
});

base::options::toggle HideStakingOfferOption({
	.id = kOptionHideStakingOffer,
	.name = "Hide the staking offer",
	.description = "The Earn per year card in Money, while you have nothing staked.",
});

base::options::toggle ForwardOriginalDateOption({
	.id = kOptionForwardOriginalDate,
	.name = "Show when forwarded posts were first sent",
});

base::options::toggle MessageSecondsOption({
	.id = kOptionMessageSeconds,
	.name = "Show seconds in message times",
	.description = "Service messages show their time too.",
});

base::options::toggle EditHistoryOption({
	.id = kOptionEditHistory,
	.name = "Keep edit history",
	.description = "Right-click an edited message to see old versions.",
});

base::options::toggle EditHistoryPersistOption({
	.id = kOptionEditHistoryPersist,
	.name = "Keep after restart",
});

base::options::toggle ReadLogOption({
	.id = kOptionReadLog,
	.name = "Remember read times",
	.description = "The message menu keeps showing when a private chat read "
		"your message.",
	.defaultValue = true,
});

base::options::toggle KeepDeletedOption({
	.id = kOptionKeepDeleted,
	.name = "Keep deleted messages",
	.description = "Kept only on this device.",
});

base::options::toggle KeepDeletedBotsOption({
	.id = kOptionKeepDeletedBots,
	.name = "In bot chats",
	.defaultValue = true,
});

base::options::toggle KeepDeletedSavedOption({
	.id = kOptionKeepDeletedSaved,
	.name = "In Saved Messages",
	.defaultValue = true,
});

base::options::toggle KeepDeletedOwnOption({
	.id = kOptionKeepDeletedOwn,
	.name = "Ones you delete",
	.description = "Only ones deleted from this device.",
	.defaultValue = true,
});

base::options::toggle KeepDeletedChatsOption({
	.id = kOptionKeepDeletedChats,
	.name = "Deleted chats and topics",
	.description = "They stay in the list until you delete them again.",
});

base::options::toggle RecoverForwardedOption({
	.id = kOptionRecoverForwarded,
	.name = "Recover deleted channel posts from forwards",
	.description = "When you open one from a forward.",
	.defaultValue = true,
});

base::options::toggle KeepDeletedPersistOption({
	.id = kOptionKeepDeletedPersist,
	.name = "Keep after restart",
	.description = "Downloaded media is copied too, up to 200 MB per account.",
});

base::options::toggle DeletedIconOption({
	.id = kOptionDeletedIcon,
	.name = "Mark with a trash icon instead of fading",
});

base::options::toggle DeletedOutOfListsOption({
	.id = kOptionDeletedOutOfLists,
	.name = "Leave them out of the chat list and unread counts",
	.description = "They stay in the chat itself.",
});

base::options::option<QString> DeletedReplyOption({
	.id = kOptionDeletedReply,
	.name = "Replies to deleted messages",
	.description = "Deleted messages can't be replied to, so they can be "
		"quoted instead.",
});

base::options::option<QString> DeletedQuoteNameOption({
	.id = kOptionDeletedQuoteName,
	.name = "Name in quotes",
});

base::options::option<QString> SavedHistoryPeriodOption({
	.id = kOptionSavedHistoryPeriod,
	.name = "Keep for",
	.description = "Applies to deleted messages and edit history kept after "
		"restart.",
});

base::options::toggle RevealSpoilersOption({
	.id = kOptionRevealSpoilers,
	.name = "Reveal spoilers automatically",
});

base::options::toggle CodeLineNumbersOption({
	.id = kOptionCodeLineNumbers,
	.name = "Line numbers in code blocks",
});

base::options::toggle HideBubbleTailsOption({
	.id = kOptionHideBubbleTails,
	.name = "Hide bubble tails",
});

base::options::toggle BubblePaddingOption({
	.id = kOptionBubblePadding,
	.name = "Classic text padding",
	.description = "13 px on the sides and 7 on top, like older Telegram Desktop.",
	.restartRequired = true,
});

base::options::toggle NoEmojiOutlineOption({
	.id = kOptionNoEmojiOutline,
	.name = "No outline on large emoji",
});

base::options::toggle BiggerRoundVideosOption({
	.id = kOptionBiggerRoundVideos,
	.name = "Bigger video messages while playing",
});

base::options::toggle RoundSeekAnywhereOption({
	.id = kOptionRoundSeekAnywhere,
	.name = "Seek anywhere on video messages",
});

base::options::toggle CopyProtectedOption({
	.id = kOptionCopyProtected,
	.name = "Forward protected messages as copies",
	.description = "Media is re-uploaded, there is no forwarded header, "
		"and copying and saving get unlocked too.",
});

base::options::toggle RichQuoteOption({
	.id = kOptionRichQuote,
	.name = "Quote rich messages",
	.description = "The selection goes into your message as a blockquote, "
		"in the rich editor when you can send rich messages.",
	.defaultValue = true,
});

base::options::toggle MultiQuoteOption({
	.id = kOptionMultiQuote,
	.name = "Multiple quotes",
	.description = "Quoting again while replying with a quote adds "
		"a blockquote to your message instead of changing the reply.",
	.defaultValue = true,
});

base::options::toggle PromoteReplyQuotesOption({
	.id = kOptionPromoteReplyQuotes,
	.name = "Show matching blockquotes as reply quotes",
	.description = "Moves an exact leading quote from a rich message "
		"into the reply header.",
});

base::options::toggle KeepSecretMediaOption({
	.id = kOptionKeepSecretMedia,
	.name = "Open disappearing media without burning it",
	.description = "No timer starts, right-click one to mark it as viewed.",
});

base::options::toggle ScreenshotSecretMediaOption({
	.id = kOptionScreenshotSecretMedia,
	.name = "Allow screenshots of disappearing media",
	.description = "Chats that forbid saving stay protected.",
});

base::options::toggle AllowScreenCaptureOption({
	.id = kOptionAllowScreenCapture,
	.name = "Never block screen capture",
	.description = "Also for protected chats and disappearing media.",
	.defaultValue = true,
});

base::options::toggle StreamerModeOption({
	.id = kOptionStreamerMode,
	.name = "Streamer mode",
	.description = "Hides the app from screen capture, plus phone numbers, "
		"notification details and the account and chat in the window title.",
});

base::options::toggle StreamerModeInMenuOption({
	.id = kOptionStreamerModeInMenu,
	.name = "Streamer mode in the main menu",
});

base::options::toggle ViewAsTlOption({
	.id = kOptionViewAsTl,
	.name = "View as TL",
	.description = "Opens messages, chats and more on schema.jppgr.am.",
});

base::options::toggle ParallelUploadsOption({
	.id = kOptionParallelUploads,
	.name = "Upload media in several chats at once",
	.description = "Files in one chat still go one after another.",
});

base::options::toggle CalcmulaOption({
	.id = kOptionCalcmula,
	.name = "Calculate with calcmula.app",
	.description = "Messages and captions starting with \"= \" are sent with "
		"the result.",
});

base::options::toggle CalcmulaPreviewOption({
	.id = kOptionCalcmulaPreview,
	.name = "Preview calcmula results while typing",
});

base::options::toggle CalcmulaInlineOption({
	.id = kOptionCalcmulaInline,
	.name = "Inline results after =",
	.description = "Right arrow or Tab inserts the result.",
	.defaultValue = true,
});

base::options::toggle TranslateOutOption({
	.id = kOptionTranslateOut,
	.name = "Translate before sending",
	.description = "From the field or send button menu.",
	.defaultValue = true,
});

base::options::toggle CopyEmojiIdOption({
	.id = kOptionCopyEmojiId,
	.name = "Copy custom emoji IDs",
	.description = "Right-click a custom emoji in a message to copy its ID.",
});

base::options::toggle CopyFilePathOption({
	.id = kOptionCopyFilePath,
	.name = "Copy file path",
	.description = "For files saved on this computer.",
});

base::options::toggle RestrictMenuOption({
	.id = kOptionRestrictMenu,
	.name = "Restrict in message and userpic menus",
	.description = "For group admins, without deleting the message.",
	.defaultValue = true,
});

base::options::toggle CopyMarkdownOption({
	.id = kOptionCopyMarkdown,
	.name = "Copy as Markdown and HTML",
});

base::options::toggle RmbBesideBubbleOption({
	.id = kOptionRmbBesideBubble,
	.name = "Message menu next to the bubble",
});

base::options::toggle SideMenuRightClickOption({
	.id = kOptionSideMenuRightClick,
	.name = "Edit side menu items with right-click",
	.defaultValue = true,
});

base::options::toggle ShotOption({
	.id = kOptionShot,
	.name = "Shot in the message menu",
	.description = "Saves messages as a picture.",
});

base::options::option<QString> ShotViewOption({
	.id = kOptionShotView,
	.name = "Shot view",
	.description = "What the last shot showed.",
});

base::options::option<QString> ServerUrlOption({
	.id = kOptionServerUrl,
	.name = "tele server",
	.description = "Source of checkmarks and custom verification, empty turns "
		"it off.",
	.defaultValue = u"https://tele.starkow.dev"_q,
});

base::options::toggle ServerUsernamesOption({
	.id = kOptionServerUsernames,
	.name = "Usernames from the server",
	.description = "Extra @usernames from the tele server, usable like "
		"real ones.",
	.defaultValue = true,
});

base::options::toggle NoticesServerOption({
	.id = kOptionNoticesServer,
	.name = "Notifications from the server",
	.description = "Notices from the tele server in the notification "
		"centre.",
	.defaultValue = true,
});

base::options::option<QString> TitleTemplateOption({
	.id = kOptionTitleTemplate,
	.name = "Title bar label",
	.description = "A live template, empty hides the label.",
	.defaultValue = u"tele #{build}"_q,
});

base::options::option<QString> WindowTitleTemplateOption({
	.id = kOptionWindowTitleTemplate,
	.name = "Window title",
	.description = "Shown in the taskbar and Alt+Tab, empty keeps the "
		"default title.",
});

base::options::toggle TitleBuildHashOption({
	.id = kOptionTitleBuildHash,
	.name = "Title build hash",
});

base::options::option<QString> MenuLayoutsOption({
	.id = kOptionMenuLayouts,
	.name = "Menus",
});

base::options::option<QString> MessageMenuLegacyOption({
	.id = kOptionMessageMenuLegacy,
	.name = "Message menu (old)",
});

base::options::toggle SentToBottomOption({
	.id = kOptionSentToBottom,
	.name = "Move late-sent messages to the bottom",
	.description = "When a slow upload finishes after newer messages.",
});

base::options::toggle NoTextSendingAnimationOption({
	.id = kOptionNoTextSendingAnimation,
	.name = "Turn off text sending animation",
});

base::options::toggle QueueBehindMediaOption({
	.id = kOptionQueueBehindMedia,
	.name = "Queue messages behind uploading media",
});

base::options::toggle SendOlderRepliesOption({
	.id = kOptionSendOlderReplies,
	.name = "Send replies to older messages right away",
	.description = "Older than the uploading media.",
});

base::options::toggle DoubleEnterSendOption({
	.id = kOptionDoubleEnterSend,
	.name = "Send right away on double Enter",
});

base::options::toggle InlineWithoutViaOption({
	.id = kOptionInlineWithoutVia,
	.name = "Send inline results without via",
	.description = "The bot's buttons are dropped too.",
});

base::options::toggle InlineAsTextOption({
	.id = kOptionInlineAsText,
	.name = "Send inline queries as text",
	.description = "Ctrl+Shift+Enter, or right-click the cancel button.",
	.defaultValue = true,
});

base::options::toggle StartParamOption({
	.id = kOptionStartParam,
	.name = "Show the start parameter",
	.description = "On the start button of a bot opened by a link.",
});

base::options::toggle TrustedAppLinksOption({
	.id = kOptionTrustedAppLinks,
	.name = "Don't ask again for trusted mini apps",
	.description = "Links to a mini app you've opened before skip the terms box.",
});

base::options::toggle WebAppsNoFullscreenOption({
	.id = kOptionWebAppsNoFullscreen,
	.name = "Never open web apps in fullscreen",
	.description = "Mini apps always open in a window and can't go fullscreen.",
});

base::options::toggle HideBotEditedOption({
	.id = kOptionHideBotEdited,
	.name = "No edited mark on bot messages",
	.description = "Bots edit their messages to update them.",
});

base::options::toggle NoRichPastePromptOption({
	.id = kOptionNoRichPastePrompt,
	.name = "No rich message prompt on paste",
});

base::options::toggle LiveMarkdownOption({
	.id = kOptionLiveMarkdown,
	.name = "Render markdown as you type",
	.description = "**Bold**, __italic__, ~~strike~~, ||spoiler||, `code` and "
		"``` blocks keep their markers but look formatted. Lines starting "
		"with > are sent as quotes, with >! as expandable quotes.",
});

base::options::toggle WrapSelectedTextOption({
	.id = kOptionWrapSelectedText,
	.name = "Wrap selected text",
});

base::options::toggle AutoCloseBracketsOption({
	.id = kOptionAutoCloseBrackets,
	.name = "Auto-close brackets and code blocks",
});

base::options::toggle KeepIndentationOption({
	.id = kOptionKeepIndentation,
	.name = "Keep indentation",
});

base::options::toggle IndentSelectedLinesOption({
	.id = kOptionIndentSelectedLines,
	.name = "Indent selected lines with Tab",
});

base::options::option<QString> ComposerIndentationOption({
	.id = kOptionComposerIndentation,
	.name = "Indentation",
	.defaultValue = u"4"_q,
});

base::options::toggle CycleCodeFormattingOption({
	.id = kOptionCycleCodeFormatting,
	.name = "Cycle code formatting",
	.description = "Ctrl+Shift+M on whole lines goes from monospace to a code "
		"block, then back to plain text.",
});

base::options::toggle MergeMessagesOption({
	.id = kOptionMergeMessages,
	.name = "Merge consecutive messages",
	.description = "A new message is added to your last one by editing it, "
		"so it doesn't notify.",
});

base::options::option<QString> MergeWindowOption({
	.id = kOptionMergeWindow,
	.name = "Merge within",
	.description = "Counted from the last added part.",
	.defaultValue = u"120"_q,
});

base::options::option<QString> MergeSeparatorOption({
	.id = kOptionMergeSeparator,
	.name = "Separator",
	.defaultValue = u"blank"_q,
});

base::options::option<QString> MergeCustomSeparatorOption({
	.id = kOptionMergeCustomSeparator,
	.name = "Custom separator",
});

base::options::toggle HideGiftButtonOption({
	.id = kOptionHideGiftButton,
	.name = "Hide the gift button in the message field",
});

base::options::toggle HideBirthdaysOption({
	.id = kOptionHideBirthdays,
	.name = "Hide birthday banners and effects",
	.description = "Includes the gift button the message field shows on birthdays.",
});

base::options::toggle SilentByDefaultOption({
	.id = kOptionSilentByDefault,
	.name = "Send silently by default",
});

base::options::toggle SilentPerChatOption({
	.id = kOptionSilentPerChat,
	.name = "Choose per chat",
	.description = "Adds \"Send silently\" to the chat menu.",
});

base::options::toggle OnlineNotifyOption({
	.id = kOptionOnlineNotify,
	.name = "Notify when people come online",
});

base::options::toggle PeekLastSeenOption({
	.id = kOptionPeekLastSeen,
	.name = "Peek at hidden last seen",
	.description = "Briefly shows them your last seen to read theirs, "
		"then undoes it.",
});

base::options::toggle ObservedActivityOption({
	.id = kOptionObservedActivity,
	.name = "Last activity next to a hidden last seen",
	.description = "Remembered from the messages, typing, reads and "
		"reactions tele sees.",
});

base::options::toggle TypingHiddenLastSeenOption({
	.id = kOptionTypingHiddenLastSeen,
	.name = "Typing in the chat list with a hidden last seen",
});

base::options::toggle NoticesOption({
	.id = kOptionNotices,
	.name = "Notification centre",
	.description = "A list of tele toasts, rate limits and server notices, "
		"opened from the main menu.",
	.defaultValue = true,
});

base::options::toggle NoticesLimitsOption({
	.id = kOptionNoticesLimits,
	.name = "Rate-limit toasts and bar",
	.description = "Counts down Telegram's waits when you send, react, "
		"join, search or pay too fast, with a bar above the chat list "
		"from a minute.",
	.defaultValue = false,
});

base::options::toggle NoticesLogLimitsOption({
	.id = kOptionNoticesLogLimits,
	.name = "Log rate limits",
	.defaultValue = true,
});

base::options::toggle NoticesTeleToastsOption({
	.id = kOptionNoticesTeleToasts,
	.name = "Log tele toasts",
	.defaultValue = true,
});

base::options::toggle NoticesCopiesOption({
	.id = kOptionNoticesCopies,
	.name = "Log copy toasts",
	.description = "Keeps the copied value; click it to copy it again.",
	.defaultValue = true,
});

base::options::toggle NoticesMentionsOption({
	.id = kOptionNoticesMentions,
	.name = "Log mentions and replies",
	.description = "From groups, including muted ones.",
	.defaultValue = true,
});

base::options::toggle NoticesScriptsOption({
	.id = kOptionNoticesScripts,
	.name = "Log script notices",
	.description = "Toasts and notifications from scripts, their faults "
		"and grant requests.",
	.defaultValue = true,
});

base::options::toggle SilenceChatsOption({
	.id = kOptionSilenceChats,
	.name = "Silence chats completely",
	.description = "From the mute menu; mentions and reactions don't notify "
		"either.",
	.defaultValue = true,
});

base::options::toggle MuteFoldersOption({
	.id = kOptionMuteFolders,
	.name = "Mute folders",
	.description = "From a folder's menu, on this device only.",
	.defaultValue = true,
});

base::options::toggle VoiceQualityOption({
	.id = kOptionVoiceQuality,
	.name = "Record voice in higher quality",
	.description = "128 kbps instead of 32, so voice messages are 4 times bigger.",
});

base::options::toggle ConfirmSendOption({
	.id = kOptionConfirmSend,
	.name = "Confirm before sending",
});

base::options::toggle ConfirmStickersOption({
	.id = kOptionConfirmStickers,
	.name = "Stickers",
	.description = "A second click on the same sticker sends it.",
});

base::options::toggle ConfirmGifsOption({
	.id = kOptionConfirmGifs,
	.name = "GIFs",
	.description = "A second click on the same GIF sends it.",
});

base::options::toggle ConfirmVoiceOption({
	.id = kOptionConfirmVoice,
	.name = "Voice and video messages",
	.description = "Recordings stop in the preview instead of sending.",
});

base::options::toggle PunctualScheduledOption({
	.id = kOptionPunctualScheduled,
	.name = "Send scheduled messages on time",
	.description = "Tele sends them itself while it's running.",
});

base::options::toggle HdPhotosOption({
	.id = kOptionHdPhotos,
	.name = "Send photos in HD by default",
	.description = "Ignores the choice from last time.",
	.defaultValue = true,
});

base::options::toggle PadPhotosOption({
	.id = kOptionPadPhotos,
	.name = "Pad images to send as photos",
	.description = "Adds black margins without stretching or cropping.",
});

base::options::toggle PhotoQualityOption({
	.id = kOptionPhotoQuality,
	.name = "Compress photos less",
	.description = "JPEG quality 94 instead of 87, for slightly bigger files.",
});

base::options::toggle ThinBrushOption({
	.id = kOptionThinBrush,
	.name = "Thinner brush in the photo editor",
	.description = "The smallest brush is 1 px instead of 3.4 px.",
});

base::options::toggle GifVideoOption({
	.id = kOptionGifVideo,
	.name = "Send GIFs as videos and videos as GIFs",
	.defaultValue = true,
});

base::options::option<QString> SilentVideoAsOption({
	.id = kOptionSilentVideoAs,
	.name = "Send videos without sound as",
	.description = "Each one can still be switched before sending.",
});

base::options::toggle AudioVoiceOption({
	.id = kOptionAudioVoice,
	.name = "Send audio files as voice",
	.defaultValue = true,
});

base::options::toggle DownloadsPerChatOption({
	.id = kOptionDownloadsPerChat,
	.name = "Save downloads into a folder per chat",
	.description = "A chat's menu can pick its own folder.",
});

base::options::option<QString> DownloadsMaxAgeOption({
	.id = kOptionDownloadsMaxAge,
	.name = "Delete old downloads",
});

base::options::option<QString> DownloadsMaxSizeOption({
	.id = kOptionDownloadsMaxSize,
	.name = "Downloads size limit",
	.description = "Only unchanged files tele downloaded there by itself "
		"while a limit was on are deleted, oldest first and permanently.",
});

base::options::option<QString> ChatBackgroundsOption({
	.id = kOptionChatBackgrounds,
	.name = "Chat backgrounds",
	.description = "Chats with a background only you see, set in a chat's menu.",
});

base::options::toggle BackgroundMenuOption({
	.id = kOptionBackgroundMenu,
	.name = "Background item in chat menus",
	.defaultValue = true,
});

base::options::option<QString> UsernameAliasesOption({
	.id = kOptionUsernameAliases,
	.name = "Username aliases",
	.description = "Your own @names for chats, set in a chat's menu.",
});

base::options::toggle AliasMenuOption({
	.id = kOptionAliasMenu,
	.name = "Alias item in chat menus",
	.defaultValue = true,
});

base::options::toggle PinnedBarMenuOption({
	.id = kOptionPinnedBarMenu,
	.name = "Hide and show the pinned bar",
	.description = "From a chat's menu, in chats where you can't unpin.",
	.defaultValue = true,
});

base::options::toggle SelectManyOption({
	.id = kOptionSelectMany,
	.name = "Select more than 100 messages",
	.description = "Up to 10000; deleting and forwarding go out in parts "
		"of 100.",
});

base::options::toggle QuickViewOption({
	.id = kOptionQuickView,
	.name = "Open text files in tele",
	.description = "JSON, code, text and CSV files open formatted, like .md files.",
	.defaultValue = true,
});

base::options::toggle SaveSelectedOption({
	.id = kOptionSaveSelected,
	.name = "Save selected media",
	.description = "A Save button in the selection bar puts the files in a "
		"folder or one ZIP.",
	.defaultValue = true,
});

base::options::option<QString> SaveSelectedFolderOption({
	.id = kOptionSaveSelectedFolder,
	.name = "Save selected media folder",
});

base::options::toggle NoPhoneInHeaderOption({
	.id = kOptionNoPhoneInHeader,
	.name = "Names instead of phone numbers in chats",
	.description = "For non-contacts who shared their number, the profile "
		"still shows it.",
});

base::options::toggle NftPurchasePriceOption({
	.id = kOptionNftPurchasePrice,
	.name = "Collectible prices at the purchase date",
	.description = "Usernames and numbers use the TON rate of the purchase "
		"day, else Fragment's price.",
});

base::options::option<QString> LinkRewritesOption({
	.id = kOptionLinkRewrites,
	.name = "Link rewrites",
	.description = "Applies to links you paste into a message.",
});

base::options::toggle RewritePreviewOnlyOption({
	.id = kOptionRewritePreviewOnly,
	.name = "Rewrite only the preview",
});

base::options::option<QString> LocalNamesOption({
	.id = kOptionLocalNames,
	.name = "Custom names",
	.description = "Only you see them, set in a user's menu.",
});

base::options::toggle LocalNameMenuOption({
	.id = kOptionLocalNameMenu,
	.name = "Name item in chat menus",
	.defaultValue = true,
});

base::options::option<QString> AppIconOption({
	.id = kOptionAppIcon,
	.name = "App icon",
	.description = "The exe file and pinned shortcuts keep the original "
		"icon.",
});

base::options::option<QString> TrayIconOption({
	.id = kOptionTrayIcon,
	.name = "Tray icon",
	.description = "Picking an icon turns off the monochrome tray icon.",
});

base::options::option<QString> LanguageOption({
	.id = kOptionLanguage,
	.name = "Language",
	.restartRequired = true,
});

base::options::toggle LocalDraftsOption({
	.id = kOptionLocalDrafts,
	.name = "Keep drafts on this device",
	.description = "Drafts skip the cloud, and cloud drafts from other "
		"devices are ignored.",
});

base::options::toggle DraftsMenuOption({
	.id = kOptionDraftsMenu,
	.name = "Drafts in the send menu",
	.defaultValue = true,
});

base::options::toggle LocalPinsOption({
	.id = kOptionLocalPins,
	.name = "Pin chats past the limit",
	.description = "Extra pins stay on this device.",
});

base::options::toggle DockedAttachmentsOption({
	.id = kOptionDockedAttachments,
	.name = "Attach media above the field",
	.description = "Replaces the send box; attachments stay in the chat "
		"until sent.",
});

base::options::toggle DockedGridOption({
	.id = kOptionDockedGrid,
	.name = "Docked media as album grid",
});

base::options::toggle ResizableFieldOption({
	.id = kOptionResizableField,
	.name = "Resizable message field",
});

base::options::option<int> FieldHeightOption({
	.id = kOptionFieldHeight,
	.name = "Message field height",
});

base::options::toggle LocalFoldersOption({
	.id = kOptionLocalFolders,
	.name = "Folders past the limit",
	.description = "What doesn't fit the server limit stays on this "
		"device.",
});

base::options::toggle UnsortedFolderOption({
	.id = kOptionUnsortedFolder,
	.name = "Unsorted folder",
	.description = "Every chat that isn't in another folder, except "
		"archived ones.",
});

base::options::toggle CompactFoldersOption({
	.id = kOptionCompactFolders,
	.name = "Compact icon folders",
	.description = "Applies when folders show icons only.",
});

base::options::toggle SelectChatsOption({
	.id = kOptionSelectChats,
	.name = "Select several chats",
	.description = "Alt+click selects chats instead of previewing them.",
});

base::options::toggle FullChatPreviewOption({
	.id = kOptionFullChatPreview,
	.name = "Preview chats in the chat area",
	.description = "Alt+click or holding a userpic opens the chat read-only, "
		"leaving messages unread.",
});

base::options::toggle ListDatesOption({
	.id = kOptionListDates,
	.name = "Date filter in long lists",
	.description = "Star and TON transactions, shared media and profile "
		"gifts.",
});

base::options::toggle BookmarksOption({
	.id = kOptionBookmarks,
	.name = "Message bookmarks",
});

base::options::toggle ReturnPointOption({
	.id = kOptionReturnPoint,
	.name = "Return to where you were reading",
	.description = "After you send a message while scrolled up.",
});

base::options::toggle NoGesturesOption({
	.id = kOptionNoGestures,
	.name = "Turn off touchpad gestures",
});

base::options::toggle NoSwipeReplyOption({
	.id = kOptionNoSwipeReply,
	.name = "Swipe to reply",
});

base::options::toggle NoSwipeBackOption({
	.id = kOptionNoSwipeBack,
	.name = "Swipe back",
	.description = "Also covers swiping between tabs, folders and photos.",
});

base::options::toggle HideCountersOption({
	.id = kOptionHideCounters,
	.name = "Hide unread counters",
});

base::options::toggle HideFolderCountersOption({
	.id = kOptionHideFolderCounters,
	.name = "Folder tabs",
});

base::options::toggle HideAppCounterOption({
	.id = kOptionHideAppCounter,
	.name = "Taskbar and tray",
});

base::options::toggle CounterSkipArchiveOption({
	.id = kOptionCounterSkipArchive,
	.name = "Leave out the archive",
	.description = "Archived chats don't add to the taskbar and tray count.",
});

base::options::toggle CounterAccountsOption({
	.id = kOptionCounterAccounts,
	.name = "Leave out accounts",
	.description = "Right-click an account in the main menu to leave it out "
		"of the count.",
	.defaultValue = true,
});

base::options::toggle BigExportOption({
	.id = kOptionBigExport,
	.name = "Bigger, faster chat export",
	.description = "10000 messages per HTML file instead of 1000, files "
		"downloaded in 1 MB parts.",
});

base::options::option<QString> UncountedAccountsOption({
	.id = kOptionUncountedAccounts,
	.name = "Uncounted accounts",
	.description = "Accounts left out of the app's unread count.",
});

base::options::toggle ViewerLoopOption({
	.id = kOptionViewerLoop,
	.name = "Loop videos",
});

base::options::option<QString> TranslateOutToOption({
	.id = kOptionTranslateOutTo,
	.name = "Translate your message to",
});

base::options::toggle HidePhoneInProfileOption({
	.id = kOptionHidePhoneInProfile,
	.name = "Hide phone numbers in profiles",
});

base::options::toggle StickerCaptionsShowOption({
	.id = kOptionStickerCaptionsShow,
	.name = "Show sticker captions",
	.description = "Also in the chat list, replies and notifications.",
});

base::options::toggle StickerCaptionsSendOption({
	.id = kOptionStickerCaptionsSend,
	.name = "Send stickers with captions",
	.description = "A sticker picked while the field has text takes it "
		"as a caption, and captions of your stickers can be edited.",
});

base::options::toggle ChainMentionsOption({
	.id = kOptionChainMentions,
	.name = "Mention several people in a row",
	.description = "Right-click or Tab in the mention list adds the person "
		"and opens the list for the next one.",
});

base::options::option<QString> LocalPasswordOption({
	.id = kOptionLocalPassword,
	.name = "Local password",
});

base::options::toggle LocalPasswordTransferOption({
	.id = kOptionLocalPasswordTransfer,
	.name = "Transferring gifts",
	.defaultValue = true,
});

base::options::toggle LocalPasswordConvertOption({
	.id = kOptionLocalPasswordConvert,
	.name = "Converting gifts to stars",
	.defaultValue = true,
});

base::options::toggle LocalPasswordSellOption({
	.id = kOptionLocalPasswordSell,
	.name = "Selling gifts",
	.defaultValue = true,
});

base::options::toggle LocalPasswordUpgradeOption({
	.id = kOptionLocalPasswordUpgrade,
	.name = "Upgrading gifts",
	.defaultValue = true,
});

base::options::toggle LocalPasswordBuyOption({
	.id = kOptionLocalPasswordBuy,
	.name = "Buying gifts",
	.defaultValue = true,
});

base::options::toggle LocalPasswordSendOption({
	.id = kOptionLocalPasswordSend,
	.name = "Sending gifts",
	.defaultValue = true,
});

base::options::toggle LocalPasswordReactionsOption({
	.id = kOptionLocalPasswordReactions,
	.name = "Paid reactions",
	.defaultValue = true,
});

base::options::toggle LocalPasswordPaidMediaOption({
	.id = kOptionLocalPasswordPaidMedia,
	.name = "Paid media",
	.defaultValue = true,
});

base::options::toggle LocalPasswordPaidMessagesOption({
	.id = kOptionLocalPasswordPaidMessages,
	.name = "Paid messages and suggested posts",
	.defaultValue = true,
});

base::options::toggle LocalPasswordSubscriptionsOption({
	.id = kOptionLocalPasswordSubscriptions,
	.name = "Subscriptions",
	.defaultValue = true,
});

base::options::toggle LocalPasswordBotPaymentsOption({
	.id = kOptionLocalPasswordBotPayments,
	.name = "Bot payments",
	.defaultValue = true,
});

base::options::toggle LocalPasswordStakingOption({
	.id = kOptionLocalPasswordStaking,
	.name = "Staking Grams",
	.defaultValue = true,
});

base::options::toggle LocalPasswordGramsOption({
	.id = kOptionLocalPasswordGrams,
	.name = "Sending Grams",
	.defaultValue = true,
});

base::options::toggle InvisibleNamesOption({
	.id = kOptionInvisibleNames,
	.name = "Show usernames for invisible names",
});

base::options::option<QString> InvisibleNamesFallbackOption({
	.id = kOptionInvisibleNamesFallback,
	.name = "Without a username",
});

base::options::option<QString> InvisibleNamesPhraseOption({
	.id = kOptionInvisibleNamesPhrase,
	.name = "Phrase",
});

base::options::toggle ShowHiddenCharsOption({
	.id = kOptionShowHiddenChars,
	.name = "Show hidden characters",
	.description = "Ordinary spaces, line breaks and tabs stay as they are.",
});

base::options::toggle ForwardOneByOneOption({
	.id = kOptionForwardOneByOne,
	.name = "Forward messages one by one",
	.description = "Albums stay together; many at once can hit rate limits.",
});

base::options::toggle ProfilePhotoBgOption({
	.id = kOptionProfilePhotoBg,
	.name = "Blurred photo as profile background",
});

base::options::toggle ProfilePhotoBgWholeOption({
	.id = kOptionProfilePhotoBgWhole,
	.name = "Fill the whole profile",
});

base::options::toggle RemoveMyMessagesOption({
	.id = kOptionRemoveMyMessages,
	.name = "Remove my messages",
	.description = "Adds it to chat menus; deletes for everyone, newest first.",
});

void MigrateHideCalls() {
	if (!HideCallsOption.value()) {
		return;
	}
	HideCallsOption.set(false);
	if (CallButtonOption.value().isEmpty()) {
		CallButtonOption.set(u"hide"_q);
	}
}

void HashTitleBuild(base::options::option<QString> &option) {
	const auto value = option.value();
	if (value == option.defaultValue()) {
		return;
	}
	const auto hashed = Titles::HashBuilds(value);
	if (hashed != value) {
		option.set(hashed);
	}
}

void MigrateTitleBuild() {
	if (TitleBuildHashOption.value()) {
		return;
	}
	TitleBuildHashOption.set(true);
	HashTitleBuild(TitleTemplateOption);
	HashTitleBuild(WindowTitleTemplateOption);
}

} // namespace

bool HideStories() {
	return HideStoriesOption.value();
}

bool WatchStoriesInvisibly() {
	return InvisibleStoriesOption.value();
}

bool NoReadMetrics() {
	return NoReadMetricsOption.value();
}

bool HideBotPreviews() {
	return HideBotPreviewsOption.value();
}

bool GhostStories() {
	return GhostStoriesOption.value();
}

rpl::producer<> InvisibleStoriesChanges() {
	return rpl::merge(
		InvisibleStoriesOption.changes(),
		GhostOption.changes(),
		GhostStoriesOption.changes());
}

bool Ghost() {
	return GhostOption.value();
}

rpl::producer<bool> GhostValue() {
	return rpl::single(
		rpl::empty
	) | rpl::then(
		GhostOption.changes()
	) | rpl::map([] {
		return GhostOption.value();
	});
}

void SetGhost(bool enabled) {
	GhostOption.set(enabled);
}

bool GhostRead() {
	return GhostReadOption.value();
}

bool GhostReadOnReply() {
	return GhostReadOnReplyOption.value();
}

bool GhostTyping() {
	return GhostTypingOption.value();
}

bool GhostOnline() {
	return GhostOnlineOption.value();
}

rpl::producer<> GhostOnlineChanges() {
	return rpl::merge(
		GhostOption.changes(),
		GhostOnlineOption.changes());
}

bool GhostSchedule() {
	return GhostScheduleOption.value();
}

bool GhostSchedulePending() {
	return GhostSchedulePendingOption.value();
}

rpl::producer<bool> GhostSchedulePendingChanges() {
	return GhostSchedulePendingOption.changes(
	) | rpl::map([] {
		return GhostSchedulePendingOption.value();
	});
}

void SetGhostChats(const QString &value) {
	GhostChatsOption.set(value);
}

rpl::producer<QString> GhostChatsValue() {
	return rpl::single(
		rpl::empty
	) | rpl::then(
		GhostChatsOption.changes()
	) | rpl::map([] {
		return GhostChatsOption.value();
	});
}

bool ButtonPayloads() {
	return ButtonPayloadsOption.value();
}

bool CopyButtonData() {
	return CopyButtonDataOption.value();
}

bool AutoUpdate() {
	return AutoUpdateOption.value();
}

rpl::producer<bool> AutoUpdateValue() {
	return rpl::single(
		rpl::empty
	) | rpl::then(
		AutoUpdateOption.changes()
	) | rpl::map([] {
		return AutoUpdateOption.value();
	});
}

bool ClassicUpdateButton() {
	return ClassicUpdateButtonOption.value();
}

rpl::producer<bool> ClassicUpdateButtonValue() {
	return rpl::single(
		rpl::empty
	) | rpl::then(
		ClassicUpdateButtonOption.changes()
	) | rpl::map([] {
		return ClassicUpdateButtonOption.value();
	});
}

bool ShowChangelog() {
	return ShowChangelogOption.value();
}

int ChangelogShown() {
	return ChangelogShownOption.value();
}

QString ChangelogAccounts() {
	return ChangelogAccountsOption.value();
}

void SetChangelogAccounts(const QString &value) {
	ChangelogAccountsOption.set(value);
}

QString KnownSettings() {
	return KnownSettingsOption.value();
}

void SetKnownSettings(const QString &value) {
	KnownSettingsOption.set(value);
}

bool GroupQuickReplies() {
	return GroupQuickRepliesOption.value();
}

bool QuickRepliesByName() {
	return QuickRepliesByNameOption.value();
}

bool RegexSearchInChats() {
	return RegexSearchOption.value();
}

rpl::producer<bool> RegexSearchInChatsValue() {
	return rpl::single(
		rpl::empty
	) | rpl::then(
		RegexSearchOption.changes()
	) | rpl::map([] {
		return RegexSearchOption.value();
	});
}

bool SearchTypes() {
	return SearchTypesOption.value();
}

bool PlainSearchCalendar() {
	return PlainSearchCalendarOption.value();
}

bool CalendarFirstMessage() {
	return CalendarFirstMessageOption.value();
}

bool ReturnAfterJumps() {
	return ReturnAfterJumpsOption.value();
}

bool MutualContactMark() {
	return MutualContactMarkOption.value();
}

rpl::producer<bool> MutualContactMarkValue() {
	return rpl::single(
		rpl::empty
	) | rpl::then(
		MutualContactMarkOption.changes()
	) | rpl::map([] {
		return MutualContactMarkOption.value();
	});
}

bool TranslitGlobalSearch() {
	return TranslitGlobalSearchOption.value();
}

rpl::producer<bool> SearchTypesValue() {
	return rpl::single(
		rpl::empty
	) | rpl::then(
		SearchTypesOption.changes()
	) | rpl::map([] {
		return SearchTypesOption.value();
	});
}

bool LowercaseStrings() {
	return LowercaseOption.value();
}

bool ScaleOnePercent() {
	return ScaleOnePercentOption.value();
}

bool SmallWindow() {
	return SmallWindowOption.value();
}

rpl::producer<> SmallWindowChanges() {
	return SmallWindowOption.changes() | rpl::to_empty;
}

rpl::producer<bool> RoundedWindowCornersValue() {
	return rpl::single(
		rpl::empty
	) | rpl::then(
		RoundedWindowCornersOption.changes() | rpl::to_empty
	) | rpl::map([] {
		return RoundedWindowCornersOption.value();
	});
}

QString AvatarShapeSetting() {
	return AvatarShapeOption.value();
}

void SetAvatarShapeSetting(const QString &value) {
	AvatarShapeOption.set(value);
}

rpl::producer<QString> AvatarShapeSettingValue() {
	return rpl::single(
		rpl::empty
	) | rpl::then(
		AvatarShapeOption.changes()
	) | rpl::map([] {
		return AvatarShapeOption.value();
	});
}

bool FontFix() {
	return FontFixOption.value();
}

bool ClassicOpenSans() {
	return ClassicOpenSansOption.value();
}

bool ForceWallet() {
	return ForceWalletOption.value();
}

bool WalletRotate() {
	return WalletRotateOption.value();
}

rpl::producer<bool> WalletRotateValue() {
	return rpl::single(
		rpl::empty
	) | rpl::then(
		WalletRotateOption.changes()
	) | rpl::map([] {
		return WalletRotateOption.value();
	});
}

bool WalletKeepOld() {
	return WalletKeepOldOption.value();
}

bool WalletPrivateKeys() {
	return WalletPrivateKeysOption.value();
}

rpl::producer<bool> WalletPrivateKeysValue() {
	return rpl::single(
		rpl::empty
	) | rpl::then(
		WalletPrivateKeysOption.changes()
	) | rpl::map([] {
		return WalletPrivateKeysOption.value();
	});
}

bool WalletCopyWords() {
	return WalletCopyWordsOption.value();
}

rpl::producer<bool> WalletCopyWordsValue() {
	return rpl::single(
		rpl::empty
	) | rpl::then(
		WalletCopyWordsOption.changes()
	) | rpl::map([] {
		return WalletCopyWordsOption.value();
	});
}

bool SecretChats() {
	return SecretChatsOption.value();
}

QString CallButton() {
	MigrateHideCalls();
	return CallButtonOption.value();
}

void SetCallButton(const QString &value) {
	MigrateHideCalls();
	CallButtonOption.set(value);
}

rpl::producer<QString> CallButtonValue() {
	return rpl::single(
		rpl::empty
	) | rpl::then(
		CallButtonOption.changes()
	) | rpl::map([] {
		return CallButton();
	});
}

QString GroupCallButton() {
	return GroupCallButtonOption.value();
}

void SetGroupCallButton(const QString &value) {
	GroupCallButtonOption.set(value);
}

rpl::producer<QString> GroupCallButtonValue() {
	return rpl::single(
		rpl::empty
	) | rpl::then(
		GroupCallButtonOption.changes()
	) | rpl::map([] {
		return GroupCallButtonOption.value();
	});
}

bool BubbleBadges() {
	return BubbleBadgesOption.value();
}

bool OnlineInBigGroups() {
	return OnlineInBigGroupsOption.value();
}

rpl::producer<bool> OnlineInBigGroupsValue() {
	return rpl::single(
		rpl::empty
	) | rpl::then(
		OnlineInBigGroupsOption.changes()
	) | rpl::map([] {
		return OnlineInBigGroupsOption.value();
	});
}

bool HideSponsored() {
	return HideSponsoredOption.value();
}

rpl::producer<bool> HideSponsoredValue() {
	return rpl::single(
		rpl::empty
	) | rpl::then(
		HideSponsoredOption.changes()
	) | rpl::map([] {
		return HideSponsoredOption.value();
	});
}

bool HideProxySponsor() {
	return HideProxySponsorOption.value();
}

rpl::producer<> HideProxySponsorChanges() {
	return HideProxySponsorOption.changes() | rpl::to_empty;
}

bool NoLinkWarning() {
	return NoLinkWarningOption.value();
}

bool TakeLegacyOpenLinksInApps() {
	if (!OpenLinksInAppsOption.value()) {
		return false;
	}
	OpenLinksInAppsOption.set(false);
	return true;
}

QString AppLinks() {
	return AppLinksOption.value();
}

void SetAppLinks(const QString &value) {
	AppLinksOption.set(value);
}

rpl::producer<QString> AppLinksValue() {
	return rpl::single(
		rpl::empty
	) | rpl::then(
		AppLinksOption.changes()
	) | rpl::map([] {
		return AppLinksOption.value();
	});
}

bool CleanOpenedLinks() {
	return CleanOpenedLinksOption.value();
}

bool CleanSentLinks() {
	return CleanSentLinksOption.value();
}

bool RemoveInvisibleCopyLinks() {
	return RemoveInvisibleCopyLinksOption.value();
}

QString LinkPreviews() {
	return LinkPreviewsOption.value();
}

void SetLinkPreviews(const QString &value) {
	LinkPreviewsOption.set(value);
}

rpl::producer<QString> LinkPreviewsValue() {
	return rpl::single(
		rpl::empty
	) | rpl::then(
		LinkPreviewsOption.changes()
	) | rpl::map([] {
		return LinkPreviewsOption.value();
	});
}

bool LinkPreviewMenu() {
	return LinkPreviewMenuOption.value();
}

bool HideAllChats() {
	return HideAllChatsOption.value();
}

rpl::producer<> HideAllChatsChanges() {
	return HideAllChatsOption.changes();
}

bool HideCommunities() {
	return HideCommunitiesOption.value();
}

rpl::producer<> HideCommunitiesChanges() {
	return HideCommunitiesOption.changes();
}

bool HideGiftOffers() {
	return HideGiftOffersOption.value();
}

rpl::producer<> HideGiftOffersChanges() {
	return HideGiftOffersOption.changes();
}

bool HideSimilarAfterJoin() {
	return HideSimilarOption.value() && HideSimilarJoinOption.value();
}

bool HideSimilarInProfiles() {
	return HideSimilarOption.value() && HideSimilarProfileOption.value();
}

bool JumpToFirst() {
	return JumpToFirstOption.value();
}

bool GhostInMenu() {
	return GhostInMenuOption.value();
}

bool StaticUserpicsList() {
	return StaticUserpicsListOption.value();
}

rpl::producer<> StaticUserpicsListChanges() {
	return StaticUserpicsListOption.changes();
}

bool HideListPreviews() {
	return HideListPreviewsOption.value();
}

rpl::producer<> HideListPreviewsChanges() {
	return HideListPreviewsOption.changes();
}

bool ChatListNoReorderAnimation() {
	return ChatListNoReorderAnimationOption.value();
}

bool ReduceMotion() {
	return ReduceMotionOption.value();
}

rpl::producer<> ReduceMotionChanges() {
	return ReduceMotionOption.changes();
}

QString ReduceMotionSaved() {
	return ReduceMotionSavedOption.value();
}

void SetReduceMotionSaved(const QString &value) {
	ReduceMotionSavedOption.set(value);
}

bool ChatListPlaceholder() {
	return ChatListPlaceholderOption.value();
}

bool FoldersPlaceholder() {
	return FoldersPlaceholderOption.value();
}

bool PackPlaceholders() {
	return PackPlaceholdersOption.value();
}

bool LinkPreviewShine() {
	return LinkPreviewShineOption.value();
}

bool PeopleListPlaceholders() {
	return PeopleListPlaceholdersOption.value();
}

bool LoadingPlaceholders() {
	return LoadingPlaceholdersOption.value();
}

namespace {

[[nodiscard]] QString NormalizedRichShowMore(const QString &value) {
	return (value == u"chat"_q) ? value : QString();
}

} // namespace

QString NormalizeRichMessageLength(const QString &value) {
	if (value == u"all"_q) {
		return value;
	}
	auto ok = false;
	const auto blocks = value.toInt(&ok);
	return (ok
		&& blocks >= 1
		&& blocks <= kMaxRichMessageLength
		&& QString::number(blocks) == value)
		? value
		: QString();
}

QString RichMessageLength() {
	return NormalizeRichMessageLength(RichMessageLengthOption.value());
}

void SetRichMessageLength(const QString &value) {
	RichMessageLengthOption.set(NormalizeRichMessageLength(value));
}

rpl::producer<QString> RichMessageLengthValue() {
	return rpl::single(
		rpl::empty
	) | rpl::then(
		RichMessageLengthOption.changes()
	) | rpl::map([] {
		return RichMessageLength();
	});
}

bool TonSitesInBrowser() {
	return TonSitesInBrowserOption.value();
}

namespace {

[[nodiscard]] QString NormalizedTonAddressExplorer(const QString &value) {
	return (value == u"tonviewer"_q
		|| value == u"tonscan"_q
		|| value == u"gram"_q)
		? value
		: QString();
}

} // namespace

QString TonAddressExplorer() {
	return NormalizedTonAddressExplorer(TonAddressExplorerOption.value());
}

void SetTonAddressExplorer(const QString &value) {
	TonAddressExplorerOption.set(NormalizedTonAddressExplorer(value));
}

rpl::producer<QString> TonAddressExplorerValue() {
	return rpl::single(
		rpl::empty
	) | rpl::then(
		TonAddressExplorerOption.changes()
	) | rpl::map([] {
		return TonAddressExplorer();
	});
}

QString RichShowMore() {
	return NormalizedRichShowMore(RichShowMoreOption.value());
}

void SetRichShowMore(const QString &value) {
	RichShowMoreOption.set(NormalizedRichShowMore(value));
}

rpl::producer<QString> RichShowMoreValue() {
	return rpl::single(
		rpl::empty
	) | rpl::then(
		RichShowMoreOption.changes()
	) | rpl::map([] {
		return RichShowMore();
	});
}

bool SettingsLinkPreviews() {
	return SettingsLinkPreviewsOption.value();
}

rpl::producer<bool> SnowValue() {
	return rpl::single(
		rpl::empty
	) | rpl::then(
		SnowOption.changes() | rpl::to_empty
	) | rpl::map([] {
		return SnowOption.value();
	});
}

rpl::producer<bool> ListKeysValue() {
	return rpl::single(
		rpl::empty
	) | rpl::then(
		ListKeysOption.changes()
	) | rpl::map([] {
		return ListKeysOption.value();
	});
}

rpl::producer<bool> SmoothScrollValue() {
	return rpl::single(
		rpl::empty
	) | rpl::then(
		SmoothScrollOption.changes() | rpl::to_empty
	) | rpl::map([] {
		return SmoothScrollOption.value();
	});
}

bool ScrollStats() {
	return ScrollStatsOption.value();
}

bool StaticUserpicsChats() {
	return StaticUserpicsChatsOption.value();
}

rpl::producer<> StaticUserpicsChatsChanges() {
	return StaticUserpicsChatsOption.changes();
}

bool HideMentionsButton() {
	return HideMentionsButtonOption.value();
}

rpl::producer<> HideMentionsButtonChanges() {
	return HideMentionsButtonOption.changes();
}

bool HideReactionsButton() {
	return HideReactionsButtonOption.value();
}

rpl::producer<> HideReactionsButtonChanges() {
	return HideReactionsButtonOption.changes();
}

QString ReactionsStripCount() {
	return ReactionsStripCountOption.value();
}

void SetReactionsStripCount(const QString &value) {
	ReactionsStripCountOption.set(value);
}

rpl::producer<QString> ReactionsStripCountValue() {
	return rpl::single(
		rpl::empty
	) | rpl::then(
		ReactionsStripCountOption.changes()
	) | rpl::map([] {
		return ReactionsStripCountOption.value();
	});
}

QString ReactionsOrder() {
	return ReactionsOrderOption.value();
}

void SetReactionsOrder(const QString &value) {
	ReactionsOrderOption.set(value);
}

rpl::producer<QString> ReactionsOrderValue() {
	return rpl::single(
		rpl::empty
	) | rpl::then(
		ReactionsOrderOption.changes()
	) | rpl::map([] {
		return ReactionsOrderOption.value();
	});
}

bool NoAi() {
	return NoAiOption.value();
}

bool IncomingTransfersNotify() {
	return !NoMoney() && IncomingTransfersNotifyOption.value();
}

bool IncomingTransfersBadge() {
	return !NoMoney() && IncomingTransfersBadgeOption.value();
}

rpl::producer<> MoneyIncomingChanges() {
	return rpl::merge(
		IncomingTransfersNotifyOption.changes(),
		IncomingTransfersBadgeOption.changes());
}

bool NoMoney() {
	return NoMoneyOption.value();
}

bool NoWidgets() {
	return NoWidgetsOption.value();
}

bool NoNews() {
	return NoNewsOption.value();
}

rpl::producer<bool> MoneyHideBalancesValue() {
	return rpl::single(
		rpl::empty
	) | rpl::then(
		MoneyHideBalancesOption.changes()
	) | rpl::map([] {
		return MoneyHideBalancesOption.value();
	});
}

void SetMoneyHideBalances(bool hidden) {
	MoneyHideBalancesOption.set(hidden);
}

rpl::producer<bool> MoneyBalanceRowShown(rpl::producer<bool> shown) {
	return rpl::combine(
		std::move(shown),
		MoneyHideBalancesValue()
	) | rpl::map([](bool shown, bool hidden) {
		return shown && !hidden;
	});
}

rpl::producer<> NoAiChanges() {
	return NoAiOption.changes();
}

bool EmojiPanelClick() {
	return EmojiPanelClickOption.value();
}

bool AttachMenuClick() {
	return AttachMenuClickOption.value();
}

bool PinSets() {
	return PinSetsOption.value();
}

bool StickerZip() {
	return StickerZipOption.value();
}

QString StickerZipSettingsText() {
	return StickerZipSettingsOption.value();
}

void SetStickerZipSettingsText(const QString &value) {
	StickerZipSettingsOption.set(value);
}

QString FileNameTemplate() {
	return FileNameTemplateOption.value();
}

rpl::producer<QString> FileNameTemplateValue() {
	return rpl::single(
		rpl::empty
	) | rpl::then(
		FileNameTemplateOption.changes()
	) | rpl::map([] {
		return FileNameTemplateOption.value();
	});
}

rpl::producer<> PinSetsChanges() {
	return PinSetsOption.changes();
}

bool MediaPastLimit() {
	return MediaPastLimitOption.value();
}

rpl::producer<> MediaPastLimitChanges() {
	return MediaPastLimitOption.changes();
}

bool StickerFormats() {
	return StickerFormatsOption.value();
}

rpl::producer<bool> StickerFormatsValue() {
	return rpl::single(
		rpl::empty
	) | rpl::then(
		StickerFormatsOption.changes()
	) | rpl::map([] {
		return StickerFormatsOption.value();
	});
}

bool ShowGiftIds() {
	return ShowGiftIdsOption.value();
}

bool ShowRegularGiftIds() {
	return ShowRegularGiftIdsOption.value();
}

bool GiftQuantity() {
	return GiftQuantityOption.value();
}

bool SeeTgButton() {
	return SeeTgButtonOption.value();
}

bool GiftSearch() {
	return GiftSearchOption.value();
}

bool StarsTools() {
	return StarsToolsOption.value();
}

bool NoCollectibleTooltip() {
	return NoCollectibleTooltipOption.value();
}

bool GiftHiddenDim() {
	return GiftHiddenDimOption.value();
}

bool GiftSelect() {
	return GiftSelectOption.value();
}

bool GiftStudioMenu() {
	return GiftStudioMenuOption.value();
}

bool GiftStudioMainMenu() {
	return GiftStudioMainMenuOption.value();
}

bool GiftFakeUpgrade() {
	return GiftFakeUpgradeOption.value();
}

bool PeerIdsWithoutSpaces() {
	return PeerIdsWithoutSpacesOption.value();
}

bool BotApiPeerIds() {
	return BotApiPeerIdsOption.value();
}

bool StickerSetOwner() {
	return StickerSetOwnerOption.value();
}

rpl::producer<> PeerIdFormatChanges() {
	return rpl::merge(
		PeerIdsWithoutSpacesOption.changes(),
		BotApiPeerIdsOption.changes());
}

bool ShowDc() {
	return ShowDcOption.value();
}

bool MediaUploadDate() {
	return MediaUploadDateOption.value();
}

rpl::producer<bool> ShowDcValue() {
	return rpl::single(
		rpl::empty
	) | rpl::then(
		ShowDcOption.changes()
	) | rpl::map([] {
		return ShowDcOption.value();
	});
}

rpl::producer<bool> MergeIdDcValue() {
	return rpl::single(
		rpl::empty
	) | rpl::then(
		MergeIdDcOption.changes()
	) | rpl::map([] {
		return MergeIdDcOption.value();
	});
}

bool MessageIdMenu() {
	return MessageIdMenuOption.value();
}

bool HideIgnored() {
	return HideIgnoredOption.value();
}

rpl::producer<bool> HideIgnoredValue() {
	return rpl::single(
		rpl::empty
	) | rpl::then(
		HideIgnoredOption.changes()
	) | rpl::map([] {
		return HideIgnoredOption.value();
	});
}

bool MuteIgnored() {
	return MuteIgnoredOption.value();
}

bool IgnoreInMenu() {
	return IgnoreInMenuOption.value();
}

void SetIgnoredList(const QString &value) {
	IgnoredUsersOption.set(value);
}

rpl::producer<QString> IgnoredListValue() {
	return rpl::single(
		rpl::empty
	) | rpl::then(
		IgnoredUsersOption.changes()
	) | rpl::map([] {
		return IgnoredUsersOption.value();
	});
}

QString HiddenWords() {
	return HiddenWordsOption.value();
}

void SetHiddenWords(const QString &value) {
	HiddenWordsOption.set(value);
}

rpl::producer<QString> HiddenWordsValue() {
	return rpl::single(
		rpl::empty
	) | rpl::then(
		HiddenWordsOption.changes()
	) | rpl::map([] {
		return HiddenWordsOption.value();
	});
}

bool MusicQuality() {
	return MusicQualityOption.value();
}

bool ShortMediaPosition() {
	return ShortMediaPositionOption.value();
}

bool EditTime() {
	return EditTimeOption.value();
}

rpl::producer<bool> EditTimeValue() {
	return rpl::single(
		rpl::empty
	) | rpl::then(
		EditTimeOption.changes()
	) | rpl::map([] {
		return EditTimeOption.value();
	});
}

bool ForwardOriginalDate() {
	return ForwardOriginalDateOption.value();
}

rpl::producer<bool> HideStakingOfferValue() {
	return rpl::single(
		rpl::empty
	) | rpl::then(
		HideStakingOfferOption.changes()
	) | rpl::map([] {
		return HideStakingOfferOption.value();
	});
}

rpl::producer<bool> ForwardOriginalDateValue() {
	return rpl::single(
		rpl::empty
	) | rpl::then(
		ForwardOriginalDateOption.changes()
	) | rpl::map([] {
		return ForwardOriginalDateOption.value();
	});
}

bool MessageSeconds() {
	return MessageSecondsOption.value();
}

rpl::producer<bool> MessageSecondsValue() {
	return rpl::single(
		rpl::empty
	) | rpl::then(
		MessageSecondsOption.changes()
	) | rpl::map([] {
		return MessageSecondsOption.value();
	});
}

bool EditHistory() {
	return EditHistoryOption.value();
}

rpl::producer<bool> EditHistoryValue() {
	return rpl::single(
		rpl::empty
	) | rpl::then(
		EditHistoryOption.changes()
	) | rpl::map([] {
		return EditHistoryOption.value();
	});
}

bool EditHistoryPersist() {
	return EditHistoryOption.value() && EditHistoryPersistOption.value();
}

rpl::producer<bool> EditHistoryPersistValue() {
	return rpl::single(
		rpl::empty
	) | rpl::then(rpl::merge(
		EditHistoryOption.changes(),
		EditHistoryPersistOption.changes()
	)) | rpl::map([] {
		return EditHistoryPersist();
	}) | rpl::distinct_until_changed();
}

bool ReadLog() {
	return ReadLogOption.value();
}

bool KeepDeletedMessages() {
	return KeepDeletedOption.value();
}

bool KeepDeletedBots() {
	return KeepDeletedBotsOption.value();
}

bool KeepDeletedSaved() {
	return KeepDeletedSavedOption.value();
}

bool KeepDeletedOwn() {
	return KeepDeletedOwnOption.value();
}

bool KeepDeletedChats() {
	return KeepDeletedOption.value() && KeepDeletedChatsOption.value();
}

bool RecoverForwarded() {
	return KeepDeletedOption.value() && RecoverForwardedOption.value();
}

rpl::producer<bool> KeepDeletedChatsValue() {
	return rpl::single(
		rpl::empty
	) | rpl::then(rpl::merge(
		KeepDeletedOption.changes(),
		KeepDeletedChatsOption.changes()
	)) | rpl::map([] {
		return KeepDeletedChats();
	}) | rpl::distinct_until_changed();
}

bool KeepDeletedPersist() {
	return KeepDeletedOption.value() && KeepDeletedPersistOption.value();
}

rpl::producer<bool> KeepDeletedPersistValue() {
	return rpl::single(
		rpl::empty
	) | rpl::then(rpl::merge(
		KeepDeletedOption.changes(),
		KeepDeletedPersistOption.changes()
	)) | rpl::map([] {
		return KeepDeletedPersist();
	}) | rpl::distinct_until_changed();
}

bool DeletedTrashIcon() {
	return KeepDeletedOption.value() && DeletedIconOption.value();
}

rpl::producer<bool> DeletedTrashIconValue() {
	return rpl::single(
		rpl::empty
	) | rpl::then(rpl::merge(
		KeepDeletedOption.changes(),
		DeletedIconOption.changes()
	)) | rpl::map([] {
		return DeletedTrashIcon();
	}) | rpl::distinct_until_changed();
}

bool DeletedOutOfLists() {
	return KeepDeletedOption.value() && DeletedOutOfListsOption.value();
}

rpl::producer<bool> DeletedOutOfListsValue() {
	return rpl::single(
		rpl::empty
	) | rpl::then(rpl::merge(
		KeepDeletedOption.changes(),
		DeletedOutOfListsOption.changes()
	)) | rpl::map([] {
		return DeletedOutOfLists();
	}) | rpl::distinct_until_changed();
}

QString DeletedReply() {
	return DeletedReplyOption.value();
}

void SetDeletedReply(const QString &value) {
	DeletedReplyOption.set(value);
}

rpl::producer<QString> DeletedReplyValue() {
	return rpl::single(
		rpl::empty
	) | rpl::then(
		DeletedReplyOption.changes()
	) | rpl::map([] {
		return DeletedReplyOption.value();
	});
}

QString DeletedQuoteName() {
	return DeletedQuoteNameOption.value();
}

void SetDeletedQuoteName(const QString &value) {
	DeletedQuoteNameOption.set(value);
}

rpl::producer<QString> DeletedQuoteNameValue() {
	return rpl::single(
		rpl::empty
	) | rpl::then(
		DeletedQuoteNameOption.changes()
	) | rpl::map([] {
		return DeletedQuoteNameOption.value();
	});
}

QString SavedHistoryPeriod() {
	return SavedHistoryPeriodOption.value();
}

void SetSavedHistoryPeriod(const QString &value) {
	SavedHistoryPeriodOption.set(value);
}

rpl::producer<QString> SavedHistoryPeriodValue() {
	return rpl::single(
		rpl::empty
	) | rpl::then(
		SavedHistoryPeriodOption.changes()
	) | rpl::map([] {
		return SavedHistoryPeriodOption.value();
	});
}

bool RevealSpoilers() {
	return RevealSpoilersOption.value();
}

rpl::producer<> RevealSpoilersChanges() {
	return RevealSpoilersOption.changes();
}

bool CodeLineNumbers() {
	return CodeLineNumbersOption.value();
}

rpl::producer<> CodeLineNumbersChanges() {
	return CodeLineNumbersOption.changes();
}

bool HideBubbleTails() {
	return HideBubbleTailsOption.value();
}

rpl::producer<> HideBubbleTailsChanges() {
	return HideBubbleTailsOption.changes() | rpl::to_empty;
}

bool BubblePadding() {
	return HideBubbleTailsOption.value() && BubblePaddingOption.value();
}

bool NoEmojiOutline() {
	return NoEmojiOutlineOption.value();
}

rpl::producer<> NoEmojiOutlineChanges() {
	return NoEmojiOutlineOption.changes() | rpl::to_empty;
}

bool BiggerRoundVideos() {
	return BiggerRoundVideosOption.value();
}

rpl::producer<bool> BiggerRoundVideosValue() {
	return rpl::single(
		rpl::empty
	) | rpl::then(
		BiggerRoundVideosOption.changes()
	) | rpl::map([] {
		return BiggerRoundVideosOption.value();
	});
}

bool RoundSeekAnywhere() {
	return RoundSeekAnywhereOption.value();
}

bool CopyProtected() {
	return CopyProtectedOption.value();
}

bool RichQuote() {
	return RichQuoteOption.value();
}

bool MultiQuote() {
	return MultiQuoteOption.value();
}

bool PromoteReplyQuotes() {
	return PromoteReplyQuotesOption.value();
}

rpl::producer<> PromoteReplyQuotesChanges() {
	return PromoteReplyQuotesOption.changes();
}

bool KeepSecretMedia() {
	return KeepSecretMediaOption.value();
}

bool ScreenshotSecretMedia() {
	return ScreenshotSecretMediaOption.value();
}

bool AllowScreenCapture() {
	return AllowScreenCaptureOption.value();
}

rpl::producer<> AllowScreenCaptureChanges() {
	return AllowScreenCaptureOption.changes();
}

bool StreamerMode() {
	return StreamerModeOption.value();
}

rpl::producer<bool> StreamerModeValue() {
	return rpl::single(
		rpl::empty
	) | rpl::then(
		StreamerModeOption.changes()
	) | rpl::map([] {
		return StreamerModeOption.value();
	});
}

void SetStreamerMode(bool enabled) {
	StreamerModeOption.set(enabled);
}

bool StreamerModeInMenu() {
	return StreamerModeInMenuOption.value();
}

bool ViewAsTl() {
	return ViewAsTlOption.value();
}

bool ParallelUploads() {
	return ParallelUploadsOption.value();
}

bool Calcmula() {
	return CalcmulaOption.value();
}

bool CalcmulaPreview() {
	return CalcmulaPreviewOption.value();
}

bool CalcmulaInline() {
	return CalcmulaInlineOption.value();
}

bool TranslateOut() {
	return TranslateOutOption.value();
}

bool CopyEmojiId() {
	return CopyEmojiIdOption.value();
}

bool CopyFilePath() {
	return CopyFilePathOption.value() && !Platform::IsMobile();
}

bool RestrictMenu() {
	return RestrictMenuOption.value();
}

bool CopyMarkdown() {
	return CopyMarkdownOption.value();
}

bool RmbBesideBubble() {
	return RmbBesideBubbleOption.value();
}

bool SideMenuRightClick() {
	return SideMenuRightClickOption.value();
}

bool ShotInMenu() {
	return ShotOption.value();
}

QString ShotView() {
	return ShotViewOption.value();
}

void SetShotView(const QString &value) {
	ShotViewOption.set(value);
}

QString ServerUrl() {
	return ServerUrlOption.value();
}

void SetServerUrl(const QString &url) {
	ServerUrlOption.set(url);
}

rpl::producer<QString> ServerUrlValue() {
	return rpl::single(
		rpl::empty
	) | rpl::then(
		ServerUrlOption.changes()
	) | rpl::map([] {
		return ServerUrlOption.value();
	});
}

bool ServerUsernames() {
	return ServerUsernamesOption.value();
}

rpl::producer<> ServerUsernamesChanges() {
	return ServerUsernamesOption.changes();
}

bool NoticesServer() {
	return NoticesServerOption.value();
}

rpl::producer<> NoticesServerChanges() {
	return NoticesServerOption.changes();
}

QString TitleTemplate() {
	MigrateTitleBuild();
	return TitleTemplateOption.value();
}

void SetTitleTemplate(const QString &value) {
	MigrateTitleBuild();
	TitleTemplateOption.set(value);
}

rpl::producer<QString> TitleTemplateValue() {
	MigrateTitleBuild();
	return rpl::single(
		rpl::empty
	) | rpl::then(
		TitleTemplateOption.changes()
	) | rpl::map([] {
		return TitleTemplateOption.value();
	});
}

QString WindowTitleTemplate() {
	MigrateTitleBuild();
	return WindowTitleTemplateOption.value();
}

void SetWindowTitleTemplate(const QString &value) {
	MigrateTitleBuild();
	WindowTitleTemplateOption.set(value);
}

rpl::producer<QString> WindowTitleTemplateValue() {
	MigrateTitleBuild();
	return rpl::single(
		rpl::empty
	) | rpl::then(
		WindowTitleTemplateOption.changes()
	) | rpl::map([] {
		return WindowTitleTemplateOption.value();
	});
}

QString MenuLayouts() {
	return MenuLayoutsOption.value();
}

void SetMenuLayouts(const QString &value) {
	MenuLayoutsOption.set(value);
}

rpl::producer<> MenuLayoutsChanges() {
	return MenuLayoutsOption.changes();
}

QString MessageMenuLegacy() {
	return MessageMenuLegacyOption.value();
}

void ClearMessageMenuLegacy() {
	MessageMenuLegacyOption.set(QString());
}

bool SentToBottom() {
	return SentToBottomOption.value();
}

bool NoTextSendingAnimation() {
	return NoTextSendingAnimationOption.value();
}

bool QueueBehindMedia() {
	return QueueBehindMediaOption.value();
}

rpl::producer<> QueueBehindMediaChanges() {
	return QueueBehindMediaOption.changes();
}

bool SendOlderReplies() {
	return SendOlderRepliesOption.value();
}

rpl::producer<> SendOlderRepliesChanges() {
	return SendOlderRepliesOption.changes();
}

bool DoubleEnterSend() {
	return DoubleEnterSendOption.value();
}

bool InlineWithoutVia() {
	return InlineWithoutViaOption.value();
}

bool InlineAsText() {
	return InlineAsTextOption.value();
}

bool ShowStartParam() {
	return StartParamOption.value();
}

rpl::producer<> ShowStartParamChanges() {
	return StartParamOption.changes();
}

bool TrustedAppLinks() {
	return TrustedAppLinksOption.value();
}

bool WebAppsNoFullscreen() {
	return WebAppsNoFullscreenOption.value();
}

bool HideBotEdited() {
	return HideBotEditedOption.value();
}

rpl::producer<> HideBotEditedChanges() {
	return HideBotEditedOption.changes();
}

bool NoRichPastePrompt() {
	return NoRichPastePromptOption.value();
}

rpl::producer<bool> LiveMarkdownValue() {
	return rpl::single(
		rpl::empty
	) | rpl::then(
		LiveMarkdownOption.changes()
	) | rpl::map([] {
		return LiveMarkdownOption.value();
	});
}

bool WrapSelectedText() {
	return WrapSelectedTextOption.value();
}

bool AutoCloseBrackets() {
	return AutoCloseBracketsOption.value();
}

bool KeepIndentation() {
	return KeepIndentationOption.value();
}

bool IndentSelectedLines() {
	return IndentSelectedLinesOption.value();
}

bool CycleCodeFormatting() {
	return CycleCodeFormattingOption.value();
}

QString ComposerIndentation() {
	const auto value = ComposerIndentationOption.value();
	return (value == u"2"_q || value == u"tab"_q) ? value : u"4"_q;
}

void SetComposerIndentation(const QString &value) {
	ComposerIndentationOption.set(
		(value == u"2"_q || value == u"tab"_q) ? value : u"4"_q);
}

rpl::producer<QString> ComposerIndentationValue() {
	return rpl::single(
		rpl::empty
	) | rpl::then(
		ComposerIndentationOption.changes()
	) | rpl::map([] {
		return ComposerIndentation();
	});
}

bool MergeMessages() {
	return MergeMessagesOption.value();
}

namespace {

[[nodiscard]] QString NormalizedMergeWindow(const QString &value) {
	return (value == u"30"_q
		|| value == u"60"_q
		|| value == u"300"_q
		|| value == u"600"_q)
		? value
		: u"120"_q;
}

[[nodiscard]] QString NormalizedMergeSeparator(const QString &value) {
	return (value == u"newline"_q
		|| value == u"space"_q
		|| value == u"custom"_q)
		? value
		: u"blank"_q;
}

} // namespace

QString MergeWindow() {
	return NormalizedMergeWindow(MergeWindowOption.value());
}

void SetMergeWindow(const QString &value) {
	MergeWindowOption.set(NormalizedMergeWindow(value));
}

rpl::producer<QString> MergeWindowValue() {
	return rpl::single(
		rpl::empty
	) | rpl::then(
		MergeWindowOption.changes()
	) | rpl::map([] {
		return MergeWindow();
	});
}

QString MergeSeparator() {
	return NormalizedMergeSeparator(MergeSeparatorOption.value());
}

void SetMergeSeparator(const QString &value) {
	MergeSeparatorOption.set(NormalizedMergeSeparator(value));
}

rpl::producer<QString> MergeSeparatorValue() {
	return rpl::single(
		rpl::empty
	) | rpl::then(
		MergeSeparatorOption.changes()
	) | rpl::map([] {
		return MergeSeparator();
	});
}

QString MergeCustomSeparator() {
	return MergeCustomSeparatorOption.value();
}

void SetMergeCustomSeparator(const QString &value) {
	MergeCustomSeparatorOption.set(value);
}

rpl::producer<QString> MergeCustomSeparatorValue() {
	return rpl::single(
		rpl::empty
	) | rpl::then(
		MergeCustomSeparatorOption.changes()
	) | rpl::map([] {
		return MergeCustomSeparator();
	});
}

bool HideGiftButton() {
	return HideGiftButtonOption.value();
}

rpl::producer<> HideGiftButtonChanges() {
	return HideGiftButtonOption.changes();
}

bool HideBirthdays() {
	return HideBirthdaysOption.value();
}

rpl::producer<> HideBirthdaysChanges() {
	return HideBirthdaysOption.changes();
}

bool TakeSilentByDefault() {
	if (!SilentByDefaultOption.value()) {
		return false;
	}
	SilentByDefaultOption.set(false);
	return true;
}

bool SilentPerChat() {
	return SilentPerChatOption.value();
}

rpl::producer<> SilentPerChatChanges() {
	return SilentPerChatOption.changes();
}

bool OnlineNotify() {
	return OnlineNotifyOption.value();
}

bool PeekLastSeen() {
	return PeekLastSeenOption.value();
}

bool ObservedActivity() {
	return ObservedActivityOption.value();
}

rpl::producer<bool> ObservedActivityValue() {
	return rpl::single(
		rpl::empty
	) | rpl::then(
		ObservedActivityOption.changes()
	) | rpl::map([] {
		return ObservedActivityOption.value();
	});
}

bool TypingHiddenLastSeen() {
	return TypingHiddenLastSeenOption.value();
}

bool NoticesCentre() {
	return NoticesOption.value();
}

rpl::producer<bool> NoticesCentreValue() {
	return rpl::single(
		rpl::empty
	) | rpl::then(
		NoticesOption.changes()
	) | rpl::map([] {
		return NoticesOption.value();
	});
}

bool NoticesLimits() {
	return NoticesLimitsOption.value();
}

bool NoticesLogLimits() {
	return NoticesLogLimitsOption.value();
}

bool NoticesTeleToasts() {
	return NoticesTeleToastsOption.value();
}

bool NoticesCopies() {
	return NoticesCopiesOption.value();
}

bool NoticesMentions() {
	return NoticesMentionsOption.value();
}

bool NoticesScripts() {
	return NoticesScriptsOption.value();
}

bool SilenceChats() {
	return SilenceChatsOption.value();
}

bool MuteFolders() {
	return MuteFoldersOption.value();
}

rpl::producer<> MuteFoldersChanges() {
	return MuteFoldersOption.changes();
}

bool VoiceQuality() {
	return VoiceQualityOption.value();
}

bool ConfirmStickers() {
	return ConfirmSendOption.value() && ConfirmStickersOption.value();
}

bool ConfirmGifs() {
	return ConfirmSendOption.value() && ConfirmGifsOption.value();
}

bool ConfirmVoice() {
	return ConfirmSendOption.value() && ConfirmVoiceOption.value();
}

bool PunctualScheduled() {
	return PunctualScheduledOption.value();
}

bool HdPhotos() {
	return HdPhotosOption.value();
}

bool PadPhotos() {
	return PadPhotosOption.value();
}

bool PhotoQuality() {
	return PhotoQualityOption.value();
}

bool ThinBrush() {
	return ThinBrushOption.value();
}

bool GifVideo() {
	return GifVideoOption.value();
}

QString SilentVideoAs() {
	return SilentVideoAsOption.value();
}

void SetSilentVideoAs(const QString &value) {
	SilentVideoAsOption.set(value);
}

rpl::producer<QString> SilentVideoAsValue() {
	return rpl::single(
		rpl::empty
	) | rpl::then(
		SilentVideoAsOption.changes()
	) | rpl::map([] {
		return SilentVideoAsOption.value();
	});
}

bool AudioVoice() {
	return AudioVoiceOption.value();
}

bool DownloadsPerChat() {
	return DownloadsPerChatOption.value() && !Platform::IsMobile();
}

QString DownloadsMaxAge() {
	return DownloadsMaxAgeOption.value();
}

void SetDownloadsMaxAge(const QString &value) {
	DownloadsMaxAgeOption.set(value);
}

rpl::producer<QString> DownloadsMaxAgeValue() {
	return rpl::single(
		rpl::empty
	) | rpl::then(
		DownloadsMaxAgeOption.changes()
	) | rpl::map([] {
		return DownloadsMaxAgeOption.value();
	});
}

QString DownloadsMaxSize() {
	return DownloadsMaxSizeOption.value();
}

void SetDownloadsMaxSize(const QString &value) {
	DownloadsMaxSizeOption.set(value);
}

rpl::producer<QString> DownloadsMaxSizeValue() {
	return rpl::single(
		rpl::empty
	) | rpl::then(
		DownloadsMaxSizeOption.changes()
	) | rpl::map([] {
		return DownloadsMaxSizeOption.value();
	});
}

rpl::producer<> PunctualScheduledChanges() {
	return PunctualScheduledOption.changes();
}

void SetChatBackgrounds(const QString &value) {
	ChatBackgroundsOption.set(value);
}

rpl::producer<QString> ChatBackgroundsValue() {
	return rpl::single(
		rpl::empty
	) | rpl::then(
		ChatBackgroundsOption.changes()
	) | rpl::map([] {
		return ChatBackgroundsOption.value();
	});
}

void SetUsernameAliases(const QString &value) {
	UsernameAliasesOption.set(value);
}

rpl::producer<QString> UsernameAliasesValue() {
	return rpl::single(
		rpl::empty
	) | rpl::then(
		UsernameAliasesOption.changes()
	) | rpl::map([] {
		return UsernameAliasesOption.value();
	});
}

bool BackgroundMenu() {
	return BackgroundMenuOption.value();
}

bool AliasMenu() {
	return AliasMenuOption.value();
}

bool PinnedBarMenu() {
	return PinnedBarMenuOption.value();
}

bool SelectMany() {
	return SelectManyOption.value();
}

bool QuickView() {
	return QuickViewOption.value();
}

bool SaveSelected() {
	return SaveSelectedOption.value();
}

QString SaveSelectedFolder() {
	return SaveSelectedFolderOption.value();
}

void SetSaveSelectedFolder(const QString &value) {
	SaveSelectedFolderOption.set(value);
}

bool NoPhoneInHeader() {
	return NoPhoneInHeaderOption.value();
}

rpl::producer<bool> NoPhoneInHeaderValue() {
	return rpl::single(
		rpl::empty
	) | rpl::then(
		NoPhoneInHeaderOption.changes()
	) | rpl::map([] {
		return NoPhoneInHeaderOption.value();
	});
}

bool NftPurchasePrice() {
	return NftPurchasePriceOption.value();
}

QString LinkRewrites() {
	return LinkRewritesOption.value();
}

void SetLinkRewrites(const QString &value) {
	LinkRewritesOption.set(value);
}

rpl::producer<QString> LinkRewritesValue() {
	return rpl::single(
		rpl::empty
	) | rpl::then(
		LinkRewritesOption.changes()
	) | rpl::map([] {
		return LinkRewritesOption.value();
	});
}

bool RewritePreviewOnly() {
	return RewritePreviewOnlyOption.value();
}

void SetLocalNames(const QString &value) {
	LocalNamesOption.set(value);
}

rpl::producer<QString> LocalNamesValue() {
	return rpl::single(
		rpl::empty
	) | rpl::then(
		LocalNamesOption.changes()
	) | rpl::map([] {
		return LocalNamesOption.value();
	});
}

bool LocalNameMenu() {
	return LocalNameMenuOption.value();
}

QString AppIcon() {
	return AppIconOption.value();
}

void SetAppIcon(const QString &value) {
	AppIconOption.set(value);
}

rpl::producer<QString> AppIconValue() {
	return rpl::single(
		rpl::empty
	) | rpl::then(
		AppIconOption.changes()
	) | rpl::map([] {
		return AppIconOption.value();
	});
}

QString TrayIcon() {
	return TrayIconOption.value();
}

void SetTrayIcon(const QString &value) {
	TrayIconOption.set(value);
}

rpl::producer<QString> TrayIconValue() {
	return rpl::single(
		rpl::empty
	) | rpl::then(
		TrayIconOption.changes()
	) | rpl::map([] {
		return TrayIconOption.value();
	});
}

QString TeleLanguage() {
	return LanguageOption.value();
}

void SetTeleLanguage(const QString &value) {
	LanguageOption.set(value);
}

rpl::producer<QString> TeleLanguageValue() {
	return rpl::single(
		rpl::empty
	) | rpl::then(
		LanguageOption.changes()
	) | rpl::map([] {
		return LanguageOption.value();
	});
}

bool LocalDrafts() {
	return LocalDraftsOption.value();
}

rpl::producer<bool> LocalDraftsValue() {
	return rpl::single(
		rpl::empty
	) | rpl::then(
		LocalDraftsOption.changes()
	) | rpl::map([] {
		return LocalDraftsOption.value();
	});
}

bool DraftsMenu() {
	return DraftsMenuOption.value();
}

bool LocalPins() {
	return LocalPinsOption.value();
}

rpl::producer<> LocalPinsChanges() {
	return LocalPinsOption.changes();
}

bool DockedAttachments() {
	return DockedAttachmentsOption.value();
}

rpl::producer<> DockedAttachmentsChanges() {
	return DockedAttachmentsOption.changes();
}

bool DockedGrid() {
	return DockedGridOption.value();
}

void SetDockedGrid(bool enabled) {
	DockedGridOption.set(enabled);
}

rpl::producer<> DockedGridChanges() {
	return DockedGridOption.changes();
}

bool ResizableField() {
	return ResizableFieldOption.value();
}

rpl::producer<bool> ResizableFieldValue() {
	return rpl::single(
		rpl::empty
	) | rpl::then(
		ResizableFieldOption.changes()
	) | rpl::map([] {
		return ResizableFieldOption.value();
	});
}

int FieldHeight() {
	return FieldHeightOption.value();
}

void SetFieldHeight(int height) {
	FieldHeightOption.set(height);
}

rpl::producer<> FieldHeightChanges() {
	return FieldHeightOption.changes();
}

bool LocalFolders() {
	return LocalFoldersOption.value();
}

rpl::producer<bool> LocalFoldersValue() {
	return rpl::single(
		rpl::empty
	) | rpl::then(
		LocalFoldersOption.changes()
	) | rpl::map([] {
		return LocalFoldersOption.value();
	});
}

bool UnsortedFolder() {
	return UnsortedFolderOption.value();
}

rpl::producer<bool> UnsortedFolderValue() {
	return rpl::single(
		rpl::empty
	) | rpl::then(
		UnsortedFolderOption.changes()
	) | rpl::map([] {
		return UnsortedFolderOption.value();
	});
}

bool CompactFolders() {
	return CompactFoldersOption.value();
}

rpl::producer<bool> CompactFoldersValue() {
	return rpl::single(
		rpl::empty
	) | rpl::then(
		CompactFoldersOption.changes()
	) | rpl::map([] {
		return CompactFoldersOption.value();
	});
}

bool SelectChats() {
	return SelectChatsOption.value();
}

rpl::producer<bool> SelectChatsValue() {
	return rpl::single(
		rpl::empty
	) | rpl::then(
		SelectChatsOption.changes()
	) | rpl::map([] {
		return SelectChatsOption.value();
	});
}

bool FullChatPreview() {
	return FullChatPreviewOption.value();
}

bool ListDates() {
	return ListDatesOption.value();
}

bool MessageBookmarks() {
	return BookmarksOption.value();
}

rpl::producer<> MessageBookmarksChanges() {
	return BookmarksOption.changes();
}

bool ReturnPoint() {
	return ReturnPointOption.value();
}

rpl::producer<> ReturnPointChanges() {
	return ReturnPointOption.changes();
}

bool NoSwipeReply() {
	return NoGesturesOption.value() && NoSwipeReplyOption.value();
}

bool NoSwipeBack() {
	return NoGesturesOption.value() && NoSwipeBackOption.value();
}

bool HideCounters() {
	return HideCountersOption.value();
}

bool HideFolderCounters() {
	return HideCountersOption.value() && HideFolderCountersOption.value();
}

bool HideAppCounter() {
	return HideCountersOption.value() && HideAppCounterOption.value();
}

bool CounterSkipArchive() {
	return HideCountersOption.value() && CounterSkipArchiveOption.value();
}

bool CounterAccounts() {
	return CounterAccountsOption.value();
}

bool BigExport() {
	return BigExportOption.value();
}

rpl::producer<> CountersChanges() {
	return rpl::merge(
		HideCountersOption.changes(),
		HideFolderCountersOption.changes(),
		HideAppCounterOption.changes(),
		CounterSkipArchiveOption.changes(),
		CounterAccountsOption.changes());
}

QString UncountedAccounts() {
	return UncountedAccountsOption.value();
}

void SetUncountedAccounts(const QString &value) {
	UncountedAccountsOption.set(value);
}

rpl::producer<> UncountedAccountsChanges() {
	return UncountedAccountsOption.changes();
}

bool ViewerLoop() {
	return ViewerLoopOption.value();
}

bool ScrollZoom() {
	return ScrollZoomOption.value();
}

bool ViewerMouseBack() {
	return ViewerMouseBackOption.value();
}

void SetViewerLoop(bool enabled) {
	ViewerLoopOption.set(enabled);
}

rpl::producer<bool> ViewerLoopValue() {
	return rpl::single(
		rpl::empty
	) | rpl::then(
		ViewerLoopOption.changes()
	) | rpl::map([] {
		return ViewerLoopOption.value();
	});
}

QString TranslateOutTo() {
	return TranslateOutToOption.value();
}

void SetTranslateOutTo(const QString &value) {
	TranslateOutToOption.set(value);
}

rpl::producer<bool> HidePhoneInProfileValue() {
	return rpl::single(
		rpl::empty
	) | rpl::then(
		HidePhoneInProfileOption.changes()
	) | rpl::map([] {
		return HidePhoneInProfileOption.value();
	});
}

bool StickerCaptionsShow() {
	return StickerCaptionsShowOption.value();
}

rpl::producer<> StickerCaptionsShowChanges() {
	return StickerCaptionsShowOption.changes();
}

bool StickerCaptionsSend() {
	return StickerCaptionsSendOption.value();
}

bool ChainMentions() {
	return ChainMentionsOption.value();
}

QString LocalPasswordHash() {
	return LocalPasswordOption.value();
}

void SetLocalPasswordHash(const QString &value) {
	LocalPasswordOption.set(value);
}

rpl::producer<> LocalPasswordHashChanges() {
	return LocalPasswordOption.changes();
}

bool InvisibleNames() {
	return InvisibleNamesOption.value();
}

rpl::producer<bool> InvisibleNamesValue() {
	return rpl::single(
		rpl::empty
	) | rpl::then(
		InvisibleNamesOption.changes()
	) | rpl::map([] {
		return InvisibleNamesOption.value();
	});
}

QString InvisibleNamesFallback() {
	return InvisibleNamesFallbackOption.value();
}

void SetInvisibleNamesFallback(const QString &value) {
	InvisibleNamesFallbackOption.set(value);
}

rpl::producer<QString> InvisibleNamesFallbackValue() {
	return rpl::single(
		rpl::empty
	) | rpl::then(
		InvisibleNamesFallbackOption.changes()
	) | rpl::map([] {
		return InvisibleNamesFallbackOption.value();
	});
}

QString InvisibleNamesPhrase() {
	return InvisibleNamesPhraseOption.value();
}

void SetInvisibleNamesPhrase(const QString &value) {
	InvisibleNamesPhraseOption.set(value);
}

rpl::producer<QString> InvisibleNamesPhraseValue() {
	return rpl::single(
		rpl::empty
	) | rpl::then(
		InvisibleNamesPhraseOption.changes()
	) | rpl::map([] {
		return InvisibleNamesPhraseOption.value();
	});
}

bool ShowHiddenChars() {
	return ShowHiddenCharsOption.value();
}

rpl::producer<bool> ShowHiddenCharsValue() {
	return rpl::single(
		rpl::empty
	) | rpl::then(
		ShowHiddenCharsOption.changes()
	) | rpl::map([] {
		return ShowHiddenCharsOption.value();
	});
}

bool ForwardOneByOne() {
	return ForwardOneByOneOption.value();
}

bool ProfilePhotoBackground() {
	return ProfilePhotoBgOption.value();
}

rpl::producer<> ProfilePhotoBackgroundChanges() {
	return ProfilePhotoBgOption.changes();
}

bool ProfilePhotoBgWhole() {
	return ProfilePhotoBgWholeOption.value();
}

rpl::producer<> ProfilePhotoBgWholeChanges() {
	return ProfilePhotoBgWholeOption.changes();
}

bool RemoveMyMessages() {
	return RemoveMyMessagesOption.value();
}

} // namespace Tele
