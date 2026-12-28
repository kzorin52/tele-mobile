#include "tele/scripting/tele_script_ai.h"
#include "tele/scripting/tele_script_app.h"
#include "tele/scripting/tele_script_box.h"
#include "tele/scripting/tele_script_buttons.h"
#include "tele/scripting/tele_script_catalog.h"
#include "tele/scripting/tele_script_chatui.h"
#include "tele/scripting/tele_script_compose.h"
#include "tele/scripting/tele_script_dialogs.h"
#include "tele/scripting/tele_script_hooks.h"
#include "tele/scripting/tele_script_inline.h"
#include "tele/scripting/tele_script_local.h"
#include "tele/scripting/tele_script_manager.h"
#include "tele/scripting/tele_script_mediaviewer.h"
#include "tele/scripting/tele_script_menus.h"
#include "tele/scripting/tele_script_menus_ui.h"
#include "tele/scripting/tele_script_messages.h"
#include "tele/scripting/tele_script_miniapps.h"
#include "tele/scripting/tele_script_panels.h"
#include "tele/scripting/tele_script_peers.h"
#include "tele/scripting/tele_script_quick.h"
#include "tele/scripting/tele_script_stories.h"
#include "tele/scripting/tele_script_typings.h"
#include "tele/scripting/tele_script_widgets.h"

#include "api/api_common.h"
#include "chat_helpers/message_field.h"
#include "data/data_peer.h"
#include "data/data_peer_values.h"
#include "data/data_types.h"
#include "history/view/history_view_element.h"
#include "main/main_session.h"
#include "settings/settings_tele.h"
#include "tele/tele_lowercase.h"
#include "translate_provider.h"
#include "ui/chat/chat_style.h"
#include "ui/rp_widget.h"
#include "window/window_session_controller.h"

#include <rpl/never.h>

