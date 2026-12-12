#include "tele/scripting/tele_script_extensions.h"

#include "tele/scripting/tele_script_ai.h"
#include "tele/scripting/tele_script_chatui.h"
#include "tele/scripting/tele_script_crypto.h"
#include "tele/scripting/tele_script_data.h"
#include "tele/scripting/tele_script_dialogs.h"
#include "tele/scripting/tele_script_fs.h"
#include "tele/scripting/tele_script_gifts.h"
#include "tele/scripting/tele_script_groupcalls.h"
#include "tele/scripting/tele_script_inline.h"
#include "tele/scripting/tele_script_intl.h"
#include "tele/scripting/tele_script_mediaviewer.h"
#include "tele/scripting/tele_script_miniapps.h"
#include "tele/scripting/tele_script_money.h"
#include "tele/scripting/tele_script_navigation.h"
#include "tele/scripting/tele_script_panels.h"
#include "tele/scripting/tele_script_sound.h"
#include "tele/scripting/tele_script_stories.h"
#include "tele/scripting/tele_script_teledata.h"
#include "tele/scripting/tele_script_web.h"
#include "tele/scripting/tele_script_websocket.h"
#include "tele/scripting/tele_script_webview.h"
#include "tele/scripting/tele_script_worker.h"

namespace Tele::Scripting {

void AddExtensionNatives(JSContext *ctx, JSValueConst natives) {
	AddWebNatives(ctx, natives);
	AddIntlNatives(ctx, natives);
	AddWebSocketNatives(ctx, natives);
	AddDataNatives(ctx, natives);
	AddCryptoNatives(ctx, natives);
	AddFsNatives(ctx, natives);
	AddWorkerNatives(ctx, natives);
	AddSoundNatives(ctx, natives);
	AddWebviewNatives(ctx, natives);
	AddStoriesNatives(ctx, natives);
	AddGiftsNatives(ctx, natives);
	AddTeledataNatives(ctx, natives);
	AddGroupCallsNatives(ctx, natives);
	AddMediaViewerNatives(ctx, natives);
	AddChatUiNatives(ctx, natives);
	AddDialogsNatives(ctx, natives);
	AddPanelsNatives(ctx, natives);
	AddMiniAppsNatives(ctx, natives);
	AddInlineNatives(ctx, natives);
	AddAiNatives(ctx, natives);
	AddMoneyNatives(ctx, natives);
}

std::string ExtensionTypings() {
	auto result = std::string();
	result += WebTypings();
	result += IntlTypings();
	result += WebSocketTypings();
	result += DataTypings();
	result += CryptoTypings();
	result += FsTypings();
	result += WorkerTypings();
	result += SoundTypings();
	result += WebviewTypings();
	result += StoriesTypings();
	result += GiftsTypings();
	result += TeledataTypings();
	result += GroupCallsTypings();
	result += MediaViewerTypings();
	result += ChatUiTypings();
	result += DialogsTypings();
	result += PanelsTypings();
	result += MiniAppsTypings();
	result += InlineTypings();
	result += AiTypings();
	result += NavigationTypings();
	result += MoneyTypings();
	return result;
}

const std::vector<QString> &ExtensionScripts() {
	static const auto result = std::vector<QString>{
		u":/tele/scripting/web.js"_q,
		u":/tele/scripting/intl.js"_q,
		u":/tele/scripting/websocket.js"_q,
		u":/tele/scripting/data.js"_q,
		u":/tele/scripting/crypto.js"_q,
		u":/tele/scripting/fs.js"_q,
		u":/tele/scripting/worker.js"_q,
		u":/tele/scripting/sound.js"_q,
		u":/tele/scripting/webview.js"_q,
		u":/tele/scripting/stories.js"_q,
		u":/tele/scripting/gifts.js"_q,
		u":/tele/scripting/teledata.js"_q,
		u":/tele/scripting/groupcalls.js"_q,
		u":/tele/scripting/mediaviewer.js"_q,
		u":/tele/scripting/chatui.js"_q,
		u":/tele/scripting/dialogs.js"_q,
		u":/tele/scripting/panels.js"_q,
		u":/tele/scripting/miniapps.js"_q,
		u":/tele/scripting/inline.js"_q,
		u":/tele/scripting/ai.js"_q,
		u":/tele/scripting/money.js"_q,
	};
	return result;
}

} // namespace Tele::Scripting
