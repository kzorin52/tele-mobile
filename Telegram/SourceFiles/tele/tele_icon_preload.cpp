#include "tele/tele_icon_preload.h"

#include "styles/style_chat_helpers.h"
#include "styles/style_chat_style.h"
#include "styles/style_info.h"
#include "styles/style_info_profile_top_bar.h"
#include "styles/style_menu_icons.h"

namespace Tele {

void PreloadIcons() {
	style::internal::PreloadIcons({
		&st::historyToDownBelow,
		&st::historyToDownAbove,
		&st::dialogsToUpAbove,
		&st::historyAttach.icon,
		&st::historyAttachEmojiInner.icon,
		&st::historySendIcon,
		&st::historyViewsInIcon,
		&st::historyReceivedIcon,
		&st::historyFastShareIcon,
		&st::historyFileInCancel,
		&st::infoTopBarBackIcon,
		&st::infoTopBarMenu.icon,
		&st::infoTopBarSearch.icon,
		&st::infoTopBarCall.icon,
		&st::infoTopBarQr.icon,
		&st::infoIconMediaPhoto,
		&st::infoIconMediaVideo,
		&st::infoIconMediaGif,
		&st::infoIconMediaFile,
		&st::infoIconMediaAudio,
		&st::infoIconMediaLink,
		&st::infoIconMediaGroup,
		&st::infoIconMediaChannel,
		&st::infoIconMediaVoice,
		&st::infoIconMediaPoll,
		&st::infoIconMediaStories,
		&st::infoIconMediaSaved,
		&st::infoIconMediaGifts,
		&st::infoIconBlock,
		&st::infoProfileTopBarActionMessage,
		&st::infoProfileTopBarActionMute,
		&st::infoProfileTopBarActionUnmute,
		&st::infoProfileTopBarActionMore,
		&st::menuIconProfile,
		&st::menuIconUnmute,
		&st::menuIconShowInFolder,
		&st::menuIconManage,
		&st::menuIconInvite,
		&st::menuIconSettings,
		&st::menuIconSavedMessages,
		&st::menuIconPhone,
		&st::menuIconNightMode,
		&st::menuIconUserShow,
		&st::menuIconGroups,
		&st::menuIconChannel,
		&st::menuIconArchiveOpen,
		&st::menuIconNotifications,
		&st::menuIconLock,
		&st::menuIconDiscussion,
		&st::menuIconChatBubble,
		&st::menuIconPowerUsage,
		&st::menuIconTranslate,
		&st::menuIconFaq,
		&st::menuIconEmojiObjects,
	});
}

} // namespace Tele