namespace Tele::Scripting {
namespace {

[[nodiscard]] QString UnavailableText() {
	return Lower(u"Scripts don't run on iPhone."_q);
}

} // namespace

bool AiPremium(not_null<Main::Session*> session, AiCapability capability) {
	return session->premium();
}

bool AiPremium(not_null<PeerData*> peer, AiCapability capability) {
	return peer->session().premium();
}

rpl::producer<bool> AiPremiumValue(
		not_null<Main::Session*> session,
		AiCapability capability) {
	return Data::AmPremiumValue(session);
}

rpl::producer<bool> AiPremiumValue(
		not_null<PeerData*> peer,
		AiCapability capability) {
	return Data::AmPremiumValue(&peer->session());
}

std::unique_ptr<Ui::TranslateProvider> AiTranslateProvider(
		not_null<Main::Session*> session) {
	return nullptr;
}

std::optional<QString> ScriptWindowTitle() {
	return std::nullopt;
}

rpl::producer<> ScriptWindowTitleChanges() {
	return rpl::never<>();
}

std::optional<int> ScriptBadge() {
	return std::nullopt;
}

rpl::producer<> ScriptBadgeChanges() {
	return rpl::never<>();
}

void ShowScriptApproval(
	std::shared_ptr<Ui::Show> show,
	not_null<Main::Session*> session,
	const QString &id) {
}

void AttachButtons(
	not_null<QWidget*> parent,
	ButtonPlace place,
	Fn<void()> relayout) {
}

int ButtonsWidth(not_null<QWidget*> parent, PeerData *peer) {
	return 0;
}

int LayoutButtons(
		not_null<QWidget*> parent,
		PeerData *peer,
		int right,
		int top,
		bool shown) {
	return 0;
}

bool OpenScriptInstallLink(
		not_null<Window::SessionController*> controller,
		const QString &url) {
	controller->showToast(UnavailableText());
	return true;
}

std::unique_ptr<Ui::RpWidget> MakeChatBanners(
		not_null<QWidget*> parent,
		not_null<PeerData*> peer,
		Fn<void()> relayout) {
	return nullptr;
}

void ReportSelection(
	not_null<Ui::RpWidget*> source,
	not_null<Main::Session*> session,
	PeerData *peer,
	const std::vector<FullMsgId> &ids) {
}

void TrackComposeSurface(
	not_null<Ui::RpWidget*> owner,
	not_null<Main::Session*> session,
	ComposeSurface surface) {
}

void ComposeSurfaceChanged(not_null<Ui::RpWidget*> owner) {
}

Ui::InputField::MimeDataHook WithPasteInterceptor(
		not_null<Ui::InputField*> field,
		Fn<PeerData*()> peer,
		Ui::InputField::MimeDataHook hook) {
	return hook;
}

void TrackComposeField(
	not_null<Ui::InputField*> field,
	Fn<PeerData*()> peer) {
}

void SetupDialogs(DialogsDescriptor &&descriptor) {
}

void DialogsSearchChanged(
	not_null<QWidget*> widget,
	const QString &query,
	PeerData *inChat) {
}

void InterceptDialogsSearch(
		not_null<Main::Session*> session,
		const QString &query,
		PeerData *inChat,
		std::vector<not_null<HistoryItem*>> items,
		HistoryItem *inject,
		Fn<void(std::vector<not_null<HistoryItem*>>, HistoryItem*)> done) {
	done(std::move(items), inject);
}

bool BeforeSend(
		not_null<MTP::Instance*> instance,
		mtpRequestId requestId,
		const mtpPrime *body,
		int size,
		MTP::ShiftedDcId shiftedDcId,
		mtpRequestId afterRequestId,
		crl::time msCanWait,
		Fn<void(mtpBuffer)> deliver) {
	return false;
}

bool Held(not_null<MTP::Instance*> instance, mtpRequestId requestId) {
	return false;
}

void BeforeResult(
	not_null<MTP::Instance*> instance,
	const MTP::Response &response) {
}

bool BeforeUpdate(
		not_null<MTP::Instance*> instance,
		const MTP::Response &message,
		Fn<void(const MTP::Response&)> deliver) {
	return false;
}

bool InterceptSendMessage(
		not_null<Main::Session*> session,
		const Api::MessageToSend &message,
		std::optional<MsgId> localMessageId) {
	return false;
}

bool InterceptSendFiles(
		not_null<Main::Session*> session,
		Ui::PreparedList &list,
		SendMediaType type,
		const std::shared_ptr<SendingAlbum> &album,
		const Api::SendAction &action) {
	return false;
}

bool InterceptSendExisting(
		const Api::MessageToSend &message,
		DocumentData *document,
		PhotoData *photo,
		std::optional<MsgId> localMessageId) {
	return false;
}

bool InterceptSendInline(
		not_null<Main::Session*> session,
		not_null<UserData*> bot,
		const std::shared_ptr<InlineBots::Result> &result,
		const Api::SendAction &action,
		std::optional<MsgId> localMessageId,
		const Fn<void(bool)> &done) {
	return false;
}

bool RewritesResults(
		not_null<Main::Session*> session,
		std::string_view method) {
	return false;
}

bool InterceptDrop(
		not_null<PeerData*> peer,
		not_null<const QMimeData*> data,
		Fn<void(not_null<const QMimeData*>)> replay) {
	return false;
}

bool InterceptForward(
		not_null<Main::Session*> session,
		Data::ResolvedForwardDraft &draft,
		const Api::SendAction &action,
		FnMut<void()> &done,
		const Fn<void(const MessageIdsList&)> &sent) {
	return false;
}

bool InterceptSendRich(
		not_null<HistoryItem*> item,
		const MTPInputRichMessage &richMessage,
		const Api::SendAction &action) {
	return false;
}

void AppendScriptActions(
	not_null<Ui::PopupMenu*> menu,
	MenuKind kind,
	not_null<PeerData*> peer,
	MsgId messageId,
	const QString &text,
	MsgId topicId,
	PeerId sublistPeerId) {
}

std::vector<ScriptCommandRow> ScriptCommands(not_null<PeerData*> peer) {
	return {};
}

bool RunTypedCommand(
		not_null<PeerData*> peer,
		not_null<Ui::InputField*> field) {
	return false;
}

bool ChooseScriptCommand(
		not_null<PeerData*> peer,
		not_null<Ui::InputField*> field,
		const QString &command) {
	return false;
}

void SetupScripts(not_null<Main::Session*> session) {
}

void StartAppScripts(rpl::lifetime &lifetime) {
}

void FinishAppScripts() {
}

void AddProfileRows(
	not_null<PeerData*> peer,
	Fn<void(
		QString label,
		rpl::producer<TextWithEntities> value,
		Fn<void()> click)> add) {
}

bool InterceptLink(const QString &url, const QVariant &context) {
	return false;
}

bool InterceptNotification(const Data::ItemNotification &notification) {
	return false;
}

void FeedDeleted(
	not_null<Main::Session*> session,
	PeerId channel,
	const QVector<MTPint> &ids) {
}

QString ScriptsFolder() {
	return QString();
}

void PrepareScriptsFolder() {
}

std::vector<ScriptState> Scripts(not_null<Main::Session*> session) {
	return {};
}

void SetScriptEnabled(
	not_null<Main::Session*> session,
	const QString &id,
	bool enabled) {
}

rpl::producer<> ScriptsChanged(not_null<Main::Session*> session) {
	return rpl::never<>();
}

std::vector<ScriptLogLine> ScriptLog(
		not_null<Main::Session*> session,
		const QString &id) {
	return {};
}

rpl::producer<ScriptLogged> ScriptLogChanges(
		not_null<Main::Session*> session) {
	return rpl::never<ScriptLogged>();
}

void ReloadScript(not_null<Main::Session*> session, const QString &id) {
}

void EvaluateInScript(
		not_null<Main::Session*> session,
		const QString &target,
		const QString &code,
		Fn<void(bool, QString, QByteArray)> done) {
	done(false, UnavailableText(), {});
}

void SetupInlineScripts(InlineScriptsDescriptor &&descriptor) {
}

InlineBotQuery InlineScriptQuery(
		not_null<Ui::InputField*> field,
		InlineBotQuery query) {
	return query;
}

bool IsInlineScriptPanel(not_null<const QWidget*> inner) {
	return false;
}

bool ChooseInlineScriptResult(
		not_null<const QWidget*> inner,
		const std::shared_ptr<InlineBots::Result> &result,
		const Api::SendOptions &options) {
	return false;
}

QString InlineEmptyText(
		not_null<const QWidget*> inner,
		const QString &fallback) {
	return fallback;
}

bool IsScriptLocal(not_null<const HistoryItem*> item) {
	return false;
}

void DrawElement(
		QPainter &p,
		not_null<const HistoryView::Element*> view,
		const Ui::ChatPaintContext &context) {
	view->draw(p, context);
}

void ShowScriptsManager(not_null<Window::SessionController*> controller) {
	controller->showToast(UnavailableText());
}

void MediaViewerShown(
	Main::Session *session,
	HistoryItem *item,
	PhotoData *photo,
	DocumentData *document) {
}

void MediaViewerHidden() {
}

void AddMediaActions(
	const Ui::Menu::MenuCallback &addAction,
	HistoryItem *item) {
}

std::vector<AppMenuItem> ScriptMainMenuItems(Main::Session *session) {
	return {};
}

std::vector<AppMenuItem> ScriptTrayMenuItems() {
	return {};
}

void AddScriptMainMenuItems(
	not_null<Ui::VerticalLayout*> menu,
	not_null<Window::SessionController*> controller,
	Fn<void()> close) {
}

rpl::producer<> ScriptTrayMenuChanges() {
	return rpl::never<>();
}

void FillScriptTrayMenu(Platform::Tray &tray) {
}

void MessageArrived(
	not_null<HistoryItem*> item,
	const MTPMessage &message,
	bool fresh) {
}

void MessageApplied(
	not_null<Main::Session*> session,
	const MTPMessage &message) {
}

void ShortSentArrived(
	not_null<HistoryItem*> item,
	const MTPDupdateShortSentMessage &data) {
}

TextWithEntities DecoratedText(
		not_null<const HistoryItem*> item,
		TextWithEntities text) {
	return text;
}

bool DecoratedHidden(not_null<const HistoryItem*> item) {
	return false;
}

QString DecoratedBadge(not_null<const HistoryItem*> item, QString author) {
	return author;
}

bool HasDecorationButtons(not_null<const HistoryItem*> item) {
	return false;
}

void AppendDecorationButtons(
	not_null<const HistoryItem*> item,
	not_null<ReplyKeyboard*> keyboard) {
}

void WebAppShown(
	not_null<InlineBots::WebViewInstance*> instance,
	not_null<Ui::BotWebView::Panel*> panel,
	const InlineBots::WebViewResultData &result) {
}

void WebAppEvent(
	not_null<InlineBots::WebViewInstance*> instance,
	const QString &name,
	const QJsonObject &data) {
}

void WebAppClosed(not_null<InlineBots::WebViewInstance*> instance) {
}

rpl::producer<> PanelSetsChanged() {
	return rpl::never<>();
}

std::vector<not_null<Data::StickersSet*>> PanelStickerSets(
		not_null<Main::Session*> session) {
	return {};
}

std::vector<not_null<Data::StickersSet*>> PanelEmojiSets(
		not_null<Main::Session*> session) {
	return {};
}

bool IsPanelSet(uint64 setId) {
	return false;
}

bool PanelStickerChosen(
		std::shared_ptr<ChatHelpers::Show> show,
		uint64 setId,
		not_null<DocumentData*> document,
		Fn<void(not_null<DocumentData*>)> send) {
	return false;
}

void SearchPanelGifs(not_null<Main::Session*> session, const QString &query) {
}

rpl::producer<QString> PanelGifsUpdated(not_null<Main::Session*> session) {
	return rpl::never<QString>();
}

std::vector<std::shared_ptr<InlineBots::Result>> PanelGifResults(
		not_null<Main::Session*> session,
		const QString &query) {
	return {};
}

bool IsPanelGif(const InlineBots::Result *result) {
	return false;
}

bool PanelGifChosen(
		std::shared_ptr<ChatHelpers::Show> show,
		const InlineBots::Result *result,
		Fn<void(not_null<DocumentData*>)> send) {
	return false;
}

QString OverrideName(not_null<PeerData*> peer, const QString &name) {
	return name;
}

bool OverrideFlag(not_null<PeerData*> peer, PeerFlag flag, bool real) {
	return real;
}

void OverrideBotVerify(
	not_null<PeerData*> peer,
	Ui::BotVerifyDetails &details) {
}

EmojiStatusId OverrideEmojiStatus(
		not_null<PeerData*> peer,
		EmojiStatusId real) {
	return real;
}

uint8 OverrideColor(not_null<PeerData*> peer, uint8 real) {
	return real;
}

bool HiddenInList(not_null<const PeerData*> peer) {
	return false;
}

QString ListLabel(const PeerData *peer) {
	return QString();
}

QString ListPreview(const PeerData *peer) {
	return QString();
}

std::vector<QuickAction> ScriptQuickActions(not_null<HistoryItem*> item) {
	return {};
}

rpl::producer<> ScriptQuickActionsChanges() {
	return rpl::never<>();
}

void AddStoryActions(
	const Ui::Menu::MenuCallback &addAction,
	Data::Story *story) {
}

bool InterceptStoryView(
		not_null<Main::Session*> session,
		FullStoryId id,
		bool viewed) {
	return false;
}

const QByteArray &Typings() {
	static const auto result = QByteArray();
	return result;
}

void FenceFromScripts(not_null<QWidget*> widget) {
}

} // namespace Tele::Scripting

namespace Settings {

void AddScriptSettingsButtons(Builder::SectionBuilder &builder) {
}

} // namespace Settings
