#include "tele/tele_settings_io.h"

#include "base/options.h"
#include "chat_helpers/spellchecker_locale_ids.h"
#include "core/application.h"
#include "core/core_settings.h"
#include "core/version.h"
#include "info/profile/info_profile_actions.h"
#include "tele/tele_app_icons.h"
#include "tele/tele_app_links.h"
#include "tele/tele_badges.h"
#include "tele/tele_build.h"
#include "tele/tele_chat_backgrounds.h"
#include "tele/tele_ghost.h"
#include "tele/tele_hidden_words.h"
#include "tele/tele_ignored.h"
#include "tele/tele_invisible.h"
#include "tele/tele_link_rewrites.h"
#include "tele/tele_local_drafts.h"
#include "tele/tele_local_names.h"
#include "tele/tele_lowercase.h"
#include "tele/tele_menu_layout.h"
#include "tele/tele_merge_messages.h"
#include "tele/tele_options.h"
#include "tele/tele_sticker_zip.h"
#include "tele/tele_reaction_order.h"
#include "tele/tele_title_template.h"
#include "tele/tele_translations.h"
#include "tele/tele_username_aliases.h"
#include "tele/tele_volumes.h"
#include "ui/gl/gl_detection.h"

#include <QtCore/QJsonArray>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>

namespace Tele {
namespace {

constexpr auto kFormat = "tele-settings";
constexpr auto kVersion = 1;
constexpr auto kMaxSize = 64 * 1024 * 1024;

enum class Kind : uchar {
	Toggle,
	Choice,
	Integer,
	Title,
	WindowTitle,
	FileName,
	MenuLayouts,
	LinkRewrites,
	ServerUrl,
	AppLinks,
	AppIcon,
	TrayIcon,
	List,
	Lines,
	Backgrounds,
	Plain,
	Internal,
};

struct Spec {
	const char *id = nullptr;
	SettingsGroup group = SettingsGroup::Settings;
	Kind kind = Kind::Toggle;
	QStringList choices;
	QString (*normalize)(const QString &value) = nullptr;
	QString (*get)() = nullptr;
	void (*set)(const QString &value) = nullptr;
	int minimum = 0;
	int maximum = 0;
};

[[nodiscard]] Spec Toggle(const char *id) {
	return { .id = id };
}

[[nodiscard]] Spec Text(const char *id, Kind kind) {
	return { .id = id, .kind = kind };
}

[[nodiscard]] Spec Choice(const char *id, QStringList choices) {
	return { .id = id, .kind = Kind::Choice, .choices = std::move(choices) };
}

[[nodiscard]] Spec Integer(const char *id, int minimum, int maximum) {
	return {
		.id = id,
		.kind = Kind::Integer,
		.minimum = minimum,
		.maximum = maximum,
	};
}

[[nodiscard]] Spec People(
		const char *id,
		Kind kind,
		QString (*normalize)(const QString &value) = nullptr) {
	return {
		.id = id,
		.group = SettingsGroup::People,
		.kind = kind,
		.normalize = normalize,
	};
}

[[nodiscard]] Spec Device(const char *id, Kind kind) {
	return { .id = id, .group = SettingsGroup::Device, .kind = kind };
}

[[nodiscard]] Spec Internal(const char *id) {
	return { .id = id, .kind = Kind::Internal };
}

[[nodiscard]] const std::vector<Spec> &Specs() {
	static const auto result = std::vector<Spec>{
		Toggle(kOptionHideStories),
		Toggle(kOptionInvisibleStories),
		Toggle(kOptionNoReadMetrics),
		Toggle(kOptionHideBotPreviews),
		Toggle(kOptionGhost),
		Toggle(kOptionGhostInMenu),
		Toggle(kOptionGhostRead),
		Toggle(kOptionGhostReadOnReply),
		Toggle(kOptionGhostTyping),
		Toggle(kOptionGhostOnline),
		Toggle(kOptionGhostSchedule),
		Toggle(kOptionGhostSchedulePending),
		Toggle(kOptionGhostStories),
		Toggle(kOptionButtonPayloads),
		Toggle(kOptionCopyButtonData),
		Toggle(kOptionInlineAsText),
		Toggle(kOptionStartParam),
		Toggle(kOptionHideBotEdited),
		Toggle(kOptionTrustedAppLinks),
		Toggle(kOptionWebAppsNoFullscreen),
		Toggle(kOptionAutoUpdate),
		Toggle(kOptionClassicUpdateButton),
		Toggle(kOptionShowChangelog),
		Toggle(kOptionGroupQuickReplies),
		Toggle(kOptionQuickRepliesByName),
		Toggle(kOptionRegexSearch),
		Toggle(kOptionSearchTypes),
		Toggle(kOptionPlainSearchCalendar),
		Toggle(kOptionCalendarFirstMessage),
		Toggle(kOptionReturnAfterJumps),
		Toggle(kOptionMutualContactMark),
		Toggle(kOptionTranslitGlobalSearch),
		Toggle(kOptionBubbleBadges),
		Toggle(kOptionOnlineInBigGroups),
		Toggle(kOptionLowercase),
		Toggle(kOptionScaleOnePercent),
		Toggle(kOptionSmallWindow),
		Toggle(kOptionRoundedWindowCorners),
		Choice(
			kOptionAvatarShape,
			{ QString(), u"rounded"_q, u"square"_q }),
		Toggle(kOptionFontFix),
		Toggle(kOptionClassicOpenSans),
		Toggle(kOptionForceWallet),
		Toggle(kOptionWalletRotate),
		Toggle(kOptionWalletKeepOld),
		Toggle(kOptionWalletPrivateKeys),
		Toggle(kOptionWalletCopyWords),
		Toggle(kOptionSecretChats),
		Toggle(kOptionHideSponsored),
		Toggle(kOptionHideProxySponsor),
		Toggle(kOptionNoLinkWarning),
		Toggle(kOptionCleanOpenedLinks),
		Toggle(kOptionCleanSentLinks),
		Toggle(kOptionRemoveInvisibleCopyLinks),
		Toggle(kOptionRewritePreviewOnly),
		Toggle(kOptionHideAllChats),
		Toggle(kOptionHideCommunities),
		Toggle(kOptionHideGiftOffers),
		Toggle(kOptionHideSimilar),
		Toggle(kOptionHideSimilarJoin),
		Toggle(kOptionHideSimilarProfile),
		Toggle(kOptionJumpToFirst),
		Toggle(kOptionStaticUserpicsList),
		Toggle(kOptionHideListPreviews),
		Toggle(kOptionChatListNoReorderAnimation),
		Toggle(kOptionReduceMotion),
		Toggle(kOptionSnow),
		Toggle(kOptionSettingsLinkPreviews),
		Spec{
			.id = kOptionRichMessageLength,
			.kind = Kind::Plain,
			.normalize = NormalizeRichMessageLength,
		},
		Choice(kOptionRichShowMore, { QString(), u"chat"_q }),
		Toggle(kOptionTonSitesInBrowser),
		Choice(
			kOptionTonAddressExplorer,
			{ QString(), u"tonviewer"_q, u"tonscan"_q, u"gram"_q }),
		Toggle(kOptionChatListPlaceholder),
		Toggle(kOptionFoldersPlaceholder),
		Toggle(kOptionPackPlaceholders),
		Toggle(kOptionLinkPreviewShine),
		Toggle(kOptionPeopleListPlaceholders),
		Toggle(kOptionLoadingPlaceholders),
		Toggle(kOptionListKeys),
		Toggle(kOptionSmoothScroll),
		Toggle(kOptionScrollStats),
		Toggle(kOptionScrollZoom),
		Toggle(kOptionViewerMouseBack),
		Toggle(kOptionLocalFolders),
		Toggle(kOptionUnsortedFolder),
		Toggle(kOptionCompactFolders),
		Toggle(kOptionSelectChats),
		Toggle(kOptionFullChatPreview),
		Toggle(kOptionListDates),
		Toggle(kOptionStaticUserpicsChats),
		Toggle(kOptionHideMentionsButton),
		Toggle(kOptionHideReactionsButton),
		Toggle(kOptionNoAi),
		Toggle(kOptionNoMoney),
		Toggle(kOptionNoWidgets),
		Toggle(kOptionNoNews),
		Toggle(kOptionMoneyHideBalances),
		Toggle(kOptionIncomingTransfersNotify),
		Toggle(kOptionIncomingTransfersBadge),
		Toggle(kOptionHideStakingOffer),
		Toggle(kOptionEmojiPanelClick),
		Toggle(kOptionAttachMenuClick),
		Toggle(kOptionPinSets),
		Toggle(kOptionStickerZip),
		Spec{
			.id = kOptionStickerZipSettings,
			.kind = Kind::Plain,
			.normalize = NormalizeStickerZipSettings,
		},
		Toggle(kOptionMediaPastLimit),
		Toggle(kOptionStickerFormats),
		Toggle(kOptionShowGiftIds),
		Toggle(kOptionShowRegularGiftIds),
		Toggle(kOptionGiftQuantity),
		Toggle(kOptionSeeTgButton),
		Toggle(kOptionGiftSearch),
		Toggle(kOptionStarsTools),
		Toggle(kOptionNoCollectibleTooltip),
		Toggle(kOptionGiftHiddenDim),
		Toggle(kOptionGiftSelect),
		Toggle(kOptionGiftStudioMenu),
		Toggle(kOptionGiftStudioMainMenu),
		Toggle(kOptionGiftFakeUpgrade),
		Toggle(Info::Profile::kOptionShowPeerIdBelowAbout),
		Toggle(kOptionPeerIdsWithoutSpaces),
		Toggle(kOptionBotApiPeerIds),
		Toggle(kOptionStickerSetOwner),
		Toggle(kOptionShowDc),
		Toggle(kOptionMergeIdDc),
		Toggle(kOptionMediaUploadDate),
		Toggle(kOptionMessageIdMenu),
		Toggle(kOptionHideIgnored),
		Toggle(kOptionMuteIgnored),
		Toggle(kOptionIgnoreInMenu),
		Toggle(kOptionMessageSeconds),
		Toggle(kOptionShortMediaPosition),
		Toggle(kOptionMusicQuality),
		Toggle(kOptionEditTime),
		Toggle(kOptionForwardOriginalDate),
		Toggle(kOptionEditHistory),
		Toggle(kOptionEditHistoryPersist),
		Toggle(kOptionReadLog),
		Toggle(kOptionKeepDeleted),
		Toggle(kOptionKeepDeletedBots),
		Toggle(kOptionKeepDeletedSaved),
		Toggle(kOptionKeepDeletedOwn),
		Toggle(kOptionKeepDeletedChats),
		Toggle(kOptionRecoverForwarded),
		Toggle(kOptionKeepDeletedPersist),
		Toggle(kOptionDeletedIcon),
		Toggle(kOptionDeletedOutOfLists),
		Toggle(kOptionRevealSpoilers),
		Toggle(kOptionCodeLineNumbers),
		Toggle(kOptionHideBubbleTails),
		Toggle(kOptionBubblePadding),
		Toggle(kOptionNoEmojiOutline),
		Toggle(kOptionBiggerRoundVideos),
		Toggle(kOptionRoundSeekAnywhere),
		Toggle(kOptionCopyProtected),
		Toggle(kOptionRichQuote),
		Toggle(kOptionMultiQuote),
		Toggle(kOptionPromoteReplyQuotes),
		Toggle(kOptionBookmarks),
		Toggle(kOptionReturnPoint),
		Toggle(kOptionNoGestures),
		Toggle(kOptionNoSwipeReply),
		Toggle(kOptionNoSwipeBack),
		Toggle(kOptionKeepSecretMedia),
		Toggle(kOptionScreenshotSecretMedia),
		Toggle(kOptionAllowScreenCapture),
		Toggle(kOptionStreamerMode),
		Toggle(kOptionStreamerModeInMenu),
		Toggle(kOptionViewAsTl),
		Toggle(kOptionParallelUploads),
		Toggle(kOptionCalcmula),
		Toggle(kOptionCalcmulaPreview),
		Toggle(kOptionCalcmulaInline),
		Toggle(kOptionTranslateOut),
		Toggle(kOptionCopyEmojiId),
		Toggle(kOptionCopyFilePath),
		Toggle(kOptionRestrictMenu),
		Toggle(kOptionCopyMarkdown),
		Toggle(kOptionRmbBesideBubble),
		Toggle(kOptionSideMenuRightClick),
		Toggle(kOptionShot),
		Toggle(kOptionServerUsernames),
		Toggle(kOptionNoticesServer),
		Toggle(kOptionSentToBottom),
		Toggle(kOptionNoTextSendingAnimation),
		Toggle(kOptionForwardOneByOne),
		Toggle(kOptionQueueBehindMedia),
		Toggle(kOptionSendOlderReplies),
		Toggle(kOptionDoubleEnterSend),
		Toggle(kOptionInlineWithoutVia),
		Toggle(kOptionNoRichPastePrompt),
		Toggle(kOptionLiveMarkdown),
		Toggle(kOptionWrapSelectedText),
		Toggle(kOptionAutoCloseBrackets),
		Toggle(kOptionKeepIndentation),
		Toggle(kOptionIndentSelectedLines),
		Choice(kOptionComposerIndentation, { u"2"_q, u"4"_q, u"tab"_q }),
		Toggle(kOptionCycleCodeFormatting),
		Toggle(kOptionMergeMessages),
		Choice(
			kOptionMergeWindow,
			{ u"30"_q, u"60"_q, u"120"_q, u"300"_q, u"600"_q }),
		Choice(
			kOptionMergeSeparator,
			{ u"blank"_q, u"newline"_q, u"space"_q, u"custom"_q }),
		Spec{
			.id = kOptionMergeCustomSeparator,
			.kind = Kind::Plain,
			.normalize = NormalizeMergeSeparator,
		},
		Toggle(kOptionHideGiftButton),
		Toggle(kOptionHideBirthdays),
		Toggle(kOptionSilentPerChat),
		Toggle(kOptionOnlineNotify),
		Toggle(kOptionPeekLastSeen),
		Toggle(kOptionObservedActivity),
		Toggle(kOptionTypingHiddenLastSeen),
		Toggle(kOptionNotices),
		Toggle(kOptionNoticesLimits),
		Toggle(kOptionNoticesLogLimits),
		Toggle(kOptionNoticesTeleToasts),
		Toggle(kOptionNoticesCopies),
		Toggle(kOptionNoticesMentions),
		Toggle(kOptionNoticesScripts),
		Toggle(kOptionSilenceChats),
		Toggle(kOptionMuteFolders),
		Toggle(kOptionVoiceQuality),
		Toggle(kOptionConfirmSend),
		Toggle(kOptionConfirmStickers),
		Toggle(kOptionConfirmGifs),
		Toggle(kOptionConfirmVoice),
		Toggle(kOptionPunctualScheduled),
		Toggle(kOptionHdPhotos),
		Toggle(kOptionPadPhotos),
		Integer(kOptionVoiceVolume, -1, 10000),
		Integer(kOptionRoundVolume, -1, 10000),
		Toggle(kOptionPhotoQuality),
		Toggle(kOptionThinBrush),
		Toggle(kOptionGifVideo),
		Toggle(kOptionAudioVoice),
		Toggle(kOptionDownloadsPerChat),
		Choice(
			kOptionDownloadsMaxAge,
			{ QString(), u"1"_q, u"7"_q, u"14"_q, u"30"_q, u"90"_q }),
		Choice(
			kOptionDownloadsMaxSize,
			{ QString(), u"1"_q, u"2"_q, u"5"_q, u"10"_q, u"20"_q, u"50"_q }),
		Toggle(kOptionDockedAttachments),
		Toggle(kOptionDockedGrid),
		Toggle(kOptionResizableField),
		Toggle(kOptionNoPhoneInHeader),
		Toggle(kOptionHidePhoneInProfile),
		Toggle(kOptionProfilePhotoBg),
		Toggle(kOptionProfilePhotoBgWhole),
		Toggle(kOptionRemoveMyMessages),
		Toggle(kOptionStickerCaptionsShow),
		Toggle(kOptionStickerCaptionsSend),
		Toggle(kOptionChainMentions),
		Toggle(kOptionNftPurchasePrice),
		Toggle(kOptionBackgroundMenu),
		Toggle(kOptionAliasMenu),
		Toggle(kOptionPinnedBarMenu),
		Toggle(kOptionSelectMany),
		Toggle(kOptionQuickView),
		Toggle(kOptionSaveSelected),
		Toggle(kOptionLocalNameMenu),
		Toggle(kOptionInvisibleNames),
		Choice(kOptionInvisibleNamesFallback, { QString(), u"id"_q }),
		Spec{
			.id = kOptionInvisibleNamesPhrase,
			.kind = Kind::Plain,
			.normalize = NormalizeInvisibleNamesPhrase,
		},
		Spec{
			.id = kOptionReactionsOrder,
			.kind = Kind::Plain,
			.normalize = NormalizeReactionOrder,
		},
		Toggle(kOptionShowHiddenChars),
		Toggle(kOptionLinkPreviewMenu),
		Toggle(kOptionLocalDrafts),
		Toggle(kOptionDraftsMenu),
		Toggle(kOptionLocalPins),
		Toggle(kOptionHideCounters),
		Toggle(kOptionHideFolderCounters),
		Toggle(kOptionHideAppCounter),
		Toggle(kOptionCounterSkipArchive),
		Toggle(kOptionCounterAccounts),
		Toggle(kOptionBigExport),
		Spec{
			.id = kOptionCallButton,
			.kind = Kind::Choice,
			.choices = { QString(), u"hide"_q, u"confirm"_q },
			.get = CallButton,
			.set = SetCallButton,
		},
		Choice(
			kOptionGroupCallButton,
			{ QString(), u"hide"_q, u"confirm"_q }),
		Choice(kOptionDeletedReply, { QString(), u"quote"_q }),
		Choice(kOptionSilentVideoAs, { QString(), u"video"_q }),
		Choice(
			kOptionReactionsStripCount,
			{
				QString(),
				u"4"_q,
				u"5"_q,
				u"6"_q,
				u"7"_q,
				u"8"_q,
				u"9"_q,
				u"10"_q,
				u"11"_q,
				u"12"_q,
			}),
		Choice(
			kOptionDeletedQuoteName,
			{ QString(), u"link"_q, u"mention"_q }),
		Choice(
			kOptionSavedHistoryPeriod,
			{ QString(), u"1"_q, u"30"_q, u"forever"_q }),
		Choice(
			kOptionLinkPreviews,
			{ QString(), u"pasted"_q, u"added"_q }),
		Text(kOptionServerUrl, Kind::ServerUrl),
		Text(kOptionTitleTemplate, Kind::Title),
		Text(kOptionWindowTitleTemplate, Kind::WindowTitle),
		Text(kOptionFileNameTemplate, Kind::FileName),
		Text(kOptionMenuLayouts, Kind::MenuLayouts),
		Text(kOptionLinkRewrites, Kind::LinkRewrites),
		Text(kOptionAppLinks, Kind::AppLinks),
		People(kOptionGhostChats, Kind::List, NormalizeGhostChats),
		People(kOptionIgnoredUsers, Kind::List, NormalizeIgnoredUsers),
		People(kOptionHiddenWords, Kind::Lines, NormalizeHiddenWords),
		People(kOptionUsernameAliases, Kind::List, NormalizeUsernameAliases),
		People(kOptionLocalNames, Kind::List, NormalizeLocalNames),
		People(kOptionChatBackgrounds, Kind::Backgrounds),
		Device(kOptionAppIcon, Kind::AppIcon),
		Device(kOptionTrayIcon, Kind::TrayIcon),
		Choice(kOptionLanguage, { QString(), u"en"_q, u"ru"_q, u"uk"_q }),
		Internal(kOptionChangelogShown),
		Internal(kOptionRememberedMusicVolume),
		Internal(kOptionRememberedVideoVolume),
		Internal(kOptionRememberedVoiceVolume),
		Internal(kOptionRememberedRoundVolume),
		Internal(kOptionChangelogAccounts),
		Internal(kOptionKnownSettings),
		Internal(kOptionUncountedAccounts),
		Internal(kOptionFieldHeight),
		Internal(kOptionSaveSelectedFolder),
		Internal(kOptionMessageMenuLegacy),
		Internal("tele-hide-calls"),
		Internal("tele-open-links-in-apps"),
		Internal(kOptionShotView),
		Internal(kOptionViewerLoop),
		Internal(kOptionTitleBuildHash),
		Internal(kOptionReduceMotionSaved),
		Internal(kOptionTranslateOutTo),
		Internal(kOptionLocalPassword),
		Internal(kOptionLocalPasswordTransfer),
		Internal(kOptionLocalPasswordConvert),
		Internal(kOptionLocalPasswordSell),
		Internal(kOptionLocalPasswordUpgrade),
		Internal(kOptionLocalPasswordBuy),
		Internal(kOptionLocalPasswordSend),
		Internal(kOptionLocalPasswordReactions),
		Internal(kOptionLocalPasswordPaidMedia),
		Internal(kOptionLocalPasswordPaidMessages),
		Internal(kOptionLocalPasswordSubscriptions),
		Internal(kOptionLocalPasswordBotPayments),
		Internal(kOptionLocalPasswordStaking),
		Internal(kOptionLocalPasswordGrams),
	};
	return result;
}

[[nodiscard]] const Spec *FindSpec(const QString &id) {
	const auto &specs = Specs();
	const auto i = ranges::find_if(specs, [&](const Spec &spec) {
		return (id == QLatin1String(spec.id));
	});
	return (i != end(specs)) ? &*i : nullptr;
}

[[nodiscard]] QString GroupKey(SettingsGroup group) {
	switch (group) {
	case SettingsGroup::Settings: return u"settings"_q;
	case SettingsGroup::People: return u"people"_q;
	case SettingsGroup::Device: return u"device"_q;
	case SettingsGroup::Telegram: return u"telegram"_q;
	}
	Unexpected("Group in Tele::GroupKey.");
}

[[nodiscard]] bool CurrentFlag(const Spec &spec) {
	return base::options::lookup<bool>(spec.id).value();
}

[[nodiscard]] QString CurrentText(const Spec &spec) {
	if (spec.kind == Kind::Integer) {
		return QString::number(base::options::lookup<int>(spec.id).value());
	}
	return spec.get
		? spec.get()
		: base::options::lookup<QString>(spec.id).value();
}

void SetText(const Spec &spec, const QString &value) {
	if (spec.kind == Kind::Integer) {
		base::options::lookup<int>(spec.id).set(value.toInt());
	} else if (spec.set) {
		spec.set(value);
	} else {
		base::options::lookup<QString>(spec.id).set(value);
	}
}

[[nodiscard]] bool RestartRequired(const Spec &spec) {
	return base::options::details::Lookup(spec.id).restartRequired();
}

[[nodiscard]] QString Compact(const QJsonObject &object) {
	return object.isEmpty()
		? QString()
		: QString::fromUtf8(
			QJsonDocument(object).toJson(QJsonDocument::Compact));
}

[[nodiscard]] QJsonObject ParseObject(const QString &value) {
	const auto document = QJsonDocument::fromJson(value.toUtf8());
	return document.isObject() ? document.object() : QJsonObject();
}

[[nodiscard]] QString Encode(const QByteArray &bytes) {
	return QString::fromLatin1(bytes.toBase64());
}

[[nodiscard]] QByteArray DecodeImage(const QJsonValue &value) {
	if (!value.isString()) {
		return QByteArray();
	}
	const auto decoded = QByteArray::fromBase64Encoding(
		value.toString().toLatin1(),
		QByteArray::AbortOnBase64DecodingErrors);
	return (decoded && !QImage::fromData(decoded.decoded).isNull())
		? decoded.decoded
		: QByteArray();
}

[[nodiscard]] QByteArray ReadFile(const QString &path) {
	auto file = QFile(path);
	return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

[[nodiscard]] bool SafeFileName(const QString &name) {
	static const auto Regex = QRegularExpression(
		u"^[A-Za-z0-9_\\-]{1,128}\\.(png|jpg)$"_q);
	return Regex.match(name).hasMatch();
}

[[nodiscard]] int CountParts(const QString &value) {
	return int(ranges::count_if(
		value.split(QChar(','), Qt::SkipEmptyParts),
		[](const QString &part) { return !part.trimmed().isEmpty(); }));
}

[[nodiscard]] Fn<bool(const QString&)> HasFile(
		base::flat_map<QString, QByteArray> files) {
	return [files = std::move(files)](const QString &name) {
		return SafeFileName(name)
			&& (files.contains(name)
				|| QFile::exists(ChatBackgroundFilePath(name)));
	};
}

[[nodiscard]] const QString &BrowserChoice() {
	static const auto result = u"browser"_q;
	return result;
}

[[nodiscard]] std::optional<SettingsGroup> AppLinkGroup(
		const QString &value) {
	if (value == BrowserChoice()) {
		return SettingsGroup::Settings;
	}
	switch (ParseAppLinkChoice(value).mode) {
	case AppLinkMode::Default:
	case AppLinkMode::Site: return SettingsGroup::Settings;
	case AppLinkMode::App:
	case AppLinkMode::Custom: return SettingsGroup::Device;
	case AppLinkMode::Browser: break;
	}
	return std::nullopt;
}

[[nodiscard]] QString ExportAppLinks(SettingsGroups groups) {
	auto object = QJsonObject();
	for (const auto &service : AppLinkServices()) {
		const auto choice = AppLinkChoiceFor(service.id);
		const auto value = (choice.mode == AppLinkMode::Browser)
			? BrowserChoice()
			: SerializeAppLinkChoice(choice);
		const auto group = AppLinkGroup(value);
		if (group && (groups & *group)) {
			object.insert(service.id, value);
		}
	}
	return Compact(object);
}

[[nodiscard]] QString MergeAppLinks(
		const QString &current,
		const QString &imported) {
	auto object = ParseObject(current);
	const auto incoming = ParseObject(imported);
	for (auto i = incoming.begin(); i != incoming.end(); ++i) {
		const auto value = i.value().toString();
		const auto group = AppLinkGroup(value);
		if (!group) {
			continue;
		} else if (*group == SettingsGroup::Device) {
			object.insert(i.key(), value);
			continue;
		}
		const auto now = object.value(i.key()).toString();
		if (AppLinkGroup(now) == SettingsGroup::Device) {
			continue;
		} else if (value == BrowserChoice()) {
			object.remove(i.key());
		} else {
			object.insert(i.key(), value);
		}
	}
	return Compact(object);
}

[[nodiscard]] QString NextText(
		const Spec &spec,
		const SettingsImportEntry &entry,
		const QString &current) {
	switch (spec.kind) {
	case Kind::List:
		return spec.normalize(current + QChar(',') + entry.text);
	case Kind::Lines:
		return spec.normalize(current + QChar('\n') + entry.text);
	case Kind::Backgrounds:
		return NormalizeChatBackgrounds(
			current + QChar(',') + entry.text,
			HasFile(entry.files));
	case Kind::AppLinks:
		return MergeAppLinks(current, entry.text);
	default:
		return entry.text;
	}
}

[[nodiscard]] IconSlot Slot(const Spec &spec) {
	return (spec.kind == Kind::AppIcon) ? IconSlot::App : IconSlot::Tray;
}

[[nodiscard]] bool IconChanges(
		const Spec &spec,
		const SettingsImportEntry &entry) {
	return (entry.text != CurrentText(spec))
		|| (entry.text == u"custom"_q
			&& entry.image != CustomIconContent(Slot(spec)));
}

void ApplyIcon(const Spec &spec, const SettingsImportEntry &entry) {
	const auto slot = Slot(spec);
	const auto current = CurrentText(spec);
	if (entry.text == u"custom"_q) {
		SetCustomIcon(slot, QString(), entry.image);
	} else if (const auto preset = (slot == IconSlot::App)
			? ParseIconPreset(entry.text)
			: std::nullopt) {
		SetIconPreset(*preset);
	} else if (slot == IconSlot::App) {
		if (!current.isEmpty()) {
			ResetIcon(slot);
		}
	} else if (entry.text.isEmpty()) {
		if (!current.isEmpty()) {
			SetTraySameAsApp();
		}
	} else if (current != entry.text) {
		ResetIcon(slot);
	}
}

void WriteFiles(const base::flat_map<QString, QByteArray> &files) {
	for (const auto &[name, bytes] : files) {
		const auto path = ChatBackgroundFilePath(name);
		if (ReadFile(path) == bytes) {
			continue;
		}
		QDir().mkpath(QFileInfo(path).absolutePath());
		auto file = QFile(path);
		if (!file.open(QIODevice::WriteOnly)
			|| file.write(bytes) != bytes.size()) {
			LOG(("Tele Settings Error: Could not write '%1'.").arg(path));
		}
	}
}

void LogUnclassified() {
	const auto changed = QJsonDocument::fromJson(
		base::options::serialize().toUtf8()).object();
	for (auto i = changed.begin(); i != changed.end(); ++i) {
		if (i.key().startsWith(u"tele-"_q) && !FindSpec(i.key())) {
			LOG(("Tele Settings: '%1' is not classified for export."
				).arg(i.key()));
		}
	}
}

void ExportBackgrounds(const QString &value, QJsonObject &files) {
	for (const auto &name : ChatBackgroundFiles(value)) {
		if (!SafeFileName(name)) {
			continue;
		}
		const auto bytes = ReadFile(ChatBackgroundFilePath(name));
		if (!bytes.isEmpty()) {
			files.insert(name, Encode(bytes));
		}
	}
}

class Parser final {
public:
	Parser(
		SettingsImport &result,
		const QJsonObject &icons,
		const QJsonObject &backgrounds);

	void parse(const Spec &spec, const QJsonValue &value);

private:
	void skip(
		const Spec &spec,
		const QString &reason,
		const QString &shown = QString());
	void add(const Spec &spec, SettingsImportEntry entry);
	void parseText(const Spec &spec, const QString &value);
	void parseList(const Spec &spec, const QString &value);
	void parseBackgrounds(const Spec &spec, const QString &value);
	void parseLinkRewrites(const Spec &spec, const QString &value);
	void parseAppLinks(const Spec &spec, const QString &value);
	void parseIcon(const Spec &spec, const QString &value);
	void checkCount(
		const Spec &spec,
		int was,
		int now,
		const QString &one,
		const QString &other);

	SettingsImport &_result;
	const QJsonObject &_icons;
	const QJsonObject &_backgrounds;

};

Parser::Parser(
	SettingsImport &result,
	const QJsonObject &icons,
	const QJsonObject &backgrounds)
: _result(result)
, _icons(icons)
, _backgrounds(backgrounds) {
}

void Parser::skip(
		const Spec &spec,
		const QString &reason,
		const QString &shown) {
	_result.skipped.push_back({
		QString::fromLatin1(spec.id),
		reason,
		shown,
	});
}

void Parser::add(const Spec &spec, SettingsImportEntry entry) {
	entry.id = QString::fromLatin1(spec.id);
	_result.entries.push_back(std::move(entry));
}

void Parser::parse(const Spec &spec, const QJsonValue &value) {
	if (spec.kind == Kind::Internal) {
		skip(spec, u"Internal state, never imported."_q);
	} else if (spec.kind == Kind::Toggle) {
		if (!value.isBool()) {
			skip(spec, u"Expected on or off."_q);
		} else {
			add(spec, { .group = spec.group, .flag = value.toBool() });
		}
	} else if (!value.isString()) {
		skip(spec, u"Expected text."_q);
	} else {
		parseText(spec, value.toString());
	}
}

void Parser::parseText(const Spec &spec, const QString &value) {
	const auto text = [&](QString text) {
		add(spec, { .group = spec.group, .text = std::move(text) });
	};
	switch (spec.kind) {
	case Kind::Integer: {
		auto ok = false;
		const auto number = value.toInt(&ok);
		if (ok && number >= spec.minimum && number <= spec.maximum) {
			text(QString::number(number));
		} else {
			skip(
				spec,
				u"Unknown value \"%1\"."_q.arg(value),
				Lower(u"Unknown value \"%1\"."_q).arg(value));
		}
	} return;
	case Kind::Choice:
		if (spec.choices.contains(value)) {
			text(value);
		} else {
			skip(
				spec,
				u"Unknown value \"%1\"."_q.arg(value),
				Lower(u"Unknown value \"%1\"."_q).arg(value));
		}
		return;
	case Kind::Title:
	case Kind::WindowTitle: {
		const auto errors = Titles::Parse(
			value,
			(spec.kind == Kind::WindowTitle)).errors;
		if (errors.isEmpty()) {
			text(value);
		} else {
			skip(spec, errors.front());
		}
	} return;
	case Kind::FileName: {
		const auto errors = Titles::Parse(value, Titles::Mode::Files).errors;
		if (errors.isEmpty()) {
			text(value);
		} else {
			skip(spec, errors.front());
		}
	} return;
	case Kind::MenuLayouts:
		if (const auto layouts = NormalizeMenuLayouts(value)) {
			text(*layouts);
		} else {
			skip(spec, u"No known menus."_q);
		}
		return;
	case Kind::ServerUrl:
		if (const auto url = NormalizeServerUrl(value)) {
			text(*url);
		} else {
			skip(spec, u"Not an https address."_q);
		}
		return;
	case Kind::LinkRewrites: parseLinkRewrites(spec, value); return;
	case Kind::AppLinks: parseAppLinks(spec, value); return;
	case Kind::AppIcon:
	case Kind::TrayIcon: parseIcon(spec, value); return;
	case Kind::List: parseList(spec, value); return;
	case Kind::Lines:
	case Kind::Plain: text(spec.normalize(value)); return;
	case Kind::Backgrounds: parseBackgrounds(spec, value); return;
	case Kind::Toggle:
	case Kind::Internal: break;
	}
	Unexpected("Kind in Tele::Parser::parseText.");
}

void Parser::checkCount(
		const Spec &spec,
		int was,
		int now,
		const QString &one,
		const QString &other) {
	if (now < was) {
		skip(
			spec,
			((was == 1) ? one : other).arg(was - now).arg(was),
			Lower(Plural(one, other, was)).arg(was - now).arg(was));
	}
}

void Parser::parseList(const Spec &spec, const QString &value) {
	const auto normalized = spec.normalize(value);
	const auto was = CountParts(value);
	const auto now = CountParts(normalized);
	if (was > 0 && !now) {
		skip(spec, u"No valid entries."_q);
		return;
	}
	checkCount(
		spec,
		was,
		now,
		u"%1 of %2 entry was invalid or repeated and was dropped."_q,
		u"%1 of %2 entries were invalid or repeated and were dropped."_q);
	add(spec, { .group = spec.group, .text = normalized });
}

void Parser::parseBackgrounds(const Spec &spec, const QString &value) {
	auto files = base::flat_map<QString, QByteArray>();
	for (const auto &name : ChatBackgroundFiles(value)) {
		if (SafeFileName(name)) {
			auto image = DecodeImage(_backgrounds.value(name));
			if (!image.isEmpty()) {
				files.emplace(name, std::move(image));
			}
		}
	}
	const auto normalized = NormalizeChatBackgrounds(value, HasFile(files));
	const auto was = CountParts(value);
	const auto now = CountParts(normalized);
	if (was > 0 && !now) {
		skip(spec, u"No valid backgrounds, images may be missing."_q);
		return;
	}
	checkCount(
		spec,
		was,
		now,
		u"%1 of %2 background was invalid or repeated and was dropped."_q,
		u"%1 of %2 backgrounds were invalid or repeated and were dropped."_q);
	const auto used = ChatBackgroundFiles(normalized);
	for (auto i = begin(files); i != end(files);) {
		if (used.contains(i->first)) {
			++i;
		} else {
			i = files.erase(i);
		}
	}
	add(spec, {
		.group = spec.group,
		.text = normalized,
		.files = std::move(files),
	});
}

void Parser::parseLinkRewrites(const Spec &spec, const QString &value) {
	if (value.trimmed().isEmpty()) {
		add(spec, { .group = spec.group });
		return;
	}
	const auto document = QJsonDocument::fromJson(value.toUtf8());
	if (!document.isArray()) {
		skip(spec, u"Not a list of rules."_q);
		return;
	}
	const auto rules = ParseLinkRewrites(value);
	if (rules.empty()) {
		skip(spec, u"No valid rules."_q);
		return;
	}
	checkCount(
		spec,
		document.array().size(),
		int(rules.size()),
		u"%1 of %2 rule was invalid or repeated and was dropped."_q,
		u"%1 of %2 rules were invalid or repeated and were dropped."_q);
	add(spec, { .group = spec.group, .text = SerializeLinkRewrites(rules) });
}

void Parser::parseAppLinks(const Spec &spec, const QString &value) {
	if (value.trimmed().isEmpty()) {
		return;
	}
	const auto document = QJsonDocument::fromJson(value.toUtf8());
	if (!document.isObject()) {
		skip(spec, u"Not a list of link apps."_q);
		return;
	}
	auto settings = QJsonObject();
	auto device = QJsonObject();
	const auto object = document.object();
	const auto &services = AppLinkServices();
	for (auto i = object.begin(); i != object.end(); ++i) {
		if (!ranges::contains(services, i.key(), &AppLinkService::id)) {
			++_result.unknown;
			continue;
		}
		const auto choice = i.value().toString();
		const auto group = AppLinkGroup(choice);
		if (!group) {
			skip(
				spec,
				u"Unknown choice for %1."_q.arg(i.key()),
				Lower(u"Unknown choice for %1."_q).arg(i.key()));
		} else {
			((*group == SettingsGroup::Device) ? device : settings).insert(
				i.key(),
				choice);
		}
	}
	if (!settings.isEmpty()) {
		add(spec, {
			.group = SettingsGroup::Settings,
			.text = Compact(settings),
		});
	}
	if (!device.isEmpty()) {
		add(spec, { .group = SettingsGroup::Device, .text = Compact(device) });
	}
}

void Parser::parseIcon(const Spec &spec, const QString &value) {
	const auto custom = u"custom"_q;
	const auto allowed = (spec.kind == Kind::AppIcon)
		? QStringList{ QString(), custom }
		: QStringList{ QString(), custom, u"default"_q };
	const auto preset = (spec.kind == Kind::AppIcon)
		&& ParseIconPreset(value).has_value();
	if (!allowed.contains(value) && !preset) {
		skip(
			spec,
			u"Unknown value \"%1\"."_q.arg(value),
			Lower(u"Unknown value \"%1\"."_q).arg(value));
		return;
	}
	auto image = QByteArray();
	if (value == custom) {
		image = DecodeImage(_icons.value((spec.kind == Kind::AppIcon)
			? u"app"_q
			: u"tray"_q));
		if (image.isEmpty()) {
			skip(spec, u"The image is missing or broken."_q);
			return;
		}
	}
	add(spec, {
		.group = spec.group,
		.text = value,
		.image = std::move(image),
	});
}

[[nodiscard]] bool ReadTelegramSettings(
		Core::Settings &to,
		const QByteArray &serialized,
		int version) {
	const auto result = to.addFromSerialized(serialized, version);
	Ui::GL::ForceDisable(Core::App().settings().disableOpenGL());
	return result;
}

void CopyDeviceSettings(Core::Settings &to, Core::Settings &from) {
	to.setDownloadPath(from.downloadPath());
	to.setDownloadPathBookmark(from.downloadPathBookmark());
	to.setPlaybackDeviceId(from.playbackDeviceId());
	to.setCaptureDeviceId(from.captureDeviceId());
	to.setCameraDeviceId(from.cameraDeviceId());
	to.setCallPlaybackDeviceId(from.callPlaybackDeviceId());
	to.setCallCaptureDeviceId(from.callCaptureDeviceId());
	to.setWindowPosition(from.windowPosition());
	to.setMediaViewPosition(from.mediaViewPosition());
	to.setIvPosition(from.ivPosition());
	to.setCallPanelPosition(from.callPanelPosition());
	to.setVideoPipGeometry(from.videoPipGeometry());
	to.setNotificationsDisplayChecksum(from.notificationsDisplayChecksum());
	to.setDisableOpenGL(from.disableOpenGL());
	to.setHardwareAcceleratedVideo(from.hardwareAcceleratedVideo());
	to.setCustomDeviceModel(from.customDeviceModel());
	to.setAccountsOrder(from.accountsOrder());
	to.setMacRoundIconDigest(from.macRoundIconDigest());
	to.setTonsiteStorageToken(from.tonsiteStorageToken());
	to.setSystemUnlockEnabled(from.systemUnlockEnabled());
	to.proxy().setFromSerialized(from.proxy().serialize());
	to.clearSoundOverrides();
	for (const auto &[key, path] : from.soundOverrides()) {
		to.setSoundOverride(key, path);
	}
	to.setPrefs(from.prefs());
}

[[nodiscard]] QJsonObject ExportTelegramSettings() {
	auto settings = Core::Settings();
	if (!ReadTelegramSettings(
			settings,
			Core::App().settings().serialize(),
			AppVersion)) {
		return QJsonObject();
	}
	auto defaults = Core::Settings();
	CopyDeviceSettings(settings, defaults);
	settings.writePref<int>(
		Spellchecker::kDictionariesIdSchemePref,
		Spellchecker::LocalIdScheme());
	auto result = QJsonObject();
	result.insert(u"version"_q, AppVersion);
	result.insert(u"settings"_q, Encode(settings.serialize()));
	return result;
}

void ParseTelegramSettings(
		SettingsImport &result,
		const QJsonObject &object) {
	const auto decoded = QByteArray::fromBase64Encoding(
		object.value(u"settings"_q).toString().toLatin1(),
		QByteArray::AbortOnBase64DecodingErrors);
	result.telegram = decoded ? decoded.decoded : QByteArray();
	result.telegramVersion = object.value(u"version"_q).toInt();
	if (result.telegramVersion > AppVersion) {
		result.telegramState = TelegramSettingsState::Newer;
		return;
	}
	auto settings = Core::Settings();
	result.telegramState = (result.telegramVersion > 0
		&& ReadTelegramSettings(
			settings,
			result.telegram,
			result.telegramVersion))
		? TelegramSettingsState::Ready
		: TelegramSettingsState::Unreadable;
}

[[nodiscard]] QByteArray TelegramSettingsToApply(
		const SettingsImport &data,
		SettingsGroups groups) {
	if (!(groups & SettingsGroup::Telegram)
		|| data.telegramState != TelegramSettingsState::Ready) {
		return QByteArray();
	}
	auto &live = Core::App().settings();
	auto settings = Core::Settings();
	if (!ReadTelegramSettings(
			settings,
			data.telegram,
			data.telegramVersion)) {
		return QByteArray();
	}
	CopyDeviceSettings(settings, live);
	auto result = settings.serialize();
	return (result != live.serialize()) ? result : QByteArray();
}

} // namespace

QByteArray ExportSettings(SettingsGroups groups) {
	LogUnclassified();
	auto options = QJsonObject();
	auto icons = QJsonObject();
	auto backgrounds = QJsonObject();
	for (const auto &spec : Specs()) {
		const auto id = QString::fromLatin1(spec.id);
		if (spec.kind == Kind::Internal) {
			continue;
		} else if (spec.kind == Kind::AppLinks) {
			const auto value = ExportAppLinks(groups);
			if (!value.isEmpty()) {
				options.insert(id, value);
			}
			continue;
		} else if (!(groups & spec.group)) {
			continue;
		} else if (spec.kind == Kind::Toggle) {
			options.insert(id, CurrentFlag(spec));
			continue;
		}
		auto value = CurrentText(spec);
		if (spec.kind == Kind::AppIcon || spec.kind == Kind::TrayIcon) {
			if (value == u"custom"_q) {
				const auto bytes = CustomIconContent(Slot(spec));
				if (bytes.isEmpty()) {
					value = QString();
				} else {
					icons.insert(
						(spec.kind == Kind::AppIcon) ? u"app"_q : u"tray"_q,
						Encode(bytes));
				}
			}
		} else if (spec.kind == Kind::List || spec.kind == Kind::Lines) {
			value = spec.normalize(value);
		} else if (spec.kind == Kind::Backgrounds) {
			value = NormalizeChatBackgrounds(value, HasFile({}));
			ExportBackgrounds(value, backgrounds);
		}
		if (spec.group == SettingsGroup::People && value.isEmpty()) {
			continue;
		}
		options.insert(id, value);
	}
	auto names = QJsonArray();
	for (const auto group : {
			SettingsGroup::Settings,
			SettingsGroup::People,
			SettingsGroup::Device,
			SettingsGroup::Telegram }) {
		if (groups & group) {
			names.push_back(GroupKey(group));
		}
	}
	auto root = QJsonObject();
	root.insert(u"format"_q, QString::fromLatin1(kFormat));
	root.insert(u"version"_q, kVersion);
	root.insert(u"tele"_q, u"%1 (Telegram Desktop %2)"_q.arg(
		TitleLabel(),
		QString::fromLatin1(AppVersionStr)));
	root.insert(u"build"_q, BuildNumber());
	root.insert(u"exported"_q, QDateTime::currentSecsSinceEpoch());
	root.insert(u"groups"_q, names);
	root.insert(u"options"_q, options);
	if (!icons.isEmpty()) {
		root.insert(u"icons"_q, icons);
	}
	if (!backgrounds.isEmpty()) {
		root.insert(u"backgrounds"_q, backgrounds);
	}
	if (groups & SettingsGroup::Telegram) {
		const auto telegram = ExportTelegramSettings();
		if (!telegram.isEmpty()) {
			root.insert(u"telegram"_q, telegram);
		}
	}
	return QJsonDocument(root).toJson(QJsonDocument::Indented);
}

SettingsImport ParseSettings(const QByteArray &data) {
	auto result = SettingsImport();
	const auto fail = [&](const QString &error) {
		result.error = Lower(error);
		return std::move(result);
	};
	if (data.size() > kMaxSize) {
		return fail(u"The file is too big."_q);
	}
	auto bytes = data.trimmed();
	if (bytes.startsWith("\xEF\xBB\xBF")) {
		bytes = bytes.mid(3);
	}
	auto error = QJsonParseError();
	const auto document = QJsonDocument::fromJson(bytes, &error);
	const auto root = document.object();
	if (error.error != QJsonParseError::NoError
		|| !document.isObject()
		|| root.value(u"format"_q).toString() != QLatin1String(kFormat)) {
		return fail(u"This isn't a tele settings file."_q);
	}
	result.version = root.value(u"version"_q).toInt();
	if (result.version < 1) {
		return fail(u"Unknown settings file version."_q);
	}
	result.newer = (result.version > kVersion);
	result.tele = root.value(u"tele"_q).toString();
	result.exported = qint64(root.value(u"exported"_q).toDouble());
	const auto options = root.value(u"options"_q).toObject();
	const auto icons = root.value(u"icons"_q).toObject();
	const auto backgrounds = root.value(u"backgrounds"_q).toObject();
	auto parser = Parser(result, icons, backgrounds);
	for (const auto &spec : Specs()) {
		const auto i = options.find(QString::fromLatin1(spec.id));
		if (i != options.end()) {
			parser.parse(spec, *i);
		}
	}
	for (auto i = options.begin(); i != options.end(); ++i) {
		if (!FindSpec(i.key())) {
			++result.unknown;
		}
	}
	const auto telegram = root.value(u"telegram"_q);
	if (telegram.isObject()) {
		ParseTelegramSettings(result, telegram.toObject());
	}
	if (result.entries.empty()
		&& result.skipped.empty()
		&& !result.unknown
		&& result.telegramState == TelegramSettingsState::None) {
		return fail(u"There are no settings in this file."_q);
	}
	return result;
}

int CountImportEntries(const SettingsImport &data, SettingsGroup group) {
	if (group == SettingsGroup::Telegram) {
		return (data.telegramState == TelegramSettingsState::Ready) ? 1 : 0;
	}
	return int(ranges::count(
		data.entries,
		group,
		&SettingsImportEntry::group));
}

SettingsChanges CountSettingsChanges(
		const SettingsImport &data,
		SettingsGroups groups) {
	auto result = SettingsChanges();
	auto texts = base::flat_map<QString, QString>();
	for (const auto &entry : data.entries) {
		const auto spec = FindSpec(entry.id);
		if (!spec || !(groups & entry.group)) {
			continue;
		}
		auto changed = false;
		if (spec->kind == Kind::Toggle) {
			changed = (entry.flag != CurrentFlag(*spec));
		} else if (spec->kind == Kind::AppIcon
			|| spec->kind == Kind::TrayIcon) {
			changed = IconChanges(*spec, entry);
		} else {
			const auto i = texts.find(entry.id);
			const auto current = (i != end(texts))
				? i->second
				: CurrentText(*spec);
			const auto next = NextText(*spec, entry, current);
			texts[entry.id] = next;
			changed = (next != current);
		}
		if (changed) {
			++result.count;
			result.restart = result.restart || RestartRequired(*spec);
		}
	}
	result.telegram = !TelegramSettingsToApply(data, groups).isEmpty();
	return result;
}

SettingsChanges ApplySettings(
		const SettingsImport &data,
		SettingsGroups groups) {
	auto result = SettingsChanges();
	const auto draftsBefore = LocalDrafts();
	for (const auto &entry : data.entries) {
		const auto spec = FindSpec(entry.id);
		if (!spec || !(groups & entry.group)) {
			continue;
		}
		auto changed = false;
		if (spec->kind == Kind::Toggle) {
			auto &option = base::options::lookup<bool>(spec->id);
			changed = (option.value() != entry.flag);
			if (changed) {
				option.set(entry.flag);
			}
		} else if (spec->kind == Kind::AppIcon
			|| spec->kind == Kind::TrayIcon) {
			changed = IconChanges(*spec, entry);
			if (changed) {
				ApplyIcon(*spec, entry);
			}
		} else {
			if (spec->kind == Kind::Backgrounds) {
				WriteFiles(entry.files);
			}
			const auto current = CurrentText(*spec);
			const auto next = NextText(*spec, entry, current);
			changed = (next != current);
			if (changed) {
				SetText(*spec, next);
			}
		}
		if (changed) {
			++result.count;
			result.restart = result.restart || RestartRequired(*spec);
		}
	}
	if (!draftsBefore && LocalDrafts()) {
		PersistLocalDrafts();
	}
	const auto telegram = TelegramSettingsToApply(data, groups);
	if (!telegram.isEmpty()) {
		Core::App().settings().addFromSerialized(telegram, AppVersion);
		Core::App().saveSettings();
		result.telegram = true;
	}
	return result;
}

QString SettingName(const QString &id) {
	const auto spec = FindSpec(id);
	if (!spec || spec->kind == Kind::Internal) {
		return id;
	}
	const auto &name = base::options::details::Lookup(spec->id).name();
	return name.isEmpty() ? id : Lower(name);
}

std::vector<QString> SettingIds() {
	auto result = std::vector<QString>();
	for (const auto &spec : Specs()) {
		if (spec.kind != Kind::Internal) {
			result.push_back(QString::fromLatin1(spec.id));
		}
	}
	return result;
}

namespace {

[[nodiscard]] SettingInfo Info(const Spec &spec) {
	const auto &option = base::options::details::Lookup(spec.id);
	auto result = SettingInfo{
		.id = QString::fromLatin1(spec.id),
		.name = option.name(),
		.description = option.description(),
		.kind = (spec.kind == Kind::Toggle)
			? u"toggle"_q
			: (spec.kind == Kind::Choice)
			? u"choice"_q
			: u"text"_q,
		.choices = spec.choices,
		.restartRequired = option.restartRequired(),
		.group = spec.group,
	};
	if (spec.kind == Kind::Toggle) {
		result.flag = CurrentFlag(spec);
	} else {
		result.text = CurrentText(spec);
	}
	return result;
}

} // namespace

std::vector<SettingInfo> SettingsList() {
	auto result = std::vector<SettingInfo>();
	for (const auto &spec : Specs()) {
		if (spec.kind != Kind::Internal) {
			result.push_back(Info(spec));
		}
	}
	return result;
}

std::optional<SettingInfo> FindSetting(const QString &id) {
	const auto spec = FindSpec(id);
	return (spec && spec->kind != Kind::Internal)
		? std::make_optional(Info(*spec))
		: std::nullopt;
}

QString ChangeSetting(
		const QString &id,
		const QJsonValue &value,
		bool &restart) {
	const auto spec = FindSpec(id);
	if (!spec || spec->kind == Kind::Internal) {
		return u"Unknown setting %1."_q.arg(id);
	}
	auto data = SettingsImport();
	const auto empty = QJsonObject();
	auto parser = Parser(data, empty, empty);
	parser.parse(*spec, value);
	if (!data.skipped.empty()) {
		return data.skipped.front().reason;
	}
	restart = ApplySettings(
		data,
		SettingsGroup::Settings
			| SettingsGroup::People
			| SettingsGroup::Device).restart;
	return QString();
}

rpl::producer<QString> SettingChanges() {
	return rpl::make_producer<QString>([](auto consumer) {
		auto lifetime = rpl::lifetime();
		for (const auto &spec : Specs()) {
			if (spec.kind == Kind::Internal) {
				continue;
			}
			const auto id = QString::fromLatin1(spec.id);
			base::options::details::Lookup(
				spec.id
			).changes() | rpl::on_next([=] {
				consumer.put_next_copy(id);
			}, lifetime);
		}
		return lifetime;
	});
}

} // namespace Tele
