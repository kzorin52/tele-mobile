#include "tele/scripting/tele_script_icons.h"

#ifndef Q_OS_IOS
#include "tele/scripting/tele_script_instance.h"
#include "tele/scripting/tele_script_native.h"
#endif // !Q_OS_IOS
#include "styles/style_menu_icons.h"

#include <QtCore/QBuffer>
#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtGui/QImageReader>

namespace Tele::Scripting {
namespace {

constexpr auto kMaxIconBytes = 1024 * 1024;
constexpr auto kMaxIconPixels = int64(4096) * 4096;
constexpr auto kIconSide = 128;

[[nodiscard]] const base::flat_map<QString, const style::icon*> &BuiltinIcons() {
	static const auto map = base::flat_map<QString, const style::icon*>{
		{ u"reactions"_q, &st::menuIconReactions },
		{ u"reply"_q, &st::menuIconReply },
		{ u"viewReplies"_q, &st::menuIconViewReplies },
		{ u"edit"_q, &st::menuIconEdit },
		{ u"draw"_q, &st::menuIconDraw },
		{ u"pin"_q, &st::menuIconPin },
		{ u"unpin"_q, &st::menuIconUnpin },
		{ u"copy"_q, &st::menuIconCopy },
		{ u"forward"_q, &st::menuIconForward },
		{ u"delete"_q, &st::menuIconDelete },
		{ u"select"_q, &st::menuIconSelect },
		{ u"saveImage"_q, &st::menuIconSaveImage },
		{ u"stickers"_q, &st::menuIconStickers },
		{ u"emoji"_q, &st::menuIconEmoji },
		{ u"cancel"_q, &st::menuIconCancel },
		{ u"showInChat"_q, &st::menuIconShowInChat },
		{ u"stealth"_q, &st::menuIconStealth },
		{ u"stealthLocked"_q, &st::menuIconStealthLocked },
		{ u"gif"_q, &st::menuIconGif },
		{ u"showInFolder"_q, &st::menuIconShowInFolder },
		{ u"download"_q, &st::menuIconDownload },
		{ u"link"_q, &st::menuIconLink },
		{ u"block"_q, &st::menuIconBlock },
		{ u"unblock"_q, &st::menuIconUnblock },
		{ u"restartBot"_q, &st::menuIconRestartBot },
		{ u"report"_q, &st::menuIconReport },
		{ u"fave"_q, &st::menuIconFave },
		{ u"unfave"_q, &st::menuIconUnfave },
		{ u"profile"_q, &st::menuIconProfile },
		{ u"info"_q, &st::menuIconInfo },
		{ u"invite"_q, &st::menuIconInvite },
		{ u"promote"_q, &st::menuIconPromote },
		{ u"admin"_q, &st::menuIconAdmin },
		{ u"remove"_q, &st::menuIconRemove },
		{ u"retractVote"_q, &st::menuIconRetractVote },
		{ u"permissions"_q, &st::menuIconPermissions },
		{ u"2SV"_q, &st::menuIcon2SV },
		{ u"share"_q, &st::menuIconShare },
		{ u"sharing"_q, &st::menuIconSharing },
		{ u"archive"_q, &st::menuIconArchive },
		{ u"unarchive"_q, &st::menuIconUnarchive },
		{ u"markRead"_q, &st::menuIconMarkRead },
		{ u"markUnread"_q, &st::menuIconMarkUnread },
		{ u"changeColors"_q, &st::menuIconChangeColors },
		{ u"export"_q, &st::menuIconExport },
		{ u"clear"_q, &st::menuIconClear },
		{ u"manage"_q, &st::menuIconManage },
		{ u"discussion"_q, &st::menuIconDiscussion },
		{ u"stats"_q, &st::menuIconStats },
		{ u"boosts"_q, &st::menuIconBoosts },
		{ u"earn"_q, &st::menuIconEarn },
		{ u"cancelFee"_q, &st::menuIconCancelFee },
		{ u"createPoll"_q, &st::menuIconCreatePoll },
		{ u"createTodoList"_q, &st::menuIconCreateTodoList },
		{ u"article"_q, &st::menuIconArticle },
		{ u"qrCode"_q, &st::menuIconQrCode },
		{ u"expand"_q, &st::menuIconExpand },
		{ u"collapse"_q, &st::menuIconCollapse },
		{ u"zoomIn"_q, &st::menuIconZoomIn },
		{ u"zoomOut"_q, &st::menuIconZoomOut },
		{ u"toMainMenu"_q, &st::menuIconToMainMenu },
		{ u"fromMainMenu"_q, &st::menuIconFromMainMenu },
		{ u"addAccount"_q, &st::menuIconAddAccount },
		{ u"mute"_q, &st::menuIconMute },
		{ u"unmute"_q, &st::menuIconUnmute },
		{ u"schedule"_q, &st::menuIconSchedule },
		{ u"reschedule"_q, &st::menuIconReschedule },
		{ u"send"_q, &st::menuIconSend },
		{ u"whenOnline"_q, &st::menuIconWhenOnline },
		{ u"palette"_q, &st::menuIconPalette },
		{ u"importTheme"_q, &st::menuIconImportTheme },
		{ u"exportTheme"_q, &st::menuIconExportTheme },
		{ u"restore"_q, &st::menuIconRestore },
		{ u"settings"_q, &st::menuIconSettings },
		{ u"copyright"_q, &st::menuIconCopyright },
		{ u"drugs"_q, &st::menuIconDrugs },
		{ u"fake"_q, &st::menuIconFake },
		{ u"personal"_q, &st::menuIconPersonal },
		{ u"porn"_q, &st::menuIconPorn },
		{ u"violence"_q, &st::menuIconViolence },
		{ u"muteFor"_q, &st::menuIconMuteFor },
		{ u"silent"_q, &st::menuIconSilent },
		{ u"customize"_q, &st::menuIconCustomize },
		{ u"soundOn"_q, &st::menuIconSoundOn },
		{ u"soundOff"_q, &st::menuIconSoundOff },
		{ u"soundSelect"_q, &st::menuIconSoundSelect },
		{ u"soundAdd"_q, &st::menuIconSoundAdd },
		{ u"file"_q, &st::menuIconFile },
		{ u"photo"_q, &st::menuIconPhoto },
		{ u"addToFolder"_q, &st::menuIconAddToFolder },
		{ u"leave"_q, &st::menuIconLeave },
		{ u"giftPremium"_q, &st::menuIconGiftPremium },
		{ u"search"_q, &st::menuIconSearch },
		{ u"startStream"_q, &st::menuIconStartStream },
		{ u"startStreamWith"_q, &st::menuIconStartStreamWith },
		{ u"videoChat"_q, &st::menuIconVideoChat },
		{ u"translate"_q, &st::menuIconTranslate },
		{ u"reportAntiSpam"_q, &st::menuIconReportAntiSpam },
		{ u"spoiler"_q, &st::menuIconSpoiler },
		{ u"qualityHigh"_q, &st::menuIconQualityHigh },
		{ u"photoSet"_q, &st::menuIconPhotoSet },
		{ u"photoSuggest"_q, &st::menuIconPhotoSuggest },
		{ u"newWindow"_q, &st::menuIconNewWindow },
		{ u"chatBubble"_q, &st::menuIconChatBubble },
		{ u"phone"_q, &st::menuIconPhone },
		{ u"channel"_q, &st::menuIconChannel },
		{ u"storiesSavedSection"_q, &st::menuIconStoriesSavedSection },
		{ u"storyPost"_q, &st::menuIconStoryPost },
		{ u"storiesArchived"_q, &st::menuIconStoriesArchived },
		{ u"storiesPosted"_q, &st::menuIconStoriesPosted },
		{ u"storiesArchiveSection"_q, &st::menuIconStoriesArchiveSection },
		{ u"storiesSave"_q, &st::menuIconStoriesSave },
		{ u"storiesArchive"_q, &st::menuIconStoriesArchive },
		{ u"archiveOpen"_q, &st::menuIconArchiveOpen },
		{ u"groups"_q, &st::menuIconGroups },
		{ u"savedMessages"_q, &st::menuIconSavedMessages },
		{ u"nightMode"_q, &st::menuIconNightMode },
		{ u"notifications"_q, &st::menuIconNotifications },
		{ u"lock"_q, &st::menuIconLock },
		{ u"powerUsage"_q, &st::menuIconPowerUsage },
		{ u"faq"_q, &st::menuIconFaq },
		{ u"emojiObjects"_q, &st::menuIconEmojiObjects },
		{ u"username"_q, &st::menuIconUsername },
		{ u"devices"_q, &st::menuIconDevices },
		{ u"network"_q, &st::menuIconNetwork },
		{ u"storage"_q, &st::menuIconStorage },
		{ u"experimental"_q, &st::menuIconExperimental },
		{ u"callsReceive"_q, &st::menuIconCallsReceive },
		{ u"dockBounce"_q, &st::menuIconDockBounce },
		{ u"recoveryEmail"_q, &st::menuIconRecoveryEmail },
		{ u"timer"_q, &st::menuIconTimer },
		{ u"topics"_q, &st::menuIconTopics },
		{ u"groupReactions"_q, &st::menuIconGroupReactions },
		{ u"links"_q, &st::menuIconLinks },
		{ u"groupLog"_q, &st::menuIconGroupLog },
		{ u"signed"_q, &st::menuIconSigned },
		{ u"antispam"_q, &st::menuIconAntispam },
		{ u"chatDiscuss"_q, &st::menuIconChatDiscuss },
		{ u"chats"_q, &st::menuIconChats },
		{ u"chatsAdd"_q, &st::menuIconChatsAdd },
		{ u"news"_q, &st::menuIconNews },
		{ u"bot"_q, &st::menuIconBot },
		{ u"botCommands"_q, &st::menuIconBotCommands },
		{ u"premium"_q, &st::menuIconPremium },
		{ u"shop"_q, &st::menuIconShop },
		{ u"ipAddress"_q, &st::menuIconIpAddress },
		{ u"address"_q, &st::menuIconAddress },
		{ u"showAll"_q, &st::menuIconShowAll },
		{ u"replace"_q, &st::menuIconReplace },
		{ u"above"_q, &st::menuIconAbove },
		{ u"below"_q, &st::menuIconBelow },
		{ u"enlarge"_q, &st::menuIconEnlarge },
		{ u"shrink"_q, &st::menuIconShrink },
		{ u"userShow"_q, &st::menuIconUserShow },
		{ u"userHide"_q, &st::menuIconUserHide },
		{ u"userHideDisabled"_q, &st::menuIconUserHideDisabled },
		{ u"captionShow"_q, &st::menuIconCaptionShow },
		{ u"captionHide"_q, &st::menuIconCaptionHide },
		{ u"asTopics"_q, &st::menuIconAsTopics },
		{ u"asMessages"_q, &st::menuIconAsMessages },
		{ u"tagFilter"_q, &st::menuIconTagFilter },
		{ u"tagRename"_q, &st::menuIconTagRename },
		{ u"tagRemove"_q, &st::menuIconTagRemove },
		{ u"tagSell"_q, &st::menuIconTagSell },
		{ u"groupsHide"_q, &st::menuIconGroupsHide },
		{ u"font"_q, &st::menuIconFont },
		{ u"factcheck"_q, &st::menuIconFactcheck },
		{ u"winHello"_q, &st::menuIconWinHello },
		{ u"touchID"_q, &st::menuIconTouchID },
		{ u"appleWatch"_q, &st::menuIconAppleWatch },
		{ u"starRefShare"_q, &st::menuIconStarRefShare },
		{ u"starRefLink"_q, &st::menuIconStarRefLink },
		{ u"transparent"_q, &st::menuIconTransparent },
		{ u"like"_q, &st::menuIconLike },
		{ u"dislike"_q, &st::menuIconDislike },
		{ u"tradable"_q, &st::menuIconTradable },
		{ u"unique"_q, &st::menuIconUnique },
		{ u"uniqueProfile"_q, &st::menuIconUniqueProfile },
		{ u"nftWear"_q, &st::menuIconNftWear },
		{ u"nftTakeOff"_q, &st::menuIconNftTakeOff },
		{ u"shortcut"_q, &st::menuIconShortcut },
		{ u"keysLegend"_q, &st::menuIconKeysLegend },
		{ u"hourglass"_q, &st::menuIconHourglass },
		{ u"payment"_q, &st::menuIconPayment },
		{ u"orderPrice"_q, &st::menuIconOrderPrice },
		{ u"orderDate"_q, &st::menuIconOrderDate },
		{ u"orderNumber"_q, &st::menuIconOrderNumber },
		{ u"add"_q, &st::menuIconAdd },
		{ u"stickerCreateActive"_q, &st::menuIconStickerCreateActive },
		{ u"stickerCreate"_q, &st::menuIconStickerCreate },
		{ u"stickerAdd"_q, &st::menuIconStickerAdd },
		{ u"ratingGifts"_q, &st::menuIconRatingGifts },
		{ u"ratingUsers"_q, &st::menuIconRatingUsers },
		{ u"ratingRefund"_q, &st::menuIconRatingRefund },
		{ u"auctionDrop"_q, &st::menuIconAuctionDrop },
		{ u"starsRefund"_q, &st::menuIconStarsRefund },
		{ u"starsCarryover"_q, &st::menuIconStarsCarryover },
		{ u"ton"_q, &st::menuIconTon },
		{ u"reorder"_q, &st::menuIconReorder },
		{ u"craftTraits"_q, &st::menuIconCraftTraits },
		{ u"craftChance"_q, &st::menuIconCraftChance },
		{ u"craft"_q, &st::menuIconCraft },
		{ u"tagAdd"_q, &st::menuIconTagAdd },
		{ u"tagEdit"_q, &st::menuIconTagEdit },
		{ u"downloadOff"_q, &st::menuIconDownloadOff },
		{ u"shareOff"_q, &st::menuIconShareOff },
		{ u"shareOn"_q, &st::menuIconShareOn },
		{ u"community"_q, &st::menuIconCommunity },
		{ u"pendingRequests"_q, &st::menuIconPendingRequests },
		{ u"removedUsers"_q, &st::menuIconRemovedUsers },
		{ u"welcomeMessage"_q, &st::menuIconWelcomeMessage },
		{ u"star"_q, &st::menuIconStar },
		{ u"grams"_q, &st::menuIconGrams },
		{ u"fragment"_q, &st::menuIconFragment },
		{ u"tTL"_q, &st::menuIconTTL },
		{ u"muteForAny"_q, &st::menuIconMuteForAny },
		{ u"deleteAttention"_q, &st::menuIconDeleteAttention },
		{ u"leaveAttention"_q, &st::menuIconLeaveAttention },
		{ u"communityRemoveAttention"_q, &st::menuIconCommunityRemoveAttention },
		{ u"chatsRemoveAttention"_q, &st::menuIconChatsRemoveAttention },
		{ u"newsRemoveAttention"_q, &st::menuIconNewsRemoveAttention },
		{ u"disableAttention"_q, &st::menuIconDisableAttention },
		{ u"reportAttention"_q, &st::menuIconReportAttention },
		{ u"restoreAttention"_q, &st::menuIconRestoreAttention },
		{ u"tagRemoveAttention"_q, &st::menuIconTagRemoveAttention },
		{ u"cancelAttention"_q, &st::menuIconCancelAttention },
		{ u"blockAttention"_q, &st::menuIconBlockAttention },
		{ u"removeAttention"_q, &st::menuIconRemoveAttention },
		{ u"blockSettings"_q, &st::menuIconBlockSettings },
		{ u"inviteSettings"_q, &st::menuIconInviteSettings },
		{ u"changeOrder"_q, &st::menuIconChangeOrder },
	};
	return map;
}

[[nodiscard]] const base::flat_map<QString, const style::icon*> &IconAliases() {
	static const auto map = base::flat_map<QString, const style::icon*>{
		{ u"tableSubmenuDelete"_q, &st::menuIconTableSubmenuDelete },
		{ u"systemPwd"_q, &st::menuIconSystemPwd },
		{ u"makeBig"_q, &st::menuIconEnlarge },
		{ u"makeSmall"_q, &st::menuIconShrink },
	};
	return map;
}

[[nodiscard]] const style::icon *BuiltinIcon(const QString &name) {
	for (const auto map : { &BuiltinIcons(), &IconAliases() }) {
		const auto i = map->find(name);
		if (i != end(*map)) {
			return i->second;
		}
	}
	return nullptr;
}

#ifndef Q_OS_IOS
[[nodiscard]] bool LooksLikeSvg(const QByteArray &bytes) {
	const auto trimmed = bytes.trimmed();
	return trimmed.startsWith('<');
}

[[nodiscard]] std::shared_ptr<const MenuIcon> IconFromBytes(
		const QByteArray &bytes) {
	if (LooksLikeSvg(bytes)) {
		return MakeSvgMenuIcon(bytes);
	}
	auto copy = bytes;
	auto buffer = QBuffer(&copy);
	if (!buffer.open(QIODevice::ReadOnly)) {
		return nullptr;
	}
	auto reader = QImageReader(&buffer);
	reader.setAutoTransform(true);
	const auto size = reader.size();
	if (!size.isValid()
		|| size.isEmpty()
		|| int64(size.width()) * size.height() > kMaxIconPixels) {
		return nullptr;
	} else if (std::max(size.width(), size.height()) > kIconSide) {
		reader.setScaledSize(
			size.scaled(kIconSide, kIconSide, Qt::KeepAspectRatio));
	}
	return MakeImageMenuIcon(reader.read());
}

[[nodiscard]] bool IsImagePath(const QString &text) {
	const auto lower = text.toLower();
	return lower.endsWith(u".svg"_q)
		|| lower.endsWith(u".png"_q)
		|| lower.endsWith(u".jpg"_q)
		|| lower.endsWith(u".jpeg"_q)
		|| lower.endsWith(u".webp"_q);
}

[[nodiscard]] QString Preview(const QString &text) {
	return (text.size() > 32) ? (text.left(32) + QChar(0x2026)) : text;
}
#endif // !Q_OS_IOS

} // namespace

std::shared_ptr<const MenuIcon> ScriptIcon::painter() const {
	return custom
		? custom
		: builtin
		? MakeStyleMenuIcon(builtin)
		: nullptr;
}

#ifndef Q_OS_IOS
std::optional<ScriptIcon> ReadScriptIcon(
		JSContext *ctx,
		JSValueConst value,
		not_null<Instance*> instance,
		const char *api) {
	const auto fail = [&](const QString &text) -> std::optional<ScriptIcon> {
		JS_ThrowTypeError(
			ctx,
			"%s: %s",
			api,
			text.toUtf8().constData());
		return std::nullopt;
	};
	if (JS_IsUndefined(value) || JS_IsNull(value)) {
		return ScriptIcon();
	} else if (JS_IsBigInt(value)) {
		if (instance->app()) {
			return fail(u"app scripts can't use custom emoji icons"_q);
		}
		auto id = std::int64_t();
		if (JS_ToBigInt64(ctx, &id, value) < 0 || id <= 0) {
			JS_FreeValue(ctx, JS_GetException(ctx));
			return fail(u"icon must be a custom emoji document id"_q);
		}
		return ScriptIcon{
			.custom = MakeCustomEmojiMenuIcon(
				ScriptSession(instance),
				uint64(id)),
		};
	} else if (JS_IsString(value)) {
		const auto text = FromStd(ToStd(ctx, value)).trimmed();
		if (text.isEmpty()) {
			return fail(u"icon can't be empty"_q);
		} else if (const auto builtin = BuiltinIcon(text)) {
			return ScriptIcon{ .builtin = builtin };
		} else if (text.startsWith(u"<svg"_q, Qt::CaseInsensitive)
			|| text.startsWith(u"<?xml"_q, Qt::CaseInsensitive)) {
			if (const auto icon = MakeSvgMenuIcon(text.toUtf8())) {
				return ScriptIcon{ .custom = icon };
			}
			return fail(u"the icon isn't a valid SVG"_q);
		} else if (IsImagePath(text)) {
			const auto path = QDir(instance->file().root).absoluteFilePath(
				text);
			auto file = QFile(path);
			if (!file.open(QIODevice::ReadOnly)) {
				return fail(u"can't read the icon file "_q + path);
			} else if (file.size() > kMaxIconBytes) {
				return fail(u"the icon file is over 1 MB"_q);
			}
			if (const auto icon = IconFromBytes(file.readAll())) {
				return ScriptIcon{ .custom = icon };
			}
			return fail(u"the icon file isn't a valid SVG, PNG, JPEG "
				"or WebP image"_q);
		} else if (const auto icon = MakeEmojiMenuIcon(text)) {
			return ScriptIcon{ .custom = icon };
		}
		if (const auto engine = EngineOf(ctx)) {
			engine->log(
				LogLevel::Warning,
				QString::fromUtf8(api)
					+ u": icon '"_q
					+ Preview(text)
					+ u"' isn't a tele icon name, one emoji, an <svg> or an "
					"image file, showing the experimental icon"_q);
		}
		return ScriptIcon{ .builtin = &st::menuIconExperimental };
	} else if (const auto bytes = BytesFrom(ctx, value)) {
		if (bytes->size() > kMaxIconBytes) {
			return fail(u"the icon is over 1 MB"_q);
		} else if (const auto icon = IconFromBytes(*bytes)) {
			return ScriptIcon{ .custom = icon };
		}
		return fail(u"the icon bytes aren't a valid SVG, PNG, JPEG or WebP "
			"image"_q);
	}
	return fail(u"icon must be a string, a bigint or a Uint8Array"_q);
}
#endif // !Q_OS_IOS

const style::icon *MenuIconByName(const QString &name) {
	return BuiltinIcon(name);
}

std::vector<QString> MenuIconNames() {
	return BuiltinIcons() | ranges::views::keys | ranges::to_vector;
}

std::string MenuIconTypings() {
	return R"ts(
declare module 'tele' {
  export type MenuIconName =
    | 'reactions'
    | 'reply'
    | 'viewReplies'
    | 'edit'
    | 'draw'
    | 'pin'
    | 'unpin'
    | 'copy'
    | 'forward'
    | 'delete'
    | 'select'
    | 'saveImage'
    | 'stickers'
    | 'emoji'
    | 'cancel'
    | 'showInChat'
    | 'stealth'
    | 'stealthLocked'
    | 'gif'
    | 'showInFolder'
    | 'download'
    | 'link'
    | 'block'
    | 'unblock'
    | 'restartBot'
    | 'report'
    | 'fave'
    | 'unfave'
    | 'profile'
    | 'info'
    | 'invite'
    | 'promote'
    | 'admin'
    | 'remove'
    | 'retractVote'
    | 'permissions'
    | '2SV'
    | 'share'
    | 'sharing'
    | 'archive'
    | 'unarchive'
    | 'markRead'
    | 'markUnread'
    | 'changeColors'
    | 'export'
    | 'clear'
    | 'manage'
    | 'discussion'
    | 'stats'
    | 'boosts'
    | 'earn'
    | 'cancelFee'
    | 'createPoll'
    | 'createTodoList'
    | 'article'
    | 'qrCode'
    | 'expand'
    | 'collapse'
    | 'zoomIn'
    | 'zoomOut'
    | 'toMainMenu'
    | 'fromMainMenu'
    | 'addAccount'
    | 'mute'
    | 'unmute'
    | 'schedule'
    | 'reschedule'
    | 'send'
    | 'whenOnline'
    | 'palette'
    | 'importTheme'
    | 'exportTheme'
    | 'restore'
    | 'settings'
    | 'copyright'
    | 'drugs'
    | 'fake'
    | 'personal'
    | 'porn'
    | 'violence'
    | 'muteFor'
    | 'silent'
    | 'customize'
    | 'soundOn'
    | 'soundOff'
    | 'soundSelect'
    | 'soundAdd'
    | 'file'
    | 'photo'
    | 'addToFolder'
    | 'leave'
    | 'giftPremium'
    | 'search'
    | 'startStream'
    | 'startStreamWith'
    | 'videoChat'
    | 'translate'
    | 'reportAntiSpam'
    | 'spoiler'
    | 'qualityHigh'
    | 'photoSet'
    | 'photoSuggest'
    | 'newWindow'
    | 'chatBubble'
    | 'phone'
    | 'channel'
    | 'storiesSavedSection'
    | 'storyPost'
    | 'storiesArchived'
    | 'storiesPosted'
    | 'storiesArchiveSection'
    | 'storiesSave'
    | 'storiesArchive'
    | 'archiveOpen'
    | 'groups'
    | 'savedMessages'
    | 'nightMode'
    | 'notifications'
    | 'lock'
    | 'powerUsage'
    | 'faq'
    | 'emojiObjects'
    | 'username'
    | 'devices'
    | 'network'
    | 'storage'
    | 'experimental'
    | 'callsReceive'
    | 'dockBounce'
    | 'recoveryEmail'
    | 'timer'
    | 'topics'
    | 'groupReactions'
    | 'links'
    | 'groupLog'
    | 'signed'
    | 'antispam'
    | 'chatDiscuss'
    | 'chats'
    | 'chatsAdd'
    | 'news'
    | 'bot'
    | 'botCommands'
    | 'premium'
    | 'shop'
    | 'ipAddress'
    | 'address'
    | 'showAll'
    | 'replace'
    | 'above'
    | 'below'
    | 'enlarge'
    | 'shrink'
    | 'userShow'
    | 'userHide'
    | 'userHideDisabled'
    | 'captionShow'
    | 'captionHide'
    | 'asTopics'
    | 'asMessages'
    | 'tagFilter'
    | 'tagRename'
    | 'tagRemove'
    | 'tagSell'
    | 'groupsHide'
    | 'font'
    | 'factcheck'
    | 'winHello'
    | 'touchID'
    | 'appleWatch'
    | 'starRefShare'
    | 'starRefLink'
    | 'transparent'
    | 'like'
    | 'dislike'
    | 'tradable'
    | 'unique'
    | 'uniqueProfile'
    | 'nftWear'
    | 'nftTakeOff'
    | 'shortcut'
    | 'keysLegend'
    | 'hourglass'
    | 'payment'
    | 'orderPrice'
    | 'orderDate'
    | 'orderNumber'
    | 'add'
    | 'stickerCreateActive'
    | 'stickerCreate'
    | 'stickerAdd'
    | 'ratingGifts'
    | 'ratingUsers'
    | 'ratingRefund'
    | 'auctionDrop'
    | 'starsRefund'
    | 'starsCarryover'
    | 'ton'
    | 'reorder'
    | 'craftTraits'
    | 'craftChance'
    | 'craft'
    | 'tagAdd'
    | 'tagEdit'
    | 'downloadOff'
    | 'shareOff'
    | 'shareOn'
    | 'community'
    | 'pendingRequests'
    | 'removedUsers'
    | 'welcomeMessage'
    | 'star'
    | 'grams'
    | 'fragment'
    | 'tTL'
    | 'muteForAny'
    | 'deleteAttention'
    | 'leaveAttention'
    | 'communityRemoveAttention'
    | 'chatsRemoveAttention'
    | 'newsRemoveAttention'
    | 'disableAttention'
    | 'reportAttention'
    | 'restoreAttention'
    | 'tagRemoveAttention'
    | 'cancelAttention'
    | 'blockAttention'
    | 'removeAttention'
    | 'blockSettings'
    | 'inviteSettings'
    | 'changeOrder'
    | 'tableSubmenuDelete'
    | 'systemPwd'
    | 'makeBig'
    | 'makeSmall'

  export type MenuIcon = MenuIconName | (string & {}) | bigint | Uint8Array
}
)ts";
}

} // namespace Tele::Scripting
