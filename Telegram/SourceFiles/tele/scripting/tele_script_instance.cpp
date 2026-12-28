#include "tele/scripting/tele_script_instance.h"

#include "tele/scripting/tele_script_local.h"
#include "tele/scripting/tele_script_messages.h"
#include "tele/scripting/tele_script_peers.h"

#include "api/api_text_entities.h"
#include "base/random.h"
#include "core/click_handler_types.h"
#include "data/data_peer.h"
#include "core/application.h"
#include "core/core_settings.h"
#include "core/core_settings_proxy.h"
#include "core/file_utilities.h"
#include "calls/calls_call.h"
#include "calls/calls_instance.h"
#include "data/data_audio_msg_id.h"
#include "data/data_chat_filters.h"
#include "main/main_account.h"
#include "main/main_domain.h"
#include "media/audio/media_audio.h"
#include "media/player/media_player_instance.h"
#include "window/themes/window_theme.h"
#include "window/window_controller.h"
#include "tele/scripting/tele_script_icons.h"
#include "tele/scripting/tele_script_app.h"
#include "tele/scripting/tele_script_menus.h"
#include "tele/scripting/tele_script_extensions.h"
#include "tele/scripting/tele_script_gifts.h"
#include "tele/scripting/tele_script_native.h"
#include "tele/scripting/tele_script_quick.h"
#include "tele/scripting/tele_script_section.h"
#include "tele/scripting/tele_script_widgets.h"
#include "ui/wrap/vertical_layout.h"
#include "mtproto/facade.h"
#include "mtproto/mtp_instance.h"
#include "data/data_drafts.h"
#include "data/data_folder.h"
#include "data/data_forum_topic.h"
#include "data/data_saved_sublist.h"
#include "tele/scripting/tele_script_navigation.h"
#include "dialogs/dialogs_indexed_list.h"
#include "dialogs/dialogs_main_list.h"
#include "dialogs/dialogs_row.h"
#include "history/history_item.h"
#include "history/history_unread_things.h"
#include "tele/tele_download_cleanup.h"
#include "tele/tele_download_folders.h"
#include "tele/tele_bookmarks.h"
#include "tele/tele_ghost.h"
#include "tele/tele_ignored.h"
#include "tele/tele_local_names.h"
#include "tele/tele_settings_io.h"
#include "apiwrap.h"
#include "base/unixtime.h"
#include "data/data_document.h"
#include "data/data_document_media.h"
#include "data/data_file_origin.h"
#include "data/data_histories.h"
#include "data/data_photo.h"
#include "data/data_photo_media.h"
#include "storage/file_download.h"
#include "storage/file_upload.h"
#include "storage/localimageloader.h"
#include "data/data_session.h"
#include "history/history.h"
#include "data/data_user.h"
#include "main/main_session.h"
#include "base/call_delayed.h"
#include "ui/boxes/confirm_box.h"
#include "ui/text/format_values.h"
#include "tele/tele_flood_wait.h"
#include "tele/tele_online_notify.h"
#include "ui/basic_click_handlers.h"
#include "ui/text/text_html_tags.h"
#include "ui/widgets/fields/input_field.h"
#include "mainwindow.h"
#include "settings/sections/settings_active_sessions.h"
#include "settings/sections/settings_advanced.h"
#include "settings/sections/settings_blocked_peers.h"
#include "settings/sections/settings_calls.h"
#include "settings/sections/settings_chat.h"
#include "settings/sections/settings_folders.h"
#include "settings/sections/settings_information.h"
#include "settings/sections/settings_main.h"
#include "settings/sections/settings_notifications.h"
#include "settings/sections/settings_premium.h"
#include "settings/sections/settings_privacy_security.h"
#include "settings/sections/settings_shortcuts.h"
#include "settings/settings_tele.h"
#include "tele/scripting/tele_script_buttons.h"
#include "tele/scripting/tele_script_compose.h"
#include "tele/scripting/tele_script_fs.h"
#include "tele/scripting/tele_script_pause.h"
#include "base/platform/base_platform_info.h"
#include "tele/tele_notices.h"
#include "ui/toast/toast.h"
#include "window/window_session_controller.h"
#include "styles/style_widgets.h"
#include "tele/scripting/tele_script_hooks.h"
#include "tele/scripting/tele_script_tl.h"
#include "tele/scripting/tele_script_ui.h"
#include "tele/tele_menu_registry.h"
#include "tele/tele_lowercase.h"
#include "tele/tele_raw_request.h"
#include "tele/tele_tl_runtime.h"

#include <crl/crl_async.h>

#include <QtCore/QDateTime>
#include <QtWidgets/QApplication>
#include <QtCore/QFileInfo>
#include <QtCore/QRegularExpression>
#include <QShortcut>
#include <QtGui/QClipboard>
#include <QtGui/QGuiApplication>
#include <QtNetwork/QNetworkAccessManager>
#include <QtNetwork/QNetworkReply>
#include <QtNetwork/QNetworkRequest>

namespace Tele::Scripting {
namespace {

constexpr auto kWakeBeat = crl::time(5000);
constexpr auto kWakeGap = crl::time(30000);
constexpr auto kStartBudget = crl::time(500);
constexpr auto kSetupBudget = crl::time(2000);
constexpr auto kMiddlewareBudget = crl::time(10000);
constexpr auto kUpdateBudget = crl::time(2000);
constexpr auto kTransferTimeout = crl::time(120000);
constexpr auto kSlowestBytesPerMs = int64(50);
constexpr auto kSendBudget = crl::time(60000);
constexpr auto kCommandBudget = crl::time(60000);
constexpr auto kListenerBudget = crl::time(200);
constexpr auto kCleanupBudget = crl::time(
	::Platform::IsMobile() ? 200 : 500);
constexpr auto kStopBudget = crl::time(400);
constexpr auto kRpcErrorId = std::uint32_t(0x2144ca19U);
constexpr auto kMaxFailures = 5;
constexpr auto kChannelShift = std::int64_t(1000000000000);
constexpr auto kMaxKeyLength = 256;
constexpr auto kFloodSleep = 10;
constexpr auto kReplBudget = crl::time(
	::Platform::IsMobile() ? 1000 : 5000);
constexpr auto kWindowsTime = crl::time(30000);
constexpr auto kMaxWindows = 8;
constexpr auto kMaxShownName = 80;
constexpr auto kLogTime = crl::time(10000);
constexpr auto kMaxLogged = 64 * 1024;
constexpr auto kScriptNotificationId = MsgId(SpecialMsgIdShift + 1025);

enum StorageAction {
	kStorageGet,
	kStorageSet,
	kStorageHas,
	kStorageDelete,
	kStorageKeys,
	kStorageClear,
};

enum UiAction {
	kUiToast,
	kUiNotify,
	kUiOpen,
	kUiNotice,
};

constexpr auto kUnwrap = R"js((() => {
	const peers = (u) => ({ users: u.users ?? [], chats: u.chats ?? [] });
	const none = () => ({ users: [], chats: [] });
	const messages = (list, type, p) => (list ?? []).map(
		(message) => [{ _: type, message, pts: 0, ptsCount: 0 }, p]);
	return (u) => {
		switch (u?._) {
		case 'updates':
		case 'updatesCombined': {
			const p = peers(u);
			return u.updates.map((update) => [update, p]);
		}
		case 'updateShort':
			return [[u.update, none()]];
		case 'updateShortMessage':
		case 'updateShortChatMessage':
		case 'updateShortSentMessage':
			return [[u, none()]];
		case 'updates.difference':
		case 'updates.differenceSlice': {
			const p = peers(u);
			return [
				...messages(u.newMessages, 'updateNewMessage', p),
				...(u.otherUpdates ?? []).map((update) => [update, p]),
			];
		}
		case 'updates.channelDifference': {
			const p = peers(u);
			return [
				...messages(u.newMessages, 'updateNewChannelMessage', p),
				...(u.otherUpdates ?? []).map((update) => [update, p]),
			];
		}
		}
		return [];
	};
})())js";

[[nodiscard]] bool HasProperty(
		JSContext *ctx,
		JSValueConst object,
		const char *name) {
	auto value = JS_GetPropertyStr(ctx, object, name);
	const auto result = !JS_IsUndefined(value);
	JS_FreeValue(ctx, value);
	return result;
}

[[nodiscard]] JSValue CallGlobal(
		JSContext *ctx,
		const char *name,
		std::span<JSValueConst> args) {
	auto global = JS_GetGlobalObject(ctx);
	auto function = JS_GetPropertyStr(ctx, global, name);
	JS_FreeValue(ctx, global);
	auto result = JS_Call(
		ctx,
		function,
		JS_UNDEFINED,
		int(args.size()),
		const_cast<JSValue*>(args.data()));
	JS_FreeValue(ctx, function);
	return result;
}

[[nodiscard]] QByteArray Tree(JSContext *ctx, JSValueConst value) {
	if (JS_IsUncatchableError(value)) {
		return QByteArray();
	}
	JSValueConst args[] = { value };
	auto json = CallGlobal(ctx, "__teleTree", args);
	if (JS_IsException(json)) {
		JS_FreeValue(ctx, JS_GetException(ctx));
		return QByteArray();
	}
	const auto text = ToStd(ctx, json);
	JS_FreeValue(ctx, json);
	return QByteArray::fromStdString(text);
}

[[nodiscard]] JSValue MakeTypeError(JSContext *ctx, const QString &text) {
	JS_ThrowTypeError(ctx, "%s", text.toUtf8().constData());
	return JS_GetException(ctx);
}

[[nodiscard]] std::string_view Bytes(const mtpBuffer &buffer) {
	return std::string_view(
		reinterpret_cast<const char*>(buffer.constData()),
		std::size_t(buffer.size()) * sizeof(mtpPrime));
}

[[nodiscard]] std::optional<std::uint64_t> BigField(
		JSContext *ctx,
		JSValueConst object,
		const char *name) {
	auto value = JS_GetPropertyStr(ctx, object, name);
	auto result = std::optional<std::uint64_t>();
	if (JS_IsBigInt(value)) {
		auto number = std::int64_t();
		JS_ToBigInt64(ctx, &number, value);
		result = std::uint64_t(number);
	}
	JS_FreeValue(ctx, value);
	return result;
}

[[nodiscard]] std::optional<PeerId> PeerFromValue(
		JSContext *ctx,
		JSValueConst value,
		PeerId self) {
	if (JS_IsBigInt(value) || JS_IsNumber(value)) {
		auto id = std::int64_t();
		if (JS_IsBigInt(value)) {
			JS_ToBigInt64(ctx, &id, value);
		} else {
			auto number = 0.;
			JS_ToFloat64(ctx, &number, value);
			if (number != std::floor(number)) {
				return std::nullopt;
			}
			id = std::int64_t(number);
		}
		if (id > 0) {
			return peerFromUser(UserId(std::uint64_t(id)));
		} else if (id <= -kChannelShift) {
			return peerFromChannel(ChannelId(std::uint64_t(-id - kChannelShift)));
		} else if (id < 0) {
			return peerFromChat(ChatId(std::uint64_t(-id)));
		}
		return std::nullopt;
	} else if (!JS_IsObject(value)) {
		return std::nullopt;
	}
	auto name = JS_GetPropertyStr(ctx, value, "_");
	const auto type = ToStd(ctx, name);
	JS_FreeValue(ctx, name);
	if (type == "inputPeerSelf" || type == "inputUserSelf") {
		return self;
	} else if (const auto user = BigField(ctx, value, "userId")) {
		return peerFromUser(UserId(*user));
	} else if (const auto chat = BigField(ctx, value, "chatId")) {
		return peerFromChat(ChatId(*chat));
	} else if (const auto channel = BigField(ctx, value, "channelId")) {
		return peerFromChannel(ChannelId(*channel));
	}
	return std::nullopt;
}

[[nodiscard]] Window::SessionController *WindowOf(Main::Session *session) {
	if (!session) {
		const auto window = Core::App().activePrimaryWindow();
		return window ? window->sessionController() : nullptr;
	}
	auto result = (Window::SessionController*)nullptr;
	for (const auto &window : session->windows()) {
		if (window->isPrimary()) {
			return window;
		} else if (!result) {
			result = window;
		}
	}
	return result;
}

[[nodiscard]] Main::Account *ActiveAccount() {
	auto result = (Main::Account*)nullptr;
	auto lifetime = rpl::lifetime();
	Core::App().domain().activeValue(
	) | rpl::take(1) | rpl::on_next([&](Main::Account *account) {
		result = account;
	}, lifetime);
	return result;
}

[[nodiscard]] Window::Controller *ToastWindow(Main::Session *session) {
	if (!session) {
		return Core::App().activePrimaryWindow();
	}
	const auto window = WindowOf(session);
	return window ? &window->window() : nullptr;
}

void AppendTextWithTags(TextWithTags &to, const TextWithTags &from) {
	const auto shift = int(to.text.size());
	to.text.append(from.text);
	for (auto tag : from.tags) {
		tag.offset += shift;
		to.tags.push_back(tag);
	}
}

[[nodiscard]] TextWithTags ExtractMarkdownLinks(const QString &text) {
	static const auto expression = QRegularExpression(
		uR"(\[([^\[\]\n]+)\]\(([^()\s]+)\))"_q);
	auto result = TextWithTags();
	auto from = 0;
	auto iterator = expression.globalMatch(text);
	while (iterator.hasNext()) {
		const auto match = iterator.next();
		const auto url = match.captured(2);
		if (!Ui::InputField::IsValidMarkdownLink(url)) {
			continue;
		}
		const auto label = match.captured(1);
		result.text.append(text.mid(from, match.capturedStart() - from));
		result.tags.push_back({
			int(result.text.size()),
			int(label.size()),
			url,
		});
		result.text.append(label);
		from = match.capturedEnd();
	}
	result.text.append(text.mid(from));
	return result;
}

[[nodiscard]] TextWithTags ApplyMarkdown(const QString &text) {
	auto field = Ui::InputField(
		nullptr,
		st::defaultInputField,
		Ui::InputField::Mode::MultiLine,
		rpl::single(QString()),
		QString());
	field.setMarkdownReplacesEnabled(true);
	field.setTextWithTags(ExtractMarkdownLinks(text));
	return field.getTextWithAppliedMarkdown();
}

void FeedPeers(
		not_null<Main::Session*> session,
		const QByteArray &bytes,
		std::string_view type) {
	auto users = QVector<MTPUser>();
	auto chats = QVector<MTPChat>();
	ForEachObject(
		std::string_view(bytes.constData(), bytes.size()),
		type,
		[&](std::string_view kind, std::string_view span) {
			auto from = reinterpret_cast<const mtpPrime*>(span.data());
			const auto end = from + (span.size() / sizeof(mtpPrime));
			if (kind == "User") {
				auto user = MTPUser();
				if (user.read(from, end)) {
					users.push_back(user);
				}
			} else {
				auto chat = MTPChat();
				if (chat.read(from, end)) {
					chats.push_back(chat);
				}
			}
		});
	if (!users.isEmpty()) {
		session->data().processUsers(MTP_vector<MTPUser>(std::move(users)));
	}
	if (!chats.isEmpty()) {
		session->data().processChats(MTP_vector<MTPChat>(std::move(chats)));
	}
}

[[nodiscard]] std::int64_t MarkedId(PeerId id) {
	return peerIsUser(id)
		? std::int64_t(peerToUser(id).bare)
		: peerIsChat(id)
		? -std::int64_t(peerToChat(id).bare)
		: (-kChannelShift - std::int64_t(peerToChannel(id).bare));
}

[[nodiscard]] std::vector<int> IndexesProperty(
		JSContext *ctx,
		JSValueConst object,
		const char *name) {
	auto value = JS_GetPropertyStr(ctx, object, name);
	auto result = std::vector<int>();
	auto length = std::int64_t();
	if (JS_IsNumber(value)) {
		auto index = 0;
		JS_ToInt32(ctx, &index, value);
		result.push_back(index);
	} else if (JS_IsArray(value) && JS_GetLength(ctx, value, &length) >= 0) {
		for (auto i = std::int64_t(); i != length; ++i) {
			auto item = JS_GetPropertyUint32(ctx, value, std::uint32_t(i));
			auto index = 0;
			JS_ToInt32(ctx, &index, item);
			JS_FreeValue(ctx, item);
			result.push_back(index);
		}
	}
	JS_FreeValue(ctx, value);
	return result;
}


const auto kActionMenus = std::array<MenuKind, 4>{
	MenuKind::Message,
	MenuKind::Chat,
	MenuKind::ChatRow,
	MenuKind::Profile,
};

[[nodiscard]] std::map<QString, int> &ActionReferences() {
	static auto result = std::map<QString, int>();
	return result;
}

void ReferenceAction(
		int menu,
		const QString &key,
		const QString &text,
		const style::icon *icon) {
	++ActionReferences()[key];
	SetScriptMenuItem(kActionMenus[menu], key, text, true, icon);
}

void UnreferenceAction(int menu, const QString &key, const QString &text) {
	auto &references = ActionReferences();
	const auto i = references.find(key);
	if (i == end(references) || --i->second > 0) {
		return;
	}
	references.erase(i);
	SetScriptMenuItem(kActionMenus[menu], key, text, false);
}

[[nodiscard]] QString MenuKeyPart(const QString &text) {
	auto result = QString();
	for (const auto ch : text.toLower()) {
		const auto plain = (ch >= 'a' && ch <= 'z')
			|| (ch >= '0' && ch <= '9')
			|| (ch == '_');
		result += plain ? ch : QChar('_');
	}
	return result;
}

[[nodiscard]] int NextRegistrationId() {
	static auto id = 0;
	return ++id;
}

JSValue ThrowTooManyWindows(JSContext *ctx) {
	return ThrowTeleError(
		ctx,
		"quota-exceeded",
		u"the script opens too many windows"_q);
}

void ConfirmScriptSave(
		std::shared_ptr<Ui::Show> show,
		const QString &script,
		const QString &name,
		int64 size,
		Fn<void()> save,
		Fn<void()> cancel) {
	show->show(Ui::MakeConfirmBox({
		.text = Lower(u"Script %1 wants to save a file: %2, %3."_q).arg(
			script,
			name.isEmpty() ? Lower(u"no name"_q) : name.left(kMaxShownName),
			Ui::FormatSizeText(size)),
		.confirmed = [=](Fn<void()> close) {
			close();
			save();
		},
		.cancelled = [=](Fn<void()> close) {
			close();
			cancel();
		},
		.confirmText = Lower(u"Save"_q),
	}));
}

} // namespace

Instance::Instance(
	Main::Session *session,
	ScriptFile file,
	not_null<ScriptStorage*> storage,
	not_null<ScriptStorage*> localStorage,
	Fn<void(LogLevel, QString, QString, QByteArray)> output,
	Fn<void(TurnedOff)> failed)
: _session(session)
, _file(std::move(file))
, _output(std::move(output))
, _failed(std::move(failed))
, _storage(storage)
, _local(session
	? std::make_unique<LocalMessages>(session, localStorage)
	: nullptr)
, _name(_file.id) {
	if (session) {
		_api.emplace(&session->mtp());
	}
	ScriptsResumed() | rpl::on_next([=] {
		resume();
	}, _resumedLifetime);
}

Instance::~Instance() {
	if (const auto detach = base::take(_detach)) {
		detach();
	}
	stop();
}

bool Instance::app() const {
	return !_session;
}

void Instance::setGuardKey(uint64 key) {
	_guardKey = key;
}

std::optional<StripRequest> Instance::waiting() const {
	return _engine ? _engine->waiting() : std::nullopt;
}

void Instance::setDetach(Fn<void()> detach) {
	_detach = std::move(detach);
}

std::unique_ptr<Instance> Instance::makeAccountView(
		not_null<Main::Session*> session,
		not_null<ScriptStorage*> storage,
		not_null<ScriptStorage*> localStorage) {
	if (!_engine || !app()) {
		return nullptr;
	}
	auto result = std::make_unique<Instance>(
		session,
		_file,
		storage,
		localStorage,
		_output,
		_failed);
	return result->attach(this) ? std::move(result) : nullptr;
}

bool Instance::attach(not_null<Instance*> app) {
	_app = base::make_weak(app.get());
	_engine = std::make_unique<Engine>(
		app->_engine.get(),
		[=](LogLevel level, QString text, QByteArray values) {
			log(level, std::move(text), std::move(values));
		});
	startEngine();
	const auto ctx = _engine->ctx();
	_unwrap = JS_Eval(
		ctx,
		kUnwrap,
		std::strlen(kUnwrap),
		"<tele>",
		JS_EVAL_TYPE_GLOBAL);
	if (JS_IsException(_unwrap)) {
		_unwrap = JS_UNDEFINED;
		_engine->report(u"starting"_q);
		return false;
	}
	_name = app->_name;
	_meta = app->_meta;
	_permissions = app->_permissions;
	_local->restore();
	_engine->unbudgeted([&] {
		_tg = makeTg();
	});
	_started = true;
	return true;
}

JSValue Instance::accountTg(not_null<Main::Session*> session) {
	if (_stopping) {
		return JS_NULL;
	}
	const auto ctx = _engine->ctx();
	auto i = ranges::find(_accountViews, session, &AccountView::session);
	if (i == end(_accountViews)) {
		const auto weak = base::make_weak(this);
		auto view = AttachAppScript(session, this, [=] {
			if (const auto strong = weak.get()) {
				strong->dropAccount(session);
			}
		});
		if (!view) {
			return JS_NULL;
		}
		_accountViews.push_back({
			.session = session,
			.instance = std::move(view),
		});
		i = end(_accountViews) - 1;
	}
	return JS_DupValue(ctx, i->instance->_tg);
}

void Instance::dropAccount(not_null<Main::Session*> session) {
	const auto i = ranges::find(_accountViews, session, &AccountView::session);
	if (i == end(_accountViews)) {
		return;
	}
	auto view = std::move(i->instance);
	_accountViews.erase(i);
	auto rejects = view->takeRejects();
	view = nullptr;
	if (!rejects.empty()) {
		_orphanedRejects.insert(
			end(_orphanedRejects),
			begin(rejects),
			end(rejects));
		crl::on_main(this, [=] {
			rejectOrphans();
		});
	}
}

std::vector<JSValue> Instance::takeRejects() {
	auto result = std::vector<JSValue>();
	if (!_engine) {
		return result;
	}
	const auto ctx = _engine->ctx();
	for (auto &[key, call] : base::take(_calls)) {
		JS_FreeValue(ctx, call.resolve);
		result.push_back(call.reject);
	}
	return result;
}

void Instance::rejectOrphans() {
	if (!_engine) {
		return;
	}
	const auto ctx = _engine->ctx();
	for (const auto reject : base::take(_orphanedRejects)) {
		auto error = MakeTeleError(
			ctx,
			"stopped",
			u"the account logged out"_q);
		JSValueConst args[] = { error };
		JS_FreeValue(
			ctx,
			_engine->call(
				reject,
				JS_UNDEFINED,
				args,
				kListenerBudget,
				u"tg.account"_q));
		JS_FreeValue(ctx, error);
		JS_FreeValue(ctx, reject);
	}
	_engine->drain();
}

Instance::AccountsSnapshot Instance::snapshotAccounts() const {
	auto result = AccountsSnapshot();
	auto &domain = Core::App().domain();
	if (!domain.started()) {
		return result;
	}
	for (const auto &[index, owned] : domain.accounts()) {
		if (owned->sessionExists()) {
			result.ids.push_back(MarkedId(owned->session().userPeerId()));
		}
	}
	const auto active = ActiveAccount();
	if (active && active->sessionExists()) {
		result.active = MarkedId(active->session().userPeerId());
	}
	return result;
}

void Instance::watchAccounts() {
	if (_watchingAccounts) {
		return;
	}
	_watchingAccounts = true;
	_accounts = snapshotAccounts();
	ScriptAccountsChanges(
	) | rpl::on_next([=] {
		crl::on_main(this, [=] {
			checkAccounts();
		});
	}, _accountsLifetime);
}

void Instance::checkAccounts() {
	if (!_engine) {
		return;
	}
	auto now = snapshotAccounts();
	auto events = std::vector<std::pair<const char*, std::int64_t>>();
	for (const auto id : _accounts.ids) {
		if (!ranges::contains(now.ids, id)) {
			events.emplace_back("removed", id);
		}
	}
	for (const auto id : now.ids) {
		if (!ranges::contains(_accounts.ids, id)) {
			events.emplace_back("added", id);
		}
	}
	if (now.active && now.active != _accounts.active) {
		events.emplace_back("switched", now.active);
	}
	_accounts = std::move(now);
	for (const auto &[type, id] : events) {
		if (!_engine) {
			return;
		}
		const auto ctx = _engine->ctx();
		auto payload = JS_NewObject(ctx);
		JS_SetPropertyStr(ctx, payload, "type", JS_NewString(ctx, type));
		JS_SetPropertyStr(ctx, payload, "id", JS_NewBigInt64(ctx, id));
		callRegistered(Kind::Accounts, payload, u"accounts.onChange"_q);
	}
}

JSValue Instance::TgAccounts(
		JSContext *ctx,
		JSValueConst self,
		int argc,
		JSValueConst *argv,
		int magic) {
	const auto instance = Permitted(
		ctx,
		Capability::Accounts,
		std::string_view(),
		magic ? "tg.accounts.onChange" : "tg.account");
	if (!instance) {
		return JS_EXCEPTION;
	} else if (magic) {
		if (argc < 1 || !JS_IsFunction(ctx, argv[0])) {
			return JS_ThrowTypeError(ctx, "tg.accounts.onChange(function)");
		}
		const auto id = NextRegistrationId();
		instance->_registrations.emplace(id, Registration{
			.kind = Kind::Accounts,
			.fn = JS_DupValue(ctx, argv[0]),
		});
		instance->watchAccounts();
		return instance->disposer(id);
	} else if (!instance->app()) {
		return ThrowTeleError(
			ctx,
			"unsupported",
			u"tg.account is for app scripts"_q);
	}
	const auto value = (argc > 0) ? argv[0] : JS_UNDEFINED;
	auto id = std::int64_t();
	auto number = 0.;
	if (JS_IsBigInt(value)) {
		if (JS_ToBigInt64(ctx, &id, value) < 0) {
			return JS_EXCEPTION;
		}
	} else if (JS_IsNumber(value)
		&& !JS_ToFloat64(ctx, &number, value)
		&& std::isfinite(number)
		&& std::trunc(number) == number) {
		id = std::int64_t(number);
	} else {
		return JS_ThrowTypeError(
			ctx,
			"tg.account needs an account id from tg.accounts.list()");
	}
	for (const auto &[index, owned] : Core::App().domain().accounts()) {
		if (owned->sessionExists()
			&& MarkedId(owned->session().userPeerId()) == id) {
			return instance->accountTg(&owned->session());
		}
	}
	return JS_NULL;
}

Instance *Instance::From(JSContext *ctx) {
	const auto engine = EngineOf(ctx);
	return engine ? static_cast<Instance*>(engine->owner()) : nullptr;
}

const ScriptFile &Instance::file() const {
	return _file;
}

QString Instance::name() const {
	return _name;
}

bool Instance::overran() const {
	return _engine && _engine->overran();
}

QString Instance::error() const {
	return _error;
}

std::vector<QString> Instance::files() const {
	return _engine ? _engine->files() : std::vector<QString>();
}

HookTimings Instance::timings() const {
	return _engine ? _engine->timings() : HookTimings();
}

void Instance::log(LogLevel level, QString text, QByteArray values) {
	if constexpr (::Platform::IsMobile()) {
		const auto now = crl::now();
		if (now - _loggedFrom > kLogTime) {
			_loggedFrom = now;
			_logged = 0;
		} else if (_logged > kMaxLogged) {
			return;
		}
		_logged += int(text.size()) + 1;
		if (_logged > kMaxLogged) {
			text = u"logs too much, skipping some of its lines"_q;
			values = QByteArray();
		}
	}
	LOG(("%1").arg(u"script %1: %2"_q.arg(_name, text)));
	if (_output) {
		_output(level, _name, text, std::move(values));
	}
}

bool Instance::load() {
	_engine = std::make_unique<Engine>(
		_file.entry,
		_file.root,
		[=](LogLevel level, QString text, QByteArray values) {
			log(level, std::move(text), std::move(values));
		});
	startEngine();
	const auto ctx = _engine->ctx();
	_unwrap = JS_Eval(
		ctx,
		kUnwrap,
		std::strlen(kUnwrap),
		"<tele>",
		JS_EVAL_TYPE_GLOBAL);
	if (JS_IsException(_unwrap)) {
		_unwrap = JS_UNDEFINED;
		_engine->report(u"starting"_q);
		_error = _engine->lastError();
		return false;
	}
	auto failure = QString();
	_engine->setGuardKey(_guardKey);
	if constexpr (::Platform::IsMobile()) {
		_engine->limitStart(kStartBudget);
	}
	_definition = _engine->load(failure);
	if (!failure.isEmpty()) {
		_error = failure;
		return false;
	} else if (!JS_IsObject(_definition)) {
		_error = u"the default export isn't defineScript({ ... })"_q;
		return false;
	}
	auto name = JS_GetPropertyStr(ctx, _definition, "name");
	const auto names = ReadLocalized(ctx, name);
	if (JS_IsString(name)) {
		_name = FromStd(ToStd(ctx, name));
	} else if (names) {
		_name = PickLocalized(*names, _name);
	}
	JS_FreeValue(ctx, name);
	auto description = JS_GetPropertyStr(ctx, _definition, "description");
	const auto descriptions = ReadLocalized(ctx, description);
	JS_FreeValue(ctx, description);
	_meta = ScriptMeta{
		.version = StringProperty(ctx, _definition, "version"),
		.description = (descriptions
			? PickLocalized(*descriptions, QString())
			: StringProperty(ctx, _definition, "description")),
		.author = StringProperty(ctx, _definition, "author"),
		.icon = StringProperty(ctx, _definition, "icon"),
		.homepage = StringProperty(ctx, _definition, "homepage"),
		.names = names.value_or(LocalizedText()),
		.descriptions = descriptions.value_or(LocalizedText()),
	};
	auto scope = JS_GetPropertyStr(ctx, _definition, "scope");
	const auto scopeName = JS_IsUndefined(scope)
		? std::string("account")
		: JS_IsString(scope)
		? ToStd(ctx, scope)
		: std::string();
	JS_FreeValue(ctx, scope);
	if (scopeName != "account" && scopeName != "app") {
		_error = u"scope is 'account' or 'app'"_q;
		return false;
	}
	_meta.app = (scopeName == "app");
	if (_meta.app != app()) {
		_error = _meta.app
			? u"write scope: 'app' as a string in defineScript({ ... })"_q
			: u"scope isn't 'app' any more, reload the script"_q;
		return false;
	}
	auto required = JS_GetPropertyStr(ctx, _definition, "requires");
	if (JS_IsObject(required)) {
		auto tele = JS_GetPropertyStr(ctx, required, "tele");
		auto number = 0.;
		if (JS_IsNumber(tele) && !JS_ToFloat64(ctx, &number, tele)) {
			_meta.tele = int(std::clamp(number, 0., 1e9));
		}
		JS_FreeValue(ctx, tele);
	}
	const auto requiredValid = JS_IsUndefined(required)
		|| JS_IsObject(required);
	JS_FreeValue(ctx, required);
	const auto unmet = TeleRequirementError(_meta.tele);
	if (!requiredValid) {
		_error = u"requires is { tele: <release number> }"_q;
		return false;
	} else if (!unmet.isEmpty()) {
		_error = unmet;
		return false;
	}
	if (HasProperty(ctx, _definition, "permissions")) {
		_error = u"'permissions' is now 'grants'"_q;
		return false;
	}
	auto declared = JS_GetPropertyStr(ctx, _definition, "grants");
	auto list = QStringList();
	auto valid = JS_IsUndefined(declared);
	auto length = std::int64_t();
	if (JS_IsArray(declared) && JS_GetLength(ctx, declared, &length) >= 0) {
		valid = true;
		for (auto i = std::int64_t(); i != length; ++i) {
			auto item = JS_GetPropertyUint32(ctx, declared, std::uint32_t(i));
			if (JS_IsString(item)) {
				list.push_back(FromStd(ToStd(ctx, item)));
			} else {
				valid = false;
			}
			JS_FreeValue(ctx, item);
		}
	}
	JS_FreeValue(ctx, declared);
	if (!valid) {
		_error = u"grants must be an array of strings"_q;
		return false;
	}
	auto error = QString();
	auto warnings = QStringList();
	_permissions = Permissions::Parse(list, error, &warnings);
	if (!error.isEmpty()) {
		_error = error;
		return false;
	}
	for (const auto &warning : warnings) {
		log(LogLevel::Warning, warning);
	}
	return true;
}

void Instance::startScratch() {
	_name = u"REPL"_q;
	_engine = std::make_unique<Engine>(
		_file.entry,
		_file.root,
		[=](LogLevel level, QString text, QByteArray values) {
			log(level, std::move(text), std::move(values));
		});
	startEngine();
	const auto ctx = _engine->ctx();
	_unwrap = JS_Eval(
		ctx,
		kUnwrap,
		std::strlen(kUnwrap),
		"<tele>",
		JS_EVAL_TYPE_GLOBAL);
	auto ignored = QString();
	_permissions = Permissions::Parse({
		u"call"_q,
		u"onUpdate"_q,
		u"interceptRpc"_q,
		u"interceptUpdate"_q,
		u"interceptSendMessage"_q,
		u"account.read"_q,
		u"account.write"_q,
		u"fetch"_q,
		u"clipboard.read"_q,
		u"clipboard.write"_q,
		u"openUrl"_q,
		u"notify"_q,
	}, ignored);
	_tg = makeTg();
	_started = true;
}

void Instance::evaluate(
		QString code,
		Fn<void(bool, QString, QByteArray)> done) {
	if (!_engine || !_started) {
		done(false, Lower(u"The script isn't running."_q), {});
		return;
	}
	const auto ctx = _engine->ctx();
	auto error = QString();
	const auto stripped = _engine->transpile(code.toUtf8(), error);
	if (!stripped) {
		done(false, error, {});
		return;
	}
	auto global = JS_GetGlobalObject(ctx);
	JS_SetPropertyStr(ctx, global, "tg", JS_DupValue(ctx, _tg));
	JS_FreeValue(ctx, global);
	auto promise = _engine->evaluate(*stripped, kReplBudget);
	if (JS_IsException(promise)) {
		auto exception = JS_GetException(ctx);
		done(false, _engine->describe(exception), Tree(ctx, exception));
		JS_FreeValue(ctx, exception);
		return;
	}
	const auto key = ++_evaluationKey;
	_evaluations.emplace(key, std::move(done));
	auto then = JS_GetPropertyStr(ctx, promise, "then");
	JSValue handlers[] = {
		JS_NewCFunctionMagic(
			ctx,
			Evaluated,
			"evaluated",
			1,
			JS_CFUNC_generic_magic,
			key * 2 + 1),
		JS_NewCFunctionMagic(
			ctx,
			Evaluated,
			"failed",
			1,
			JS_CFUNC_generic_magic,
			key * 2),
	};
	JS_FreeValue(ctx, JS_Call(ctx, then, promise, 2, handlers));
	JS_FreeValue(ctx, handlers[0]);
	JS_FreeValue(ctx, handlers[1]);
	JS_FreeValue(ctx, then);
	JS_FreeValue(ctx, promise);
	_engine->drain();
}

JSValue Instance::Evaluated(
		JSContext *ctx,
		JSValueConst self,
		int argc,
		JSValueConst *argv,
		int magic) {
	const auto instance = From(ctx);
	if (!instance) {
		return JS_UNDEFINED;
	}
	const auto i = instance->_evaluations.find(magic / 2);
	if (i == end(instance->_evaluations)) {
		return JS_UNDEFINED;
	}
	auto done = std::move(i->second);
	instance->_evaluations.erase(i);
	const auto value = (argc > 0) ? argv[0] : JS_UNDEFINED;
	if (!(magic % 2)) {
		done(false, instance->_engine->describe(value), Tree(ctx, value));
		return JS_UNDEFINED;
	}
	auto result = JS_GetPropertyStr(ctx, value, "value");
	JSValueConst args[] = { result };
	auto text = CallGlobal(ctx, "__teleInspect", args);
	auto tree = Tree(ctx, result);
	JS_FreeValue(ctx, result);
	done(true, JS_IsException(text)
		? u"[unprintable]"_q
		: FromStd(ToStd(ctx, text)), std::move(tree));
	JS_FreeValue(ctx, text);
	return JS_UNDEFINED;
}

const Permissions &Instance::permissions() const {
	return _permissions;
}

bool Instance::run() {
	const auto ctx = _engine->ctx();
	if (_local) {
		_local->restore();
	}
	auto setup = JS_GetPropertyStr(ctx, _definition, "setup");
	_tg = makeTg();
	JSValueConst args[] = { _tg };
	const auto errors = _engine->errors();
	auto result = _engine->call(
		setup,
		_definition,
		args,
		kSetupBudget,
		u"setup"_q);
	JS_FreeValue(ctx, setup);
	if (_engine->errors() != errors) {
		JS_FreeValue(ctx, result);
		_error = _engine->lastError();
		return false;
	}
	_engine->drain(false);
	if (JS_IsPromise(result)
		&& JS_PromiseState(ctx, result) == JS_PROMISE_REJECTED) {
		_engine->rejected(result, JS_UNDEFINED, true);
	}
	_engine->flushRejections();
	if (::Platform::IsMobile() && _engine->overran()) {
		JS_FreeValue(ctx, result);
		_error = u"took too long and was stopped"_q;
		return false;
	}
	if (JS_IsPromise(result)) {
		const auto state = JS_PromiseState(ctx, result);
		if (state == JS_PROMISE_PENDING) {
			_setup = result;
			result = JS_UNDEFINED;
		} else {
			auto value = JS_PromiseResult(ctx, result);
			JS_FreeValue(ctx, result);
			if (state == JS_PROMISE_REJECTED) {
				_error = _engine->describe(value);
				JS_FreeValue(ctx, value);
				return false;
			}
			result = value;
		}
	}
	if (JS_IsFunction(ctx, result)) {
		_cleanup = result;
	} else {
		JS_FreeValue(ctx, result);
	}
	_started = true;
	if constexpr (::Platform::IsMobile()) {
		_engine->finishStart();
		_engine->setOverloadHandler([=] {
			turnOff(
				TurnedOff::Busy,
				u"kept tele busy for too long, turning it off"_q);
		});
	}
	log(LogLevel::Info, u"started"_q);
	return true;
}

void Instance::release(std::vector<JSValue> &values) {
	if (!_engine) {
		return;
	}
	for (const auto value : values) {
		JS_FreeValue(_engine->ctx(), value);
	}
	values.clear();
}

void Instance::stop() {
	if (!_engine) {
		return;
	}
	const auto ctx = _engine->ctx();
	if (JS_IsPromise(_setup)
		&& JS_PromiseState(ctx, _setup) == JS_PROMISE_FULFILLED) {
		auto value = JS_PromiseResult(ctx, _setup);
		if (JS_IsFunction(ctx, value)) {
			JS_FreeValue(ctx, _cleanup);
			_cleanup = value;
		} else {
			JS_FreeValue(ctx, value);
		}
	}
	const auto till = ::Platform::IsMobile()
		? (crl::now() + kStopBudget)
		: crl::time();
	const auto allowed = [&] {
		return !_engine->interrupted() && (!till || crl::now() < till);
	};
	if (JS_IsFunction(ctx, _cleanup) && allowed()) {
		auto result = _engine->call(
			_cleanup,
			JS_UNDEFINED,
			{},
			kCleanupBudget,
			u"cleanup"_q);
		JS_FreeValue(ctx, result);
		_engine->drain();
	}
	auto unloads = std::vector<JSValue>();
	for (const auto &[id, registration] : _registrations) {
		if (registration.kind == Kind::Unload) {
			unloads.push_back(JS_DupValue(ctx, registration.fn));
		}
	}
	for (const auto fn : unloads) {
		if (!allowed()) {
			break;
		}
		auto result = _engine->call(
			fn,
			JS_UNDEFINED,
			{},
			kCleanupBudget,
			u"onUnload"_q);
		JS_FreeValue(ctx, result);
	}
	release(unloads);
	_engine->drain();
	_stopping = true;
	for (auto &view : base::take(_accountViews)) {
		view.instance = nullptr;
	}
	_accountsLifetime.destroy();
	_watchingAccounts = false;
	for (auto &[id, registration] : base::take(_registrations)) {
		release(registration);
	}
	for (auto &[key, middleware] : base::take(_middlewares)) {
		middleware.finish({});
	}
	for (auto &[key, run] : base::take(_updateRuns)) {
		run.done(std::nullopt);
	}
	for (auto &[key, run] : base::take(_sendRuns)) {
		run.done(run.data);
	}
	for (auto &[key, run] : base::take(_commandRuns)) {
		run.done(std::nullopt, true);
	}
	_settingsPage = 0;
	for (auto &[id, page] : base::take(_pages)) {
		page->closed.fire({});
		JS_FreeValue(ctx, page->items);
		JS_FreeValue(ctx, page->rendered);
	}
	for (auto &[key, transfer] : base::take(_transfers)) {
		if (transfer.upload && _session) {
			_session->uploader().cancel(transfer.upload);
		}
	}
	_aborts.clear();
	_local = nullptr;
	RemovePeerOverrides(this);
	RemoveMessageDecorations(this, std::nullopt);
	_decorateRuns.clear();
	for (auto &[key, run] : base::take(_gateRuns)) {
		run.done(run.fallback);
	}
	_shortcuts.clear();
	UnregisterScriptButtons(this);
	_chatsLifetime.destroy();
	_composeLifetime.destroy();
	_optionsLifetime.destroy();
	_systemLifetime.destroy();
	RemoveScriptAppOverrides(this);
	SetScriptMainMenuItems(this, {});
	SetScriptTrayMenuItems(this, {});
	SetScriptSettingsEntries(this, {});
	SetScriptQuickActions(this, {});
	_widgetObservers.clear();
	_extensionsLifetime.destroy();
	RemoveWidgetChanges(this);
	for (const auto &[id, owner] : base::take(_colorOwners)) {
		RemoveScriptColors(owner.get());
	}
#ifndef DESKTOP_APP_MOBILE
	for (const auto &[key, process] : base::take(_processes)) {
		if (process) {
			process->kill();
			process->deleteLater();
		}
	}
#endif // !DESKTOP_APP_MOBILE
	_connectionLifetime.destroy();
	_wakeTimer = nullptr;
	_deferred.clear();
	for (const auto &postponed : base::take(_postponed)) {
		JS_FreeValue(ctx, postponed.value);
	}
	for (auto &[key, call] : base::take(_calls)) {
		JS_FreeValue(ctx, call.resolve);
		JS_FreeValue(ctx, call.reject);
	}
	for (const auto reject : base::take(_orphanedRejects)) {
		JS_FreeValue(ctx, reject);
	}
	for (auto *value : { &_setup, &_cleanup, &_tg, &_definition, &_unwrap }) {
		JS_FreeValue(ctx, *value);
		*value = JS_UNDEFINED;
	}
	_engine = nullptr;
	_evaluations.clear();
	if (_started) {
		_started = false;
		log(LogLevel::Info, u"stopped"_q);
	}
}

JSValue Instance::invoke(
		JSValueConst function,
		std::span<JSValueConst> args,
		crl::time budget,
		const QString &where) {
	const auto errors = _engine->errors();
	auto result = _engine->timedCall(
		function,
		JS_UNDEFINED,
		args,
		budget,
		where);
	if (_engine->errors() == errors) {
		_failures = 0;
		return result;
	}
	JS_FreeValue(_engine->ctx(), result);
	countFailure();
	return JS_EXCEPTION;
}

void Instance::countFailure() {
	if (++_failures >= kMaxFailures) {
		turnOff(
			TurnedOff::Failures,
			u"failed %1 times in a row, turning it off"_q.arg(kMaxFailures));
	}
}

void Instance::turnOff(TurnedOff why, const QString &reason) {
	if (!_started) {
		return;
	}
	_started = false;
	log(LogLevel::Fault, reason);
	if (why != TurnedOff::Failures) {
		_engine->interrupt();
	}
	if (_failed) {
		_failed(why);
	}
}

bool Instance::allowWindow() {
	if constexpr (!::Platform::IsMobile()) {
		return true;
	}
	const auto now = crl::now();
	_opened.erase(
		ranges::remove_if(_opened, [&](crl::time when) {
			return now - when > kWindowsTime;
		}),
		end(_opened));
	if (int(_opened.size()) < kMaxWindows) {
		_opened.push_back(now);
		return true;
	}
	turnOff(
		TurnedOff::Windows,
		u"kept opening windows, turning it off"_q);
	return false;
}

void Instance::fault(const QString &where, const QString &text) {
	log(LogLevel::Fault, where + u": "_q + text);
	countFailure();
}

DecodeFilter Instance::filter() const {
	const auto unfiltered = _permissions.any(Capability::DisableApiFiltering);
	return {
		.sensitive = !unfiltered,
		.drafts = !unfiltered
			&& !_permissions.allows(Capability::AccountRead, "draft"),
	};
}

JSValue Instance::makeTg() {
	const auto ctx = _engine->ctx();
	auto tg = JS_NewObject(ctx);
	JS_SetPropertyStr(
		ctx,
		tg,
		"call",
		JS_NewCFunction(ctx, TgCall, "call", 1));
	const auto registrar = [&](const char *name, Kind kind) {
		JS_SetPropertyStr(
			ctx,
			tg,
			name,
			JS_NewCFunctionMagic(
				ctx,
				TgRegister,
				name,
				2,
				JS_CFUNC_generic_magic,
				int(kind)));
	};
	registrar("onUpdate", Kind::Listener);
	registrar("interceptRpc", Kind::Rpc);
	registrar("interceptUpdate", Kind::Update);
	JS_SetPropertyStr(
		ctx,
		tg,
		"onUnload",
		JS_NewCFunction(ctx, TgOnUnload, "onUnload", 1));
	const auto method = [&](
			JSValueConst object,
			const char *name,
			JSCFunctionMagic *function,
			int length,
			int magic) {
		JS_SetPropertyStr(
			ctx,
			object,
			name,
			JS_NewCFunctionMagic(
				ctx,
				function,
				name,
				length,
				JS_CFUNC_generic_magic,
				magic));
	};
	auto storage = JS_NewObject(ctx);
	method(storage, "get", TgStorage, 1, kStorageGet);
	method(storage, "set", TgStorage, 2, kStorageSet);
	method(storage, "has", TgStorage, 1, kStorageHas);
	method(storage, "delete", TgStorage, 1, kStorageDelete);
	method(storage, "keys", TgStorage, 0, kStorageKeys);
	method(storage, "clear", TgStorage, 0, kStorageClear);
	JS_SetPropertyStr(ctx, tg, "storage", storage);
	auto peers = JS_NewObject(ctx);
	JS_SetPropertyStr(
		ctx,
		peers,
		"get",
		JS_NewCFunction(ctx, TgPeersGet, "get", 1));
	JS_SetPropertyStr(
		ctx,
		peers,
		"resolve",
		JS_NewCFunction(ctx, TgPeersResolve, "resolve", 1));
	const auto selfAtom = JS_NewAtom(ctx, "self");
	JS_DefinePropertyGetSet(
		ctx,
		peers,
		selfAtom,
		JS_NewCFunction(ctx, TgPeersSelf, "self", 0),
		JS_UNDEFINED,
		JS_PROP_ENUMERABLE | JS_PROP_CONFIGURABLE);
	JS_FreeAtom(ctx, selfAtom);
	JS_SetPropertyStr(ctx, tg, "peers", peers);
	method(tg, "toast", TgUi, 1, kUiToast);
	auto ui = JS_NewObject(ctx);
	method(ui, "toast", TgUi, 1, kUiToast);
	method(ui, "notice", TgUi, 1, kUiNotice);
	method(ui, "dialog", TgDialog, 1, 0);
	method(ui, "prompt", TgDialog, 1, 1);
	method(ui, "chooser", TgDialog, 1, 2);
	JS_SetPropertyStr(ctx, tg, "ui", ui);
	method(tg, "notify", TgUi, 2, kUiNotify);
	method(tg, "openUrl", TgUi, 1, kUiOpen);
	auto clipboard = JS_NewObject(ctx);
	method(clipboard, "read", TgClipboard, 0, 0);
	method(clipboard, "write", TgClipboard, 1, 1);
	JS_SetPropertyStr(ctx, tg, "clipboard", clipboard);
	JS_SetPropertyStr(
		ctx,
		tg,
		"randomId",
		JS_NewCFunction(ctx, TgRandomId, "randomId", 0));
	auto global = JS_GetGlobalObject(ctx);
	JS_DefinePropertyValueStr(
		ctx,
		global,
		"__teleParse",
		JS_NewCFunction(ctx, ParseText, "__teleParse", 2),
		0);
	JS_FreeValue(ctx, global);
	if (_session) {
		JS_SetPropertyStr(
			ctx,
			tg,
			"selfId",
			JS_NewBigInt64(ctx, std::int64_t(_session->userId().bare)));
	} else {
		JS_SetPropertyStr(
			ctx,
			tg,
			"account",
			JS_NewCFunctionMagic(
				ctx,
				TgAccounts,
				"account",
				1,
				JS_CFUNC_generic_magic,
				0));
	}
	JS_SetPropertyStr(ctx, tg, "version", MakeVersion(ctx));
	const auto name = _name.toUtf8();
	JS_SetPropertyStr(
		ctx,
		tg,
		"scriptName",
		JS_NewStringLen(ctx, name.constData(), name.size()));
	auto natives = makeNatives();
	AddExtensionNatives(ctx, natives);
	JS_SetPropertyStr(
		ctx,
		natives,
		"accountsOnChange",
		JS_NewCFunctionMagic(
			ctx,
			TgAccounts,
			"accountsOnChange",
			1,
			JS_CFUNC_generic_magic,
			1));
	auto building = std::optional<AppScopeBuild>();
	if (!_session) {
		RestrictToApp(ctx, natives);
		building.emplace();
	}
	JSValueConst globalArgs[] = { natives };
	auto globals = CallGlobal(ctx, "__teleExtendGlobals", globalArgs);
	if (JS_IsException(globals)) {
		_engine->report(u"building the globals"_q);
	}
	JS_FreeValue(ctx, globals);
	JSValueConst args[] = { tg, natives };
	auto extended = CallGlobal(ctx, "__teleExtendTg", args);
	if (JS_IsException(extended)) {
		_engine->report(u"building tg"_q);
	}
	JS_FreeValue(ctx, extended);
	JS_FreeValue(ctx, natives);
	if (!_session) {
		building.reset();
		DefineAppScopeGetter(ctx, tg, "selfId");
		return MakeAppTg(ctx, tg);
	}
	return tg;
}

JSValue Instance::makeNatives() {
	const auto ctx = _engine->ctx();
	auto natives = JS_NewObject(ctx);
	JS_SetPropertyStr(
		ctx,
		natives,
		"peer",
		JS_NewCFunction(ctx, NativePeer, "peer", 1));
	JS_SetPropertyStr(
		ctx,
		natives,
		"abort",
		JS_NewCFunction(ctx, NativeAbort, "abort", 1));
	const auto event = [&](const char *name, int kind) {
		JS_SetPropertyStr(
			ctx,
			natives,
			name,
			JS_NewCFunctionMagic(
				ctx,
				NativeEvent,
				name,
				1,
				JS_CFUNC_generic_magic,
				kind));
	};
	event("listenNew", 0);
	event("listenEdit", 1);
	event("listenDelete", 2);
	JS_SetPropertyStr(
		ctx,
		natives,
		"deleted",
		JS_NewCFunction(ctx, NativeDeleted, "deleted", 4));
	JS_SetPropertyStr(
		ctx,
		natives,
		"read",
		JS_NewCFunction(ctx, NativeRead, "read", 2));
	JS_SetPropertyStr(
		ctx,
		natives,
		"download",
		JS_NewCFunction(ctx, NativeDownload, "download", 3));
	JS_SetPropertyStr(
		ctx,
		natives,
		"listenSend",
		JS_NewCFunction(ctx, NativeSend, "listenSend", 1));
	JS_SetPropertyStr(
		ctx,
		natives,
		"command",
		JS_NewCFunction(ctx, NativeCommand, "command", 1));
	const auto action = [&](const char *name, int menu) {
		JS_SetPropertyStr(
			ctx,
			natives,
			name,
			JS_NewCFunctionMagic(
				ctx,
				NativeAction,
				name,
				1,
				JS_CFUNC_generic_magic,
				menu));
	};
	const auto page = [&](const char *name, int kind, int length) {
		JS_SetPropertyStr(
			ctx,
			natives,
			name,
			JS_NewCFunctionMagic(
				ctx,
				NativePage,
				name,
				length,
				JS_CFUNC_generic_magic,
				kind));
	};
	page("page", 0, 2);
	page("invalidatePage", 1, 1);
	page("disposePage", 2, 1);
	page("openPage", 3, 1);
	page("registerSettings", 4, 1);
	page("unregisterSettings", 5, 1);
	action("messageAction", 0);
	action("chatAction", 1);
	action("chatRowAction", 2);
	action("profileAction", 3);
	JS_SetPropertyStr(
		ctx,
		natives,
		"upload",
		JS_NewCFunction(ctx, NativeUpload, "upload", 2));
	const auto local = [&](const char *name, int kind, int length) {
		JS_SetPropertyStr(
			ctx,
			natives,
			name,
			JS_NewCFunctionMagic(
				ctx,
				NativeLocal,
				name,
				length,
				JS_CFUNC_generic_magic,
				kind));
	};
	JS_SetPropertyStr(
		ctx,
		natives,
		"overridePeer",
		JS_NewCFunction(ctx, NativePeerOverride, "overridePeer", 2));
	const auto decorate = [&](const char *name, int kind, int length) {
		JS_SetPropertyStr(
			ctx,
			natives,
			name,
			JS_NewCFunctionMagic(
				ctx,
				NativeDecorate,
				name,
				length,
				JS_CFUNC_generic_magic,
				kind));
	};
	const auto app = [&](const char *name, int kind, int length) {
		JS_SetPropertyStr(
			ctx,
			natives,
			name,
			JS_NewCFunctionMagic(
				ctx,
				NativeApp,
				name,
				length,
				JS_CFUNC_generic_magic,
				kind));
	};
	app("openChat", 0, 2);
	app("openProfile", 1, 1);
	app("openSettings", 2, 1);
	app("back", 3, 0);
	app("current", 4, 0);
	app("onChatOpened", 5, 1);
	app("composeGet", 6, 1);
	app("composeSet", 7, 2);
	app("composeInsert", 8, 2);
	app("composeOnInput", 9, 1);
	app("registerShortcut", 10, 2);
	app("interceptLink", 11, 1);
	app("interceptNotification", 12, 1);
	app("openFile", 13, 1);
	app("saveFile", 14, 2);
	app("registerButton", 15, 1);
	app("registerProfileRow", 16, 1);
	const auto data = [&](const char *name, int kind, int length) {
		JS_SetPropertyStr(
			ctx,
			natives,
			name,
			JS_NewCFunctionMagic(
				ctx,
				NativeData,
				name,
				length,
				JS_CFUNC_generic_magic,
				kind));
	};
	data("localDialogs", 0, 1);
	data("localUnread", 1, 0);
	data("localFolders", 2, 0);
	data("localDraft", 3, 1);
	data("optionsList", 4, 0);
	data("optionsGet", 5, 1);
	data("optionsSet", 6, 2);
	data("optionsOnChange", 7, 1);
	data("scriptsList", 8, 0);
	data("scriptsEmit", 9, 3);
	data("scriptsOn", 10, 2);
	data("connection", 11, 0);
	data("onConnectionChange", 12, 1);
	data("onWake", 13, 1);
	data("localLoaded", 14, 0);
	data("peerInput", 15, 1);
	data("scriptsStats", 16, 0);
	const auto system = [&](const char *name, int kind, int length) {
		JS_SetPropertyStr(
			ctx,
			natives,
			name,
			JS_NewCFunctionMagic(
				ctx,
				NativeSystem,
				name,
				length,
				JS_CFUNC_generic_magic,
				kind));
	};
	system("themeGet", 0, 0);
	system("themeSetDark", 1, 1);
	system("themeColor", 2, 1);
	system("themeSetColors", 3, 1);
	system("themeOnChange", 4, 1);
	system("windowSetTitle", 5, 1);
	system("windowSetBadge", 6, 1);
	system("windowFlash", 7, 0);
	system("playerCurrent", 8, 0);
	system("playerControl", 9, 1);
	system("playerOnChange", 10, 1);
	system("callCurrent", 11, 0);
	system("callControl", 12, 1);
	system("callStart", 13, 2);
	system("callOnChange", 14, 1);
	system("accountsList", 15, 0);
	system("accountsSwitch", 16, 1);
	system("exec", 17, 3);
	system("interceptDrop", 18, 1);
	system("teleIgnored", 19, 0);
	system("teleSetIgnored", 20, 2);
	system("teleGhost", 21, 1);
	system("teleSetGhost", 22, 2);
	system("teleGhostChats", 23, 0);
	system("teleLocalNames", 24, 0);
	system("teleSetLocalName", 25, 2);
	system("registerMenuItem", 26, 1);
	system("registerSettingsEntry", 27, 1);
	system("openSection", 28, 1);
	system("registerQuickAction", 29, 1);
	system("widgetRoots", 30, 0);
	system("widgetInfo", 31, 1);
	system("widgetChildren", 32, 1);
	system("widgetParent", 33, 1);
	system("widgetsFind", 34, 3);
	system("widgetsObserve", 35, 2);
	system("widgetSetVisible", 36, 2);
	system("widgetSetText", 37, 2);
	system("widgetInsert", 38, 3);
	system("widgetInsertRow", 39, 5);
	system("widgetClick", 40, 1);
	system("widgetAddMenuItem", 41, 3);
	decorate("decorate", 0, 1);
	decorate("decorateMessage", 1, 3);
	decorate("cached", 2, 2);
	local("localAdd", 0, 3);
	local("localReplace", 1, 3);
	local("localRemove", 2, 1);
	local("localList", 3, 0);
	return natives;
}

JSValue Instance::NativePeer(
		JSContext *ctx,
		JSValueConst self,
		int argc,
		JSValueConst *argv) {
	const auto instance = From(ctx);
	if (!instance || argc < 1) {
		return JS_UNDEFINED;
	}
	const auto &permissions = instance->_permissions;
	if (!permissions.allows(Capability::AccountRead, "peers")
		&& !permissions.any(Capability::OnUpdate)) {
		return JS_UNDEFINED;
	}
	const auto session = instance->_session;
	const auto id = PeerFromValue(ctx, argv[0], session->userPeerId());
	const auto peer = id ? session->data().peerLoaded(*id) : nullptr;
	return peer ? instance->peerInfo(peer) : JS_UNDEFINED;
}

JSValue Instance::NativeEvent(
		JSContext *ctx,
		JSValueConst self,
		int argc,
		JSValueConst *argv,
		int magic) {
	static const auto events = std::array<
		std::pair<const char*, std::vector<std::string>>,
		3>{ {
		{ "new_message", {
			"updateNewMessage",
			"updateNewChannelMessage",
			"updateShortMessage",
			"updateShortChatMessage",
		} },
		{ "edit_message", {
			"updateEditMessage",
			"updateEditChannelMessage",
		} },
		{ "delete_message", {
			"updateDeleteMessages",
			"updateDeleteChannelMessages",
		} },
	} };
	static const auto names = std::array<const char*, 3>{
		"tg.onNewMessage",
		"tg.onMessageEdited",
		"tg.onMessageDeleted",
	};
	const auto instance = From(ctx);
	if (!instance) {
		return JS_ThrowInternalError(ctx, "the script was stopped");
	} else if (magic < 0 || magic > 2) {
		return JS_UNDEFINED;
	} else if (argc < 1 || !JS_IsFunction(ctx, argv[0])) {
		return JS_ThrowTypeError(ctx, "%s(function)", names[magic]);
	}
	const auto &[event, keys] = events[magic];
	if (!instance->_permissions.allows(Capability::OnUpdate, event)) {
		return ThrowNotGranted(
			ctx,
			QString::fromLatin1(names[magic]),
			GrantText(Capability::OnUpdate, event));
	}
	const auto id = NextRegistrationId();
	instance->_registrations.emplace(id, Registration{
		.kind = Kind::Listener,
		.keys = keys,
		.fn = JS_DupValue(ctx, argv[0]),
	});
	return instance->disposer(id);
}

JSValue Instance::NativeDeleted(
		JSContext *ctx,
		JSValueConst self,
		int argc,
		JSValueConst *argv) {
	const auto instance = From(ctx);
	if (!instance
		|| argc < 4
		|| !instance->_permissions.allows(Capability::AccountWrite, "delete")) {
		return JS_UNDEFINED;
	}
	auto channel = std::int64_t();
	JS_ToBigInt64(ctx, &channel, argv[0]);
	auto length = std::int64_t();
	if (JS_GetLength(ctx, argv[1], &length) < 0) {
		return JS_EXCEPTION;
	}
	auto ids = QVector<MTPint>();
	for (auto i = std::int64_t(); i != length; ++i) {
		auto item = JS_GetPropertyUint32(ctx, argv[1], std::uint32_t(i));
		auto id = 0;
		JS_ToInt32(ctx, &id, item);
		JS_FreeValue(ctx, item);
		ids.push_back(MTP_int(id));
	}
	auto pts = 0;
	auto count = 0;
	JS_ToInt32(ctx, &pts, argv[2]);
	JS_ToInt32(ctx, &count, argv[3]);
	FeedDeleted(
		instance->_session,
		channel ? peerFromChannel(ChannelId(channel)) : PeerId(),
		ids);
	const auto update = channel
		? MTP_updateDeleteChannelMessages(
			MTP_long(channel),
			MTP_vector<MTPint>(std::move(ids)),
			MTP_int(pts),
			MTP_int(count))
		: MTP_updateDeleteMessages(
			MTP_vector<MTPint>(std::move(ids)),
			MTP_int(pts),
			MTP_int(count));
	instance->_session->api().applyUpdates(MTP_updateShort(
		update,
		MTP_int(base::unixtime::now())));
	return JS_UNDEFINED;
}

JSValue Instance::NativeRead(
		JSContext *ctx,
		JSValueConst self,
		int argc,
		JSValueConst *argv) {
	const auto instance = From(ctx);
	if (!instance) {
		return JS_ThrowInternalError(ctx, "the script was stopped");
	} else if (!instance->_permissions.allows(Capability::AccountWrite, "read")) {
		return ThrowNotGranted(
			ctx,
			u"tg.readHistory"_q,
			GrantText(Capability::AccountWrite, "read"));
	}
	const auto session = instance->_session;
	const auto id = (argc > 0)
		? PeerFromValue(ctx, argv[0], session->userPeerId())
		: std::nullopt;
	const auto history = id ? session->data().historyLoaded(*id) : nullptr;
	if (!history) {
		return ThrowTeleError(
			ctx,
			"not-found",
			u"tele has no such chat loaded"_q);
	}
	auto till = 0;
	if (argc > 1) {
		JS_ToInt32(ctx, &till, argv[1]);
	}
	auto &histories = session->data().histories();
	if (till > 0) {
		histories.readInboxTill(history, MsgId(till));
	} else {
		histories.readInbox(history);
	}
	return JS_UNDEFINED;
}

JSValue Instance::TgRegister(
		JSContext *ctx,
		JSValueConst self,
		int argc,
		JSValueConst *argv,
		int magic) {
	const auto instance = From(ctx);
	const auto kind = Kind(magic);
	const auto what = (kind == Kind::Listener)
		? "tg.onUpdate"
		: (kind == Kind::Rpc)
		? "tg.interceptRpc"
		: "tg.interceptUpdate";
	if (!instance) {
		return JS_ThrowInternalError(ctx, "the script was stopped");
	} else if (instance->app()) {
		return ThrowAppScope(ctx);
	} else if (argc < 2 || !JS_IsFunction(ctx, argv[1])) {
		return JS_ThrowTypeError(ctx, "%s(name or names, function)", what);
	}
	auto keys = std::vector<std::string>();
	auto length = std::int64_t();
	if (JS_IsString(argv[0])) {
		keys.push_back(ToStd(ctx, argv[0]));
	} else if (JS_IsArray(argv[0])
		&& JS_GetLength(ctx, argv[0], &length) >= 0) {
		for (auto i = std::int64_t(); i != length; ++i) {
			auto item = JS_GetPropertyUint32(ctx, argv[0], std::uint32_t(i));
			const auto valid = JS_IsString(item);
			if (valid) {
				keys.push_back(ToStd(ctx, item));
			}
			JS_FreeValue(ctx, item);
			if (!valid) {
				return JS_ThrowTypeError(ctx, "%s takes names as strings", what);
			}
		}
	}
	if (keys.empty()) {
		return JS_ThrowTypeError(ctx, "%s needs at least one name", what);
	}
	const auto capability = (kind == Kind::Listener)
		? Capability::OnUpdate
		: (kind == Kind::Rpc)
		? Capability::InterceptRpc
		: Capability::InterceptUpdate;
	const auto &permissions = instance->_permissions;
	for (const auto &key : keys) {
		const auto all = (key == "*");
		if (kind == Kind::Rpc) {
			const auto pattern = !key.empty() && (key.back() == '*');
			if (pattern) {
			} else if (!TlRuntime::BundledSchema().method(std::string_view(key))) {
				return JS_ThrowTypeError(
					ctx,
					"%s: %s is not a method or a prefix ending with *",
					what,
					key.c_str());
			} else if (TakeoverMethod(key)
				&& !permissions.any(Capability::DisableApiFiltering)) {
				return ThrowTeleError(
					ctx,
					"forbidden",
					u"%1 can take over the account, intercepting it needs "
						"the grant 'unsafe.disableApiFiltering'"_q.arg(
							FromStd(key)));
			}
		} else if (!all && !IsUpdateName(key)) {
			return JS_ThrowTypeError(
				ctx,
				"%s: %s is not an update",
				what,
				key.c_str());
		}
		const auto scope = all ? std::string_view() : std::string_view(key);
		if (!permissions.allows(capability, scope)) {
			return ThrowNotGranted(
				ctx,
				u"%1('%2')"_q.arg(QString::fromLatin1(what), FromStd(key)),
				GrantText(capability, scope));
		}
	}
	const auto id = NextRegistrationId();
	instance->_registrations.emplace(id, Registration{
		.kind = kind,
		.keys = std::move(keys),
		.fn = JS_DupValue(ctx, argv[1]),
	});
	return instance->disposer(id);
}

JSValue Instance::TgOnUnload(
		JSContext *ctx,
		JSValueConst self,
		int argc,
		JSValueConst *argv) {
	const auto instance = From(ctx);
	if (!instance) {
		return JS_ThrowInternalError(ctx, "the script was stopped");
	} else if (argc < 1 || !JS_IsFunction(ctx, argv[0])) {
		return JS_ThrowTypeError(ctx, "tg.onUnload(function)");
	}
	const auto id = NextRegistrationId();
	instance->_registrations.emplace(id, Registration{
		.kind = Kind::Unload,
		.fn = JS_DupValue(ctx, argv[0]),
	});
	return instance->disposer(id);
}

JSValue Instance::disposer(int id) {
	const auto ctx = _engine->ctx();
	auto release = JS_NewCFunctionMagic(
		ctx,
		Dispose,
		"dispose",
		0,
		JS_CFUNC_generic_magic,
		id);
	JSValueConst args[] = { release };
	auto result = CallGlobal(ctx, "__teleDisposer", args);
	JS_FreeValue(ctx, release);
	return result;
}

void Instance::forget(int id) {
	const auto i = _registrations.find(id);
	if (i != end(_registrations)) {
		auto registration = std::move(i->second);
		_registrations.erase(i);
		release(registration);
	}
}

JSValue Instance::Dispose(
		JSContext *ctx,
		JSValueConst self,
		int argc,
		JSValueConst *argv,
		int magic) {
	const auto instance = From(ctx);
	if (!instance) {
		return JS_UNDEFINED;
	}
	const auto i = instance->_registrations.find(magic);
	if (i != end(instance->_registrations)) {
		auto registration = std::move(i->second);
		instance->_registrations.erase(i);
		if (registration.kind == Kind::Decorator) {
			RemoveMessageDecorations(instance, magic);
		} else if (registration.kind == Kind::Shortcut) {
			instance->_shortcuts.erase(magic);
		} else if (registration.kind == Kind::Button) {
			UnregisterScriptButton(instance, QString::number(magic));
		} else if (registration.kind == Kind::MenuItem
			|| registration.kind == Kind::SettingsEntry
			|| registration.kind == Kind::QuickAction) {
			instance->syncSurfaces();
		} else if (registration.kind == Kind::WidgetObserve) {
			instance->_widgetObservers.erase(magic);
		} else if (registration.kind == Kind::WidgetChange) {
			RemoveWidgetChange(instance, magic);
		} else if (registration.kind == Kind::Colors) {
			const auto owner = instance->_colorOwners.find(magic);
			if (owner != end(instance->_colorOwners)) {
				RemoveScriptColors(owner->second.get());
				instance->_colorOwners.erase(owner);
			}
		}
		instance->release(registration);
	}
	return JS_UNDEFINED;
}

std::vector<JSValue> Instance::listenersFor(std::string_view name) const {
	auto result = std::vector<JSValue>();
	const auto ctx = _engine->ctx();
	for (const auto &[id, registration] : _registrations) {
		const auto matches = (registration.kind == Kind::Listener)
			&& ranges::any_of(registration.keys, [&](const std::string &key) {
				return (key == name) || (key == "*");
			});
		if (matches) {
			result.push_back(JS_DupValue(ctx, registration.fn));
		}
	}
	return result;
}

bool Instance::listens() const {
	return _started
		&& ranges::any_of(_registrations, [](const auto &pair) {
			return pair.second.kind == Kind::Listener;
		});
}

bool Instance::interceptsUpdates() const {
	return _started
		&& ranges::any_of(_registrations, [](const auto &pair) {
			return pair.second.kind == Kind::Update;
		});
}

std::vector<int> Instance::middlewares(std::string_view method) const {
	auto result = std::vector<int>();
	if (!_started) {
		return result;
	}
	const auto matches = [&](const std::string &key) {
		if (key == method) {
			return true;
		} else if (key.empty() || key.back() != '*') {
			return false;
		}
		const auto prefix = std::string_view(key).substr(0, key.size() - 1);
		return method.starts_with(prefix)
			&& _permissions.allows(Capability::InterceptRpc, method);
	};
	for (const auto &[id, registration] : _registrations) {
		if (registration.kind == Kind::Rpc
			&& ranges::any_of(registration.keys, matches)) {
			result.push_back(id);
		}
	}
	return result;
}

bool Instance::hasRegistration(int id) const {
	return _started && _registrations.contains(id);
}

JSValue Instance::then(JSValue promise, JSCFunctionMagic *function, int key) {
	const auto ctx = _engine->ctx();
	if (ScriptsPaused()) {
		crl::on_main(this, [=] { resumeFamily(); });
	}
	auto method = JS_GetPropertyStr(ctx, promise, "then");
	JSValue handlers[] = {
		JS_NewCFunctionMagic(
			ctx,
			function,
			"settled",
			1,
			JS_CFUNC_generic_magic,
			key * 2 + 1),
		JS_NewCFunctionMagic(
			ctx,
			function,
			"failed",
			1,
			JS_CFUNC_generic_magic,
			key * 2),
	};
	auto result = JS_Call(ctx, method, promise, 2, handlers);
	JS_FreeValue(ctx, handlers[0]);
	JS_FreeValue(ctx, handlers[1]);
	JS_FreeValue(ctx, method);
	JS_FreeValue(ctx, promise);
	return result;
}

void Instance::runMiddleware(
		int id,
		const TlRuntime::Combinator &method,
		std::string request,
		MiddlewareNext next,
		MiddlewareFinish finish) {
	const auto i = _registrations.find(id);
	if (!_engine || !_started || i == end(_registrations)) {
		finish({});
		return;
	}
	const auto ctx = _engine->ctx();
	const auto where = u"interceptRpc %1"_q.arg(FromStd(method.name));
	auto decoded = DecodeTl(ctx, request, "Object");
	if (!decoded.error.empty()) {
		log(
			LogLevel::Warning,
			where + u": can't read the request: "_q + FromStd(decoded.error));
		finish({});
		return;
	}
	const auto key = ++_middlewareKey;
	_middlewares.emplace(key, Middleware{
		.next = std::move(next),
		.finish = std::move(finish),
		.method = &method,
		.where = where,
	});
	auto global = JS_GetGlobalObject(ctx);
	auto runner = JS_GetPropertyStr(ctx, global, "__teleMiddleware");
	JS_FreeValue(ctx, global);
	auto fn = JS_DupValue(ctx, i->second.fn);
	auto name = JS_NewStringLen(ctx, method.name.data(), method.name.size());
	auto forward = JS_NewCFunctionMagic(
		ctx,
		NextCalled,
		"next",
		1,
		JS_CFUNC_generic_magic,
		key);
	JSValueConst args[] = { fn, decoded.value, name, forward };
	auto promise = invoke(runner, args, kListenerBudget, where);
	for (const auto value : { runner, fn, name, forward, decoded.value }) {
		JS_FreeValue(ctx, value);
	}
	if (!_engine) {
		return;
	} else if (JS_IsException(promise)) {
		finishMiddleware(key, {});
		return;
	}
	JS_FreeValue(ctx, then(promise, MiddlewareSettled, key));
	_engine->drain();
	if (!_middlewares.contains(key)) {
		return;
	}
	base::call_delayed(kMiddlewareBudget, this, [=] {
		const auto j = _middlewares.find(key);
		if (j == end(_middlewares)) {
			return;
		}
		const auto called = j->second.nextCalled;
		fault(where, u"took longer than 10 s"_q);
		finishMiddleware(key, called
			? MiddlewareOutcome()
			: MiddlewareOutcome{ EncodeRpcError(400, "SCRIPT_TIMEOUT") });
	});
}

JSValue Instance::NextCalled(
		JSContext *ctx,
		JSValueConst self,
		int argc,
		JSValueConst *argv,
		int magic) {
	const auto instance = From(ctx);
	if (!instance) {
		return JS_ThrowInternalError(ctx, "the script was stopped");
	}
	const auto i = instance->_middlewares.find(magic);
	if (i == end(instance->_middlewares)) {
		return ThrowTeleError(
			ctx,
			"handle-expired",
			u"next() was called after the request was answered"_q);
	}
	auto &middleware = i->second;
	if (middleware.nextCalled) {
		return JS_ThrowTypeError(ctx, "next() can only be called once");
	}
	auto encoded = EncodeMethod(ctx, (argc > 0) ? argv[0] : JS_UNDEFINED);
	if (!encoded.error.empty()) {
		return JS_ThrowTypeError(ctx, "next(): %s", encoded.error.c_str());
	} else if (encoded.method != middleware.method->name) {
		return JS_ThrowTypeError(
			ctx,
			"next() takes a %s request, not %s",
			middleware.method->name.c_str(),
			encoded.method.c_str());
	}
	auto created = instance->newPromise();
	if (!created.first) {
		return created.second;
	}
	middleware.nextCalled = true;
	const auto call = created.first;
	instance->_calls[call].type = middleware.method->type;
	const auto weak = base::make_weak(instance);
	middleware.next(std::move(encoded.bytes), [=](std::string result) {
		if (const auto strong = weak.get()) {
			strong->nextResult(magic, call, std::move(result));
		}
	});
	return created.second;
}

void Instance::nextResult(int key, int call, std::string bytes) {
	if (!_engine) {
		return;
	}
	const auto i = _calls.find(call);
	if (i == end(_calls)) {
		return;
	} else if (LeadingId(bytes) == kRpcErrorId) {
		settle(call, false, rpcErrorFrom(bytes));
		return;
	}
	auto decoded = DecodeTl(_engine->ctx(), bytes, i->second.type, filter());
	if (!decoded.error.empty()) {
		settle(
			call,
			false,
			rpcError(0, u"can't read the result: "_q + FromStd(decoded.error)));
		return;
	}
	if (decoded.filtered) {
		if (const auto j = _middlewares.find(key); j != end(_middlewares)) {
			j->second.filtered = true;
		}
	}
	settle(call, true, decoded.value);
}

JSValue Instance::MiddlewareSettled(
		JSContext *ctx,
		JSValueConst self,
		int argc,
		JSValueConst *argv,
		int magic) {
	const auto instance = From(ctx);
	if (!instance) {
		return JS_UNDEFINED;
	}
	const auto key = magic / 2;
	const auto i = instance->_middlewares.find(key);
	if (i == end(instance->_middlewares)) {
		return JS_UNDEFINED;
	}
	const auto where = i->second.where;
	const auto filtered = i->second.filtered;
	const auto type = i->second.method->type;
	const auto value = (argc > 0) ? argv[0] : JS_UNDEFINED;
	if (!(magic % 2)) {
		instance->fault(where, instance->_engine->describe(value));
		instance->finishMiddleware(key, {});
		return JS_UNDEFINED;
	}
	auto kind = JS_GetPropertyStr(ctx, value, "kind");
	const auto name = ToStd(ctx, kind);
	JS_FreeValue(ctx, kind);
	auto result = JS_GetPropertyStr(ctx, value, "value");
	auto outcome = MiddlewareOutcome();
	if (name == "value") {
		if (filtered
			&& !instance->_permissions.any(Capability::DisableApiFiltering)) {
			instance->log(
				LogLevel::Warning,
				where
					+ u": the result has hidden data, changing it needs "
						"the grant 'unsafe.disableApiFiltering', "
						"the original result is used"_q);
		} else {
			auto encoded = EncodeTl(ctx, result, type);
			if (encoded.error.empty()) {
				outcome.bytes = std::move(encoded.bytes);
			} else {
				instance->fault(
					where,
					u"the returned result is wrong, ignoring it: "_q
						+ FromStd(encoded.error));
			}
		}
	} else if (name == "error") {
		auto code = JS_GetPropertyStr(ctx, result, "code");
		auto text = JS_GetPropertyStr(ctx, result, "type");
		auto number = 400;
		if (JS_IsNumber(code)) {
			JS_ToInt32(ctx, &number, code);
		}
		outcome.bytes = EncodeRpcError(number, ToStd(ctx, text));
		JS_FreeValue(ctx, code);
		JS_FreeValue(ctx, text);
	} else if (name == "throw") {
		instance->fault(where, instance->_engine->describe(result));
		outcome.bytes = EncodeRpcError(400, "SCRIPT_FAILED");
	} else if (name == "nothing" || name == "null") {
		instance->fault(where, (name == "null")
			? u"returned null"_q
			: u"returned nothing without calling next()"_q);
		outcome.bytes = EncodeRpcError(400, "SCRIPT_FAILED");
	}
	JS_FreeValue(ctx, result);
	instance->finishMiddleware(key, std::move(outcome));
	return JS_UNDEFINED;
}

void Instance::finishMiddleware(int key, MiddlewareOutcome outcome) {
	const auto i = _middlewares.find(key);
	if (i == end(_middlewares)) {
		return;
	}
	auto finish = std::move(i->second.finish);
	_middlewares.erase(i);
	finish(std::move(outcome));
}

void Instance::interceptUpdates(
		std::string bytes,
		Fn<void(std::optional<std::string>)> done) {
	if (!_engine || !interceptsUpdates()) {
		done(std::nullopt);
		return;
	}
	const auto ctx = _engine->ctx();
	auto decoded = DecodeTl(ctx, bytes, "Object");
	if (!decoded.error.empty()) {
		log(
			LogLevel::Warning,
			u"interceptUpdate: can't read updates: "_q
				+ FromStd(decoded.error));
		done(std::nullopt);
		return;
	}
	auto handlers = JS_NewObject(ctx);
	for (const auto &[id, registration] : _registrations) {
		if (registration.kind != Kind::Update) {
			continue;
		}
		for (const auto &key : registration.keys) {
			auto list = JS_GetPropertyStr(ctx, handlers, key.c_str());
			if (!JS_IsArray(list)) {
				JS_FreeValue(ctx, list);
				list = JS_NewArray(ctx);
				JS_SetPropertyStr(
					ctx,
					handlers,
					key.c_str(),
					JS_DupValue(ctx, list));
			}
			auto length = std::int64_t();
			JS_GetLength(ctx, list, &length);
			JS_SetPropertyUint32(
				ctx,
				list,
				std::uint32_t(length),
				JS_DupValue(ctx, registration.fn));
			JS_FreeValue(ctx, list);
		}
	}
	auto options = JS_NewObject(ctx);
	const auto current = filter();
	JS_SetPropertyStr(
		ctx,
		options,
		"unfiltered",
		JS_NewBool(ctx, !current.sensitive));
	JS_SetPropertyStr(ctx, options, "drafts", JS_NewBool(ctx, !current.drafts));
	const auto key = ++_updateRunKey;
	_updateRuns.emplace(key, UpdateRun{ .done = std::move(done) });
	auto global = JS_GetGlobalObject(ctx);
	auto runner = JS_GetPropertyStr(ctx, global, "__teleRunUpdates");
	JS_FreeValue(ctx, global);
	auto report = JS_NewCFunctionMagic(
		ctx,
		UpdateFault,
		"fault",
		2,
		JS_CFUNC_generic_magic,
		key);
	JSValueConst args[] = { decoded.value, handlers, report, options };
	auto promise = invoke(runner, args, kListenerBudget, u"interceptUpdate"_q);
	for (const auto value : { runner, report, options, handlers }) {
		JS_FreeValue(ctx, value);
	}
	JS_FreeValue(ctx, decoded.value);
	if (!_engine) {
		return;
	} else if (JS_IsException(promise)) {
		finishUpdates(key, std::nullopt);
		return;
	}
	JS_FreeValue(ctx, then(promise, UpdatesSettled, key));
	_engine->drain();
	if (!_updateRuns.contains(key)) {
		return;
	}
	base::call_delayed(kUpdateBudget, this, [=] {
		if (_updateRuns.contains(key)) {
			fault(
				u"interceptUpdate"_q,
				u"took longer than 2 s, the updates went through as they were"_q);
			finishUpdates(key, std::nullopt);
		}
	});
}

JSValue Instance::UpdateFault(
		JSContext *ctx,
		JSValueConst self,
		int argc,
		JSValueConst *argv,
		int magic) {
	const auto instance = From(ctx);
	if (instance && argc > 1) {
		instance->fault(
			FromStd(ToStd(ctx, argv[0])),
			instance->_engine->describe(argv[1]));
	}
	return JS_UNDEFINED;
}

JSValue Instance::UpdatesSettled(
		JSContext *ctx,
		JSValueConst self,
		int argc,
		JSValueConst *argv,
		int magic) {
	const auto instance = From(ctx);
	if (!instance) {
		return JS_UNDEFINED;
	}
	const auto key = magic / 2;
	if (!instance->_updateRuns.contains(key)) {
		return JS_UNDEFINED;
	}
	const auto value = (argc > 0) ? argv[0] : JS_UNDEFINED;
	if (!(magic % 2)) {
		instance->fault(
			u"interceptUpdate"_q,
			instance->_engine->describe(value));
		instance->finishUpdates(key, std::nullopt);
		return JS_UNDEFINED;
	}
	auto changed = JS_GetPropertyStr(ctx, value, "changed");
	const auto touched = JS_ToBool(ctx, changed);
	JS_FreeValue(ctx, changed);
	if (!touched) {
		instance->finishUpdates(key, std::nullopt);
		return JS_UNDEFINED;
	}
	auto container = JS_GetPropertyStr(ctx, value, "value");
	auto encoded = EncodeTl(ctx, container, "Object");
	JS_FreeValue(ctx, container);
	if (!encoded.error.empty()) {
		instance->fault(
			u"interceptUpdate"_q,
			u"the changed updates are wrong, the originals went through: "_q
				+ FromStd(encoded.error));
		instance->finishUpdates(key, std::nullopt);
	} else {
		instance->finishUpdates(key, std::move(encoded.bytes));
	}
	return JS_UNDEFINED;
}

void Instance::finishUpdates(int key, std::optional<std::string> result) {
	const auto i = _updateRuns.find(key);
	if (i == end(_updateRuns)) {
		return;
	}
	auto done = std::move(i->second.done);
	_updateRuns.erase(i);
	done(std::move(result));
}

JSValue Instance::rpcErrorFrom(std::string_view bytes) {
	const auto ctx = _engine->ctx();
	auto decoded = DecodeTl(ctx, bytes, "Object");
	if (!decoded.error.empty()) {
		return rpcError(0, u"can't read the error"_q);
	}
	auto code = JS_GetPropertyStr(ctx, decoded.value, "errorCode");
	auto text = JS_GetPropertyStr(ctx, decoded.value, "errorMessage");
	auto number = 0;
	JS_ToInt32(ctx, &number, code);
	auto result = rpcError(number, FromStd(ToStd(ctx, text)));
	JS_FreeValue(ctx, code);
	JS_FreeValue(ctx, text);
	JS_FreeValue(ctx, decoded.value);
	return result;
}

void Instance::updates(std::string_view reply) {
	if (!listens()) {
		return;
	}
	const auto ctx = _engine->ctx();
	auto decoded = DecodeTl(ctx, reply, "Object", filter());
	if (!decoded.error.empty()) {
		log(
			LogLevel::Warning,
			u"can't read updates: "_q + FromStd(decoded.error));
		return;
	}
	const auto unfiltered = _permissions.any(Capability::DisableApiFiltering);
	JSValueConst args[] = { decoded.value };
	auto list = _engine->call(
		_unwrap,
		JS_UNDEFINED,
		args,
		kListenerBudget,
		u"updates"_q);
	JS_FreeValue(ctx, decoded.value);
	auto length = std::int64_t();
	if (JS_GetLength(ctx, list, &length) < 0) {
		JS_FreeValue(ctx, list);
		return;
	}
	for (auto i = std::int64_t(); i != length && listens(); ++i) {
		auto pair = JS_GetPropertyUint32(ctx, list, std::uint32_t(i));
		auto update = JS_GetPropertyUint32(ctx, pair, 0);
		auto peers = JS_GetPropertyUint32(ctx, pair, 1);
		auto type = JS_GetPropertyStr(ctx, update, "_");
		const auto name = ToStd(ctx, type);
		JS_FreeValue(ctx, type);
		auto hooks = (unfiltered || name != "updateServiceNotification")
			? listenersFor(name)
			: std::vector<JSValue>();
		const auto where = u"onUpdate %1"_q.arg(FromStd(name));
		for (const auto hook : hooks) {
			JSValueConst call[] = { update, peers };
			JS_FreeValue(ctx, invoke(hook, call, kListenerBudget, where));
		}
		release(hooks);
		JS_FreeValue(ctx, peers);
		JS_FreeValue(ctx, update);
		JS_FreeValue(ctx, pair);
	}
	JS_FreeValue(ctx, list);
	_engine->drain();
}

JSContext *Instance::context() const {
	return _engine ? _engine->ctx() : nullptr;
}

not_null<Main::Session*> Instance::session() const {
	return _session;
}

rpl::lifetime &Instance::extensionsLifetime() {
	return _extensionsLifetime;
}

int Instance::keep(JSValueConst function) {
	const auto ctx = context();
	if (!ctx || !JS_IsFunction(ctx, function)) {
		return 0;
	}
	const auto id = NextRegistrationId();
	_registrations.emplace(id, Registration{
		.kind = Kind::Extension,
		.fn = JS_DupValue(ctx, function),
	});
	return id;
}

void Instance::callKept(
		int id,
		Fn<JSValue(JSContext*)> payload,
		const QString &where) {
	clickRegistration(id, std::move(payload), where);
}

void Instance::postKept(
		int id,
		Fn<JSValue(JSContext*)> payload,
		const QString &where) {
	if (ScriptsPaused() || !_deferred.empty()) {
		_deferred.push_back([=] { callKept(id, payload, where); });
	} else {
		callKept(id, std::move(payload), where);
	}
}

void Instance::forgetKept(int id) {
	if (_deferred.empty()) {
		forget(id);
	} else {
		_deferred.push_back([=] { forget(id); });
	}
}

std::pair<int, JSValue> Instance::newPromise() {
	const auto ctx = _engine->ctx();
	JSValue functions[2];
	auto promise = JS_NewPromiseCapability(ctx, functions);
	if (JS_IsException(promise)) {
		return { 0, promise };
	}
	const auto key = ++_callKey;
	_calls.emplace(key, Call{
		.resolve = functions[0],
		.reject = functions[1],
	});
	return { key, promise };
}

void Instance::abortable(int key, int abortId, Fn<void()> cancel) {
	const auto i = _calls.find(key);
	if (!abortId || i == end(_calls)) {
		return;
	}
	i->second.abortId = abortId;
	_aborts[abortId] = [=] {
		if (cancel) {
			cancel();
		}
		crl::on_main(this, [=] {
			if (_engine) {
				settle(key, false, JS_UNDEFINED);
			}
		});
	};
}

JSValue Instance::peerInfo(not_null<PeerData*> peer) {
	const auto ctx = _engine->ctx();
	auto result = JS_NewObject(ctx);
	JS_SetPropertyStr(ctx, result, "id", JS_NewBigInt64(ctx, MarkedId(peer->id)));
	const auto kind = peer->isUser()
		? (peer->asUser()->isBot() ? "bot" : "user")
		: peer->isChat()
		? "chat"
		: (peer->isMegagroup() || peer->isGigagroup())
		? "supergroup"
		: "channel";
	JS_SetPropertyStr(ctx, result, "kind", JS_NewString(ctx, kind));
	JS_SetPropertyStr(ctx, result, "name", NewString(ctx, peer->name()));
	JS_SetPropertyStr(
		ctx,
		result,
		"verified",
		JS_NewBool(ctx, peer->isVerified()));
	JS_SetPropertyStr(ctx, result, "scam", JS_NewBool(ctx, peer->isScam()));
	JS_SetPropertyStr(ctx, result, "fake", JS_NewBool(ctx, peer->isFake()));
	JS_SetPropertyStr(
		ctx,
		result,
		"premium",
		JS_NewBool(ctx, peer->isPremium()));
	const auto status = peer->emojiStatusId().documentId;
	JS_SetPropertyStr(
		ctx,
		result,
		"emojiStatus",
		status ? JS_NewBigInt64(ctx, std::int64_t(status)) : JS_NULL);
	JS_SetPropertyStr(
		ctx,
		result,
		"color",
		JS_NewInt32(ctx, peer->colorIndex()));
	if (const auto username = peer->username(); !username.isEmpty()) {
		JS_SetPropertyStr(ctx, result, "username", NewString(ctx, username));
	}
	auto buffer = mtpBuffer();
	peer->input().write(buffer);
	auto decoded = DecodeTl(ctx, Bytes(buffer), "InputPeer");
	JS_SetPropertyStr(
		ctx,
		result,
		"input",
		decoded.error.empty() ? decoded.value : JS_UNDEFINED);
	return result;
}

JSValue Instance::TgStorage(
		JSContext *ctx,
		JSValueConst self,
		int argc,
		JSValueConst *argv,
		int magic) {
	const auto instance = From(ctx);
	if (!instance) {
		return JS_ThrowInternalError(ctx, "the script was stopped");
	}
	const auto storage = instance->_storage;
	if (magic == kStorageKeys) {
		auto result = JS_NewArray(ctx);
		auto index = std::uint32_t();
		for (const auto &key : storage->keys()) {
			JS_SetPropertyUint32(ctx, result, index++, NewString(ctx, key));
		}
		return result;
	} else if (magic == kStorageClear) {
		storage->clear();
		return JS_UNDEFINED;
	}
	const auto key = (argc > 0 && JS_IsString(argv[0]))
		? FromStd(ToStd(ctx, argv[0]))
		: QString();
	if (key.isEmpty() || key.size() > kMaxKeyLength) {
		return JS_ThrowTypeError(
			ctx,
			"tg.storage keys are strings of 1 to %d characters",
			kMaxKeyLength);
	}
	switch (magic) {
	case kStorageGet: {
		const auto value = storage->find(key);
		if (!value) {
			return JS_UNDEFINED;
		}
		auto text = JS_NewStringLen(ctx, value->constData(), value->size());
		JSValueConst args[] = { text };
		auto result = CallGlobal(ctx, "__teleLoad", args);
		JS_FreeValue(ctx, text);
		return result;
	}
	case kStorageHas:
		return JS_NewBool(ctx, storage->find(key) != nullptr);
	case kStorageDelete:
		return JS_NewBool(ctx, storage->remove(key));
	case kStorageSet: {
		if (argc < 2 || JS_IsUndefined(argv[1])) {
			storage->remove(key);
			return JS_UNDEFINED;
		}
		JSValueConst args[] = { argv[1] };
		auto text = CallGlobal(ctx, "__teleStore", args);
		if (JS_IsException(text)) {
			return text;
		}
		auto size = std::size_t();
		const auto data = JS_ToCStringLen(ctx, &size, text);
		auto bytes = data ? QByteArray(data, int(size)) : QByteArray();
		if (data) {
			JS_FreeCString(ctx, data);
		}
		JS_FreeValue(ctx, text);
		if (!storage->set(key, std::move(bytes))) {
			return JS_ThrowRangeError(
				ctx,
				"tg.storage is over its 16 MB quota");
		}
		return JS_UNDEFINED;
	}
	}
	return JS_UNDEFINED;
}

JSValue Instance::TgPeersGet(
		JSContext *ctx,
		JSValueConst self,
		int argc,
		JSValueConst *argv) {
	const auto instance = Permitted(
		ctx,
		Capability::AccountRead,
		"peers",
		"tg.peers.get");
	if (!instance) {
		return JS_EXCEPTION;
	} else if (instance->app()) {
		return ThrowAppScope(ctx);
	}
	const auto session = instance->_session;
	const auto id = (argc > 0)
		? PeerFromValue(ctx, argv[0], session->user()->id)
		: std::nullopt;
	if (!id) {
		return JS_ThrowTypeError(
			ctx,
			"tg.peers.get needs a peer, an input peer or a marked id");
	}
	const auto peer = session->data().peerLoaded(*id);
	return peer ? instance->peerInfo(peer) : JS_UNDEFINED;
}

JSValue Instance::TgPeersSelf(
		JSContext *ctx,
		JSValueConst self,
		int argc,
		JSValueConst *argv) {
	const auto instance = Permitted(
		ctx,
		Capability::AccountRead,
		"self",
		"tg.peers.self");
	return !instance
		? JS_EXCEPTION
		: instance->app()
		? ThrowAppScope(ctx)
		: instance->peerInfo(instance->_session->user());
}

JSValue Instance::TgPeersResolve(
		JSContext *ctx,
		JSValueConst self,
		int argc,
		JSValueConst *argv) {
	const auto instance = Permitted(
		ctx,
		Capability::AccountRead,
		"peers",
		"tg.peers.resolve");
	if (!instance) {
		return JS_EXCEPTION;
	} else if (instance->app()) {
		return ThrowAppScope(ctx);
	}
	auto username = (argc > 0 && JS_IsString(argv[0]))
		? FromStd(ToStd(ctx, argv[0])).trimmed()
		: QString();
	if (username.startsWith('@')) {
		username = username.mid(1);
	}
	if (username.isEmpty()) {
		return JS_ThrowTypeError(ctx, "tg.peers.resolve needs a username");
	}
	return instance->resolve(username);
}

JSValue Instance::resolve(QString username) {
	const auto ctx = _engine->ctx();
	if (const auto peer = _session->data().peerByUsername(username)) {
		JSValue functions[2];
		auto promise = JS_NewPromiseCapability(ctx, functions);
		auto value = peerInfo(peer);
		JS_FreeValue(ctx, JS_Call(ctx, functions[0], JS_UNDEFINED, 1, &value));
		JS_FreeValue(ctx, value);
		JS_FreeValue(ctx, functions[0]);
		JS_FreeValue(ctx, functions[1]);
		return promise;
	}
	auto created = newPromise();
	const auto key = created.first;
	const auto promise = created.second;
	if (key) {
		resolveRemote(key, username);
	}
	return promise;
}

void Instance::resolveRemote(int key, QString username) {
	const auto scope = SendingFromScript();
	_api->request(MTPcontacts_ResolveUsername(
		MTP_flags(0),
		MTP_string(username),
		MTP_string()
	)).done([=](const MTPcontacts_ResolvedPeer &result) {
		if (!_engine) {
			return;
		}
		const auto &data = result.data();
		_session->data().processUsers(data.vusers());
		_session->data().processChats(data.vchats());
		const auto peer = _session->data().peerLoaded(
			peerFromMTP(data.vpeer()));
		settle(key, true, peer ? peerInfo(peer) : JS_UNDEFINED);
	}).fail([=](const MTP::Error &error) {
		if (!_engine) {
			return;
		}
		const auto type = error.type();
		const auto wait = FloodWaitSeconds(type);
		if (wait > 0 && wait <= kFloodSleep) {
			base::call_delayed(wait * crl::time(1000) + 10, this, [=] {
				if (_engine && _calls.contains(key)) {
					resolveRemote(key, username);
				}
			});
		} else if (type == u"USERNAME_NOT_OCCUPIED"_q
			|| type == u"USERNAME_INVALID"_q) {
			settle(key, true, JS_UNDEFINED);
		} else {
			settle(key, false, rpcError(error.code(), type));
		}
	}).handleFloodErrors().send();
}

JSValue Instance::TgUi(
		JSContext *ctx,
		JSValueConst self,
		int argc,
		JSValueConst *argv,
		int magic) {
	const auto what = (magic == kUiNotify) ? "tg.notify" : "tg.openUrl";
	const auto instance = (magic == kUiToast || magic == kUiNotice)
		? From(ctx)
		: Permitted(
			ctx,
			(magic == kUiNotify) ? Capability::Notify : Capability::OpenUrl,
			std::string_view(),
			what);
	if (!instance) {
		return (magic == kUiToast || magic == kUiNotice)
			? JS_ThrowInternalError(ctx, "the script was stopped")
			: JS_EXCEPTION;
	}
	const auto argument = [&](int index) {
		return (argc > index && !JS_IsUndefined(argv[index]))
			? FromStd(ToStd(ctx, argv[index]))
			: QString();
	};
	const auto session = instance->_session;
	switch (magic) {
	case kUiToast: {
		const auto text = argument(0);
		const auto options = (argc > 1 && JS_IsObject(argv[1]))
			? argv[1]
			: JS_UNDEFINED;
		auto duration = crl::time(0);
		auto buttonText = QString();
		auto action = 0;
		if (JS_IsObject(options)) {
			auto value = JS_GetPropertyStr(ctx, options, "duration");
			auto number = double();
			if (JS_IsNumber(value)
				&& !JS_ToFloat64(ctx, &number, value)
				&& number > 0.) {
				duration = crl::time(number);
			}
			JS_FreeValue(ctx, value);
			auto button = JS_GetPropertyStr(ctx, options, "button");
			if (JS_IsObject(button)) {
				buttonText = StringProperty(ctx, button, "text");
				auto click = JS_GetPropertyStr(ctx, button, "onClick");
				if (!buttonText.isEmpty() && JS_IsFunction(ctx, click)) {
					action = NextRegistrationId();
					instance->_registrations.emplace(action, Registration{
						.kind = Kind::ToastAction,
						.fn = JS_DupValue(ctx, click),
					});
				}
				JS_FreeValue(ctx, click);
			}
			JS_FreeValue(ctx, button);
		}
		if (session) {
			ScriptNotice(
				session,
				instance->_name,
				NoticeTone::None,
				TextWithEntities{ text });
		}
		const auto weak = base::make_weak(instance);
		const auto sessionWeak = session
			? base::make_weak(session)
			: base::weak_ptr<Main::Session>();
		crl::on_main([=] {
			if (session && !sessionWeak.get()) {
				return;
			}
			const auto window = ToastWindow(session);
			if (!window) {
				return;
			}
			auto marked = TextWithEntities{ text };
			if (action) {
				marked.append(u"  "_q);
				const auto offset = int(marked.text.size());
				marked.append(buttonText);
				marked.entities.push_back(EntityInText(
					EntityType::CustomUrl,
					offset,
					int(buttonText.size()),
					u"internal:script-toast"_q));
			}
			const auto shown = duration
				? duration
				: action
				? crl::time(5000)
				: Ui::Toast::kDefaultDuration;
			window->showToast(Ui::Toast::Config{
				.text = std::move(marked),
				.filter = [=](const ClickHandlerPtr &, Qt::MouseButton) {
					if (const auto alive = weak.get(); alive && action) {
						crl::on_main(alive, [=] {
							const auto strong = weak.get();
							if (!strong) {
								return;
							}
							strong->callOne(
								action,
								false,
								JS_UNDEFINED,
								u"toast button"_q);
							const auto i = strong->_registrations.find(action);
							if (i != end(strong->_registrations)) {
								auto registration = std::move(i->second);
								strong->_registrations.erase(i);
								strong->release(registration);
							}
						});
					}
					return false;
				},
				.duration = shown,
			});
			if (action) {
				base::call_delayed(shown + 2000, weak, [=] {
					if (const auto strong = weak.get()) {
						const auto i = strong->_registrations.find(action);
						if (i != end(strong->_registrations)) {
							auto registration = std::move(i->second);
							strong->_registrations.erase(i);
							strong->release(registration);
						}
					}
				});
			}
		});
	} break;
	case kUiNotify: {
		if (!session) {
			return ThrowAppScope(ctx);
		}
		const auto title = argument(0);
		const auto text = argument(1);
		ScriptNotice(
			session,
			instance->_name,
			NoticeTone::Info,
			TextWithEntities{
				title.isEmpty() ? text : (title + u"\n"_q + text),
			});
		crl::on_main(session, [=] {
			ShowTeleNotification({
				.user = session->user(),
				.title = title,
				.text = text,
				.fallback = title.isEmpty()
					? text
					: (title + u": "_q + text),
				.id = kScriptNotificationId,
			});
		});
	} break;
	case kUiNotice: {
		if (!session) {
			return ThrowAppScope(ctx);
		}
		const auto options = (argc > 0) ? argv[0] : JS_UNDEFINED;
		auto title = QString();
		auto tone = NoticeTone::None;
		auto buttons = std::vector<NoticeButton>();
		auto source = JS_DupValue(ctx, options);
		if (JS_IsObject(options) && !JS_IsArray(options)) {
			JS_FreeValue(ctx, source);
			source = JS_GetPropertyStr(ctx, options, "text");
			title = StringProperty(ctx, options, "title");
			const auto name = StringProperty(ctx, options, "tone");
			static const auto tones = std::array{
				std::pair{ u""_q, NoticeTone::None },
				std::pair{ u"info"_q, NoticeTone::Info },
				std::pair{ u"success"_q, NoticeTone::Success },
				std::pair{ u"warning"_q, NoticeTone::Warning },
				std::pair{ u"critical"_q, NoticeTone::Critical },
			};
			const auto i = ranges::find(tones, name, [](const auto &pair) {
				return pair.first;
			});
			if (i == end(tones)) {
				JS_FreeValue(ctx, source);
				return JS_ThrowTypeError(
					ctx,
					"tg.ui.notice: tone is info, success, warning or critical");
			}
			tone = i->second;
			auto list = JS_GetPropertyStr(ctx, options, "buttons");
			auto length = std::int64_t();
			if (JS_IsArray(list) && JS_GetLength(ctx, list, &length) >= 0) {
				for (auto j = std::int64_t(); j != length && j < 2; ++j) {
					auto item = JS_GetPropertyUint32(
						ctx,
						list,
						std::uint32_t(j));
					auto button = NoticeButton{
						.text = StringProperty(ctx, item, "text"),
						.url = StringProperty(ctx, item, "url"),
					};
					JS_FreeValue(ctx, item);
					if (button.text.isEmpty() || button.url.isEmpty()) {
						JS_FreeValue(ctx, list);
						JS_FreeValue(ctx, source);
						return JS_ThrowTypeError(
							ctx,
							"tg.ui.notice: a button is { text, url }");
					}
					buttons.push_back(std::move(button));
				}
			}
			JS_FreeValue(ctx, list);
		}
		auto tagged = instance->textFromValue(source, u"tg.ui.notice"_q);
		JS_FreeValue(ctx, source);
		if (!tagged || tagged->text.trimmed().isEmpty()) {
			return JS_ThrowTypeError(
				ctx,
				"tg.ui.notice needs a text: a string or { title, text, "
				"tone, buttons }");
		}
		ScriptNotice(
			session,
			title.isEmpty() ? instance->_name : title,
			tone,
			TextWithEntities{
				tagged->text,
				TextUtilities::ConvertTextTagsToEntities(tagged->tags),
			},
			std::move(buttons));
	} break;
	case kUiOpen: {
		const auto link = argument(0).trimmed();
		if (link.isEmpty()) {
			return JS_ThrowTypeError(ctx, "tg.openUrl needs a link");
		}
		const auto sessionWeak = session
			? base::make_weak(session)
			: base::weak_ptr<Main::Session>();
		crl::on_main([=] {
			if (session && !sessionWeak.get()) {
				return;
			}
			const auto window = WindowOf(session);
			UrlClickHandler::Open(link, QVariant::fromValue(ClickHandlerContext{
				.sessionWindow = window
					? base::make_weak(window)
					: base::weak_ptr<Window::SessionController>(),
			}));
		});
	} break;
	}
	return JS_UNDEFINED;
}

JSValue Instance::TgClipboard(
		JSContext *ctx,
		JSValueConst self,
		int argc,
		JSValueConst *argv,
		int magic) {
	const auto instance = Permitted(
		ctx,
		magic ? Capability::ClipboardWrite : Capability::ClipboardRead,
		std::string_view(),
		magic ? "tg.clipboard.write" : "tg.clipboard.read");
	if (!instance) {
		return JS_EXCEPTION;
	}
	const auto clipboard = QGuiApplication::clipboard();
	if (!magic) {
		return NewString(ctx, clipboard->text());
	}
	clipboard->setText((argc > 0) ? FromStd(ToStd(ctx, argv[0])) : QString());
	return JS_UNDEFINED;
}

JSValue Instance::TgRandomId(
		JSContext *ctx,
		JSValueConst self,
		int argc,
		JSValueConst *argv) {
	return JS_NewBigInt64(ctx, base::RandomValue<std::int64_t>());
}

JSValue Instance::TgDialog(
		JSContext *ctx,
		JSValueConst self,
		int argc,
		JSValueConst *argv,
		int magic) {
	static const auto names = std::array<const char*, 3>{
		"tg.ui.dialog",
		"tg.ui.prompt",
		"tg.ui.chooser",
	};
	const auto instance = From(ctx);
	if (!instance) {
		return JS_ThrowInternalError(ctx, "the script was stopped");
	} else if (magic < 0 || magic > 2) {
		return JS_UNDEFINED;
	} else if (argc < 1 || !JS_IsObject(argv[0])) {
		return JS_ThrowTypeError(ctx, "%s needs an options object", names[magic]);
	}
	const auto window = WindowOf(instance->_session);
	if (!window) {
		return ThrowTeleError(
			ctx,
			"unsupported",
			QString::fromLatin1(names[magic])
				+ u": this account has no window"_q);
	}
	const auto options = argv[0];
	const auto script = instance->_name;
	const auto title = StringProperty(ctx, options, "title");
	const auto message = StringProperty(ctx, options, "message");
	auto items = std::vector<QString>();
	if (magic == 2) {
		auto list = JS_GetPropertyStr(ctx, options, "items");
		auto length = std::int64_t();
		if (JS_IsArray(list) && JS_GetLength(ctx, list, &length) >= 0) {
			for (auto i = std::int64_t(); i != length; ++i) {
				auto item = JS_GetPropertyUint32(ctx, list, std::uint32_t(i));
				items.push_back(FromStd(ToStd(ctx, item)));
				JS_FreeValue(ctx, item);
			}
		}
		JS_FreeValue(ctx, list);
		if (items.empty()) {
			return JS_ThrowTypeError(ctx, "tg.ui.chooser needs items");
		}
	}
	if (!instance->allowWindow()) {
		return ThrowTooManyWindows(ctx);
	}
	auto created = instance->newPromise();
	const auto key = created.first;
	if (!key) {
		return created.second;
	}
	const auto weak = base::make_weak(instance);
	const auto finish = [=](JSValue (*make)(JSContext*, QVariant), QVariant result) {
		crl::on_main(weak, [=] {
			if (const auto strong = weak.get(); strong && strong->_engine) {
				strong->settle(key, true, make(strong->_engine->ctx(), result));
			}
		});
	};
	if (magic == 0) {
		ShowScriptDialog(window->uiShow(), {
			.script = script,
			.title = title,
			.message = message,
			.positive = StringProperty(ctx, options, "positive"),
			.negative = StringProperty(ctx, options, "negative"),
			.neutral = StringProperty(ctx, options, "neutral"),
			.danger = BoolProperty(ctx, options, "danger"),
		}, [=](QString result) {
			finish([](JSContext *ctx, QVariant value) {
				return NewString(ctx, value.toString());
			}, result);
		});
	} else if (magic == 1) {
		auto length = JS_GetPropertyStr(ctx, options, "maxLength");
		auto maxLength = 0;
		if (JS_IsNumber(length)) {
			JS_ToInt32(ctx, &maxLength, length);
		}
		JS_FreeValue(ctx, length);
		ShowScriptPrompt(window->uiShow(), {
			.script = script,
			.title = title,
			.message = message,
			.placeholder = StringProperty(ctx, options, "placeholder"),
			.value = StringProperty(ctx, options, "value"),
			.maxLength = maxLength,
			.multiline = BoolProperty(ctx, options, "multiline"),
		}, [=](std::optional<QString> result) {
			finish([](JSContext *ctx, QVariant value) {
				return value.isNull()
					? JS_NULL
					: NewString(ctx, value.toString());
			}, result ? QVariant(*result) : QVariant());
		});
	} else {
		const auto multiple = BoolProperty(ctx, options, "multiple");
		ShowScriptChooser(window->uiShow(), {
			.script = script,
			.title = title,
			.items = std::move(items),
			.selected = IndexesProperty(ctx, options, "selected"),
			.multiple = multiple,
		}, [=](std::optional<std::vector<int>> result) {
			auto list = QVariantList();
			if (result) {
				for (const auto index : *result) {
					list.push_back(index);
				}
			}
			finish(multiple ? [](JSContext *ctx, QVariant value) {
				if (value.isNull()) {
					return JS_NULL;
				}
				auto array = JS_NewArray(ctx);
				auto i = std::uint32_t();
				for (const auto &item : value.toList()) {
					JS_SetPropertyUint32(ctx, array, i++, JS_NewInt32(ctx, item.toInt()));
				}
				return array;
			} : [](JSContext *ctx, QVariant value) {
				const auto list = value.toList();
				return (value.isNull() || list.isEmpty())
					? JS_NULL
					: JS_NewInt32(ctx, list.front().toInt());
			}, result ? QVariant(list) : QVariant());
		});
	}
	return created.second;
}

void Instance::setChangedCallback(Fn<void()> callback) {
	_changed = std::move(callback);
}

bool Instance::hasSettings() const {
	return _started && _settingsPage && _pages.contains(_settingsPage);
}

std::optional<ScriptPageView> Instance::settingsView() {
	return hasSettings() ? pageView(_settingsPage) : std::nullopt;
}

const ScriptMeta &Instance::meta() const {
	return _meta;
}

JSValue Instance::NativePage(
		JSContext *ctx,
		JSValueConst self,
		int argc,
		JSValueConst *argv,
		int magic) {
	const auto instance = From(ctx);
	if (!instance) {
		return JS_ThrowInternalError(ctx, "the script was stopped");
	}
	if (magic == 0) {
		if (argc < 2 || !JS_IsFunction(ctx, argv[1])) {
			return JS_ThrowTypeError(
				ctx,
				"tg.ui.settingsPage needs an items function");
		}
		const auto id = ++instance->_pageKey;
		auto page = std::make_unique<Page>();
		page->items = JS_DupValue(ctx, argv[1]);
		page->title = JS_IsString(argv[0])
			? FromStd(ToStd(ctx, argv[0]))
			: QString();
		instance->_pages.emplace(id, std::move(page));
		return JS_NewInt32(ctx, id);
	}
	auto id = 0;
	if (argc < 1 || JS_ToInt32(ctx, &id, argv[0])) {
		return JS_ThrowTypeError(ctx, "expected a page");
	}
	const auto i = instance->_pages.find(id);
	if (i == end(instance->_pages)) {
		return (magic == 2 || magic == 5)
			? JS_UNDEFINED
			: ThrowTeleError(
				ctx,
				"handle-expired",
				u"this page was disposed"_q);
	}
	switch (magic) {
	case 1:
		i->second->invalidated.fire({});
		break;
	case 2:
		instance->disposePage(id);
		break;
	case 3: {
		const auto window = WindowOf(instance->_session);
		if (!window) {
			return ThrowTeleError(
				ctx,
				"unsupported",
				u"tg.ui.openPage: this account has no window"_q);
		}
		if (!instance->allowWindow()) {
			return ThrowTooManyWindows(ctx);
		}
		instance->openPage(id, window->uiShow());
	} break;
	case 4:
	case 5:
		if (magic == 4 || instance->_settingsPage == id) {
			instance->_settingsPage = (magic == 4) ? id : 0;
			if (instance->_changed) {
				instance->_changed();
			}
		}
		break;
	}
	return JS_UNDEFINED;
}

void Instance::disposePage(int id) {
	const auto i = _pages.find(id);
	if (i == end(_pages)) {
		return;
	}
	auto page = std::move(i->second);
	_pages.erase(i);
	page->closed.fire({});
	if (_engine) {
		JS_FreeValue(_engine->ctx(), page->items);
		JS_FreeValue(_engine->ctx(), page->rendered);
	}
	if (_settingsPage == id) {
		_settingsPage = 0;
		if (_changed) {
			_changed();
		}
	}
}

void Instance::openPage(int id, std::shared_ptr<Ui::Show> show) {
	if (auto view = pageView(id)) {
		ShowScriptPage(std::move(show), std::move(*view));
	}
}

std::optional<ScriptPageView> Instance::pageView(int id) {
	const auto i = _pages.find(id);
	if (i == end(_pages)) {
		return std::nullopt;
	}
	const auto weak = base::make_weak(this);
	return ScriptPageView{
		.script = _name,
		.title = i->second->title,
		.render = [=]() -> std::optional<std::vector<PageRow>> {
			const auto strong = weak.get();
			return strong ? strong->renderPage(id) : std::nullopt;
		},
		.event = [=](int index, QVariant value) {
			if (const auto strong = weak.get()) {
				strong->pageEvent(id, index, value);
			}
		},
		.label = [=](int index, double value) {
			const auto strong = weak.get();
			return strong
				? strong->pageLabel(id, index, value)
				: QString::number(value);
		},
		.invalidated = i->second->invalidated.events(),
		.closed = i->second->closed.events(),
	};
}

std::optional<std::vector<PageRow>> Instance::renderPage(int id) {
	const auto i = _pages.find(id);
	if (!_engine || !_started || i == end(_pages)) {
		return std::nullopt;
	}
	const auto page = i->second.get();
	const auto ctx = _engine->ctx();
	auto items = JS_DupValue(ctx, page->items);
	auto list = invoke(items, {}, kListenerBudget, u"settings page"_q);
	JS_FreeValue(ctx, items);
	if (!_engine || !_pages.contains(id)) {
		JS_FreeValue(ctx, list);
		return std::nullopt;
	}
	auto length = std::int64_t();
	if (JS_IsException(list)) {
		return page->rows;
	} else if (!JS_IsArray(list) || JS_GetLength(ctx, list, &length) < 0) {
		JS_FreeValue(ctx, list);
		fault(u"settings page"_q, u"items() must return an array"_q);
		return page->rows;
	}
	const auto number = [&](JSValueConst object, const char *name, double fallback) {
		auto value = JS_GetPropertyStr(ctx, object, name);
		auto result = fallback;
		if (JS_IsNumber(value)) {
			JS_ToFloat64(ctx, &result, value);
		}
		JS_FreeValue(ctx, value);
		return result;
	};
	auto rows = std::vector<PageRow>();
	for (auto index = std::int64_t(); index != length; ++index) {
		auto item = JS_GetPropertyUint32(ctx, list, std::uint32_t(index));
		auto row = PageRow{
			.type = StringProperty(ctx, item, "type"),
			.text = StringProperty(ctx, item, "text"),
			.subtitle = StringProperty(ctx, item, "subtitle"),
			.value = StringProperty(ctx, item, "value"),
			.checked = BoolProperty(ctx, item, "checked"),
			.icon = StringProperty(ctx, item, "icon"),
		};
		if (row.type == u"select"_q) {
			auto options = JS_GetPropertyStr(ctx, item, "items");
			auto count = std::int64_t();
			if (JS_IsArray(options) && JS_GetLength(ctx, options, &count) >= 0) {
				for (auto j = std::int64_t(); j != count; ++j) {
					auto option = JS_GetPropertyUint32(ctx, options, std::uint32_t(j));
					row.options.push_back(FromStd(ToStd(ctx, option)));
					JS_FreeValue(ctx, option);
				}
			}
			JS_FreeValue(ctx, options);
			row.selected = int(number(item, "selected", -1));
		} else if (row.type == u"input"_q) {
			row.placeholder = StringProperty(ctx, item, "placeholder");
			row.multiline = BoolProperty(ctx, item, "multiline");
			row.maxLength = int(number(item, "maxLength", 0.));
		} else if (row.type == u"slider"_q) {
			row.min = number(item, "min", 0.);
			row.max = number(item, "max", 100.);
			row.step = number(item, "step", 1.);
			row.number = number(item, "value", row.min);
		} else if (row.type == u"image"_q) {
			auto bytes = JS_GetPropertyStr(ctx, item, "bytes");
			row.bytes = BytesFrom(ctx, bytes).value_or(QByteArray());
			JS_FreeValue(ctx, bytes);
			row.height = int(number(item, "height", 0.));
		} else if (row.type == u"progress"_q) {
			row.progress = number(item, "value", -1.);
		} else if (row.type == u"peer"_q && _session) {
			auto peer = JS_GetPropertyStr(ctx, item, "peer");
			if (const auto id = PeerFromValue(
					ctx,
					peer,
					_session->userPeerId())) {
				row.peer = id->value;
			}
			JS_FreeValue(ctx, peer);
		}
		JS_FreeValue(ctx, item);
		rows.push_back(std::move(row));
	}
	JS_FreeValue(ctx, page->rendered);
	page->rendered = list;
	page->rows = rows;
	_engine->drain();
	return rows;
}

void Instance::pageEvent(int id, int index, QVariant value) {
	const auto i = _pages.find(id);
	if (!_engine || !_started || i == end(_pages)) {
		return;
	}
	const auto page = i->second.get();
	const auto ctx = _engine->ctx();
	auto item = JS_GetPropertyUint32(ctx, page->rendered, std::uint32_t(index));
	const auto type = StringProperty(ctx, item, "type");
	const auto click = (type == u"button"_q)
		|| (type == u"item"_q)
		|| (type == u"peer"_q)
		|| (type == u"image"_q);
	auto handler = JS_GetPropertyStr(ctx, item, click ? "onClick" : "onChange");
	JS_FreeValue(ctx, item);
	if (!JS_IsFunction(ctx, handler)) {
		JS_FreeValue(ctx, handler);
		return;
	}
	auto argument = click
		? JS_UNDEFINED
		: (value.userType() == QMetaType::Bool)
		? JS_NewBool(ctx, value.toBool())
		: (value.userType() == QMetaType::QString)
		? NewString(ctx, value.toString())
		: (type == u"select"_q)
		? JS_NewInt32(ctx, value.toInt())
		: JS_NewFloat64(ctx, value.toDouble());
	JSValueConst args[] = { argument };
	auto result = invoke(
		handler,
		std::span<JSValueConst>(args, click ? 0 : 1),
		kListenerBudget,
		u"settings page"_q);
	JS_FreeValue(ctx, handler);
	JS_FreeValue(ctx, argument);
	JS_FreeValue(ctx, result);
	if (!_engine) {
		return;
	}
	_engine->drain();
	if (type != u"slider"_q) {
		if (const auto j = _pages.find(id); j != end(_pages)) {
			j->second->invalidated.fire({});
		}
	}
}

QString Instance::pageLabel(int id, int index, double value) {
	const auto fallback = QString::number(value);
	const auto i = _pages.find(id);
	if (!_engine || !_started || i == end(_pages)) {
		return fallback;
	}
	const auto ctx = _engine->ctx();
	auto item = JS_GetPropertyUint32(
		ctx,
		i->second->rendered,
		std::uint32_t(index));
	auto label = JS_GetPropertyStr(ctx, item, "label");
	JS_FreeValue(ctx, item);
	if (!JS_IsFunction(ctx, label)) {
		JS_FreeValue(ctx, label);
		return fallback;
	}
	auto argument = JS_NewFloat64(ctx, value);
	JSValueConst args[] = { argument };
	auto result = invoke(label, args, kListenerBudget, u"slider label"_q);
	JS_FreeValue(ctx, label);
	const auto text = JS_IsException(result)
		? fallback
		: FromStd(ToStd(ctx, result));
	JS_FreeValue(ctx, result);
	return text;
}

void Instance::release(Registration &registration) {
	if (registration.kind == Kind::Action) {
		UnreferenceAction(registration.menu, registration.key, registration.text);
	}
	if (_engine) {
		JS_FreeValue(_engine->ctx(), registration.fn);
		JS_FreeValue(_engine->ctx(), registration.visible);
	}
	registration.fn = JS_UNDEFINED;
	registration.visible = JS_UNDEFINED;
}

JSValue Instance::NativeAction(
		JSContext *ctx,
		JSValueConst self,
		int argc,
		JSValueConst *argv,
		int magic) {
	static const auto names = std::array<const char*, 4>{
		"tg.registerMessageAction",
		"tg.registerChatAction",
		"tg.registerChatAction",
		"tg.registerProfileAction",
	};
	const auto instance = From(ctx);
	if (!instance) {
		return JS_ThrowInternalError(ctx, "the script was stopped");
	} else if (magic < 0 || magic > 3) {
		return JS_UNDEFINED;
	} else if (argc < 1 || !JS_IsObject(argv[0])) {
		return JS_ThrowTypeError(ctx, "%s needs an options object", names[magic]);
	}
	const auto options = argv[0];
	const auto id = StringProperty(ctx, options, "id");
	const auto text = StringProperty(ctx, options, "text");
	static const auto valid = QRegularExpression(u"^[a-z0-9_]{1,64}$"_q);
	if (!valid.match(id).hasMatch()) {
		return JS_ThrowTypeError(
			ctx,
			"%s: id must be 1 to 64 of a-z, 0-9 and _",
			names[magic]);
	} else if (text.trimmed().isEmpty()) {
		return JS_ThrowTypeError(ctx, "%s needs a text", names[magic]);
	}
	auto iconValue = JS_GetPropertyStr(ctx, options, "icon");
	const auto icon = ReadScriptIcon(ctx, iconValue, instance, names[magic]);
	JS_FreeValue(ctx, iconValue);
	if (!icon) {
		return JS_EXCEPTION;
	}
	auto click = JS_GetPropertyStr(ctx, options, "onClick");
	auto visible = JS_GetPropertyStr(ctx, options, "visible");
	const auto clickable = JS_IsFunction(ctx, click);
	const auto checkable = JS_IsUndefined(visible)
		|| JS_IsFunction(ctx, visible);
	if (!clickable || !checkable) {
		JS_FreeValue(ctx, click);
		JS_FreeValue(ctx, visible);
		return JS_ThrowTypeError(
			ctx,
			"%s: onClick must be a function, visible a function if given",
			names[magic]);
	}
	const auto key = u"script."_q
		+ MenuKeyPart(instance->_file.id)
		+ '.'
		+ id;
	const auto taken = ranges::any_of(
		instance->_registrations,
		[&](const auto &pair) {
			return pair.second.kind == Kind::Action
				&& pair.second.menu == magic
				&& pair.second.key == key;
		});
	if (taken) {
		JS_FreeValue(ctx, click);
		JS_FreeValue(ctx, visible);
		return JS_ThrowTypeError(
			ctx,
			"%s: the id '%s' is already registered",
			names[magic],
			id.toUtf8().constData());
	}
	const auto registration = NextRegistrationId();
	instance->_registrations.emplace(registration, Registration{
		.kind = Kind::Action,
		.fn = click,
		.visible = visible,
		.menu = magic,
		.key = key,
		.text = text,
		.icon = (icon->empty()
			? nullptr
			: std::make_shared<const ScriptIcon>(*icon)),
	});
	ReferenceAction(magic, key, text, icon->builtin);
	return instance->disposer(registration);
}

std::vector<ScriptAction> Instance::actions(int menu) const {
	auto result = std::vector<ScriptAction>();
	if (!_started) {
		return result;
	}
	for (const auto &[id, registration] : _registrations) {
		if (registration.kind == Kind::Action && registration.menu == menu) {
			result.push_back({
				.id = id,
				.key = registration.key,
				.text = registration.text,
				.icon = registration.icon,
			});
		}
	}
	return result;
}

JSValue Instance::actionContext(const ActionContext &context) {
	const auto ctx = _engine->ctx();
	auto result = JS_NewObject(ctx);
	if (context.peer) {
		JS_SetPropertyStr(
			ctx,
			result,
			"chatId",
			JS_NewBigInt64(ctx, MarkedId(context.peer->id)));
		JS_SetPropertyStr(ctx, result, "chat", peerInfo(context.peer));
	}
	JS_SetPropertyStr(
		ctx,
		result,
		"topicId",
		context.topicId ? JS_NewInt64(ctx, context.topicId.bare) : JS_NULL);
	JS_SetPropertyStr(
		ctx,
		result,
		"sublistPeerId",
		(context.sublistPeerId
			? JS_NewBigInt64(ctx, MarkedId(context.sublistPeerId))
			: JS_NULL));
	if (context.messageId) {
		JS_SetPropertyStr(
			ctx,
			result,
			"messageId",
			JS_NewInt64(ctx, context.messageId.bare));
		JS_SetPropertyStr(ctx, result, "text", NewString(ctx, context.text));
	}
	return result;
}

bool Instance::actionVisible(int id, const ActionContext &context) {
	const auto i = _registrations.find(id);
	if (!_engine || !_started || i == end(_registrations)) {
		return false;
	} else if (JS_IsUndefined(i->second.visible)) {
		return true;
	}
	const auto ctx = _engine->ctx();
	auto visible = JS_DupValue(ctx, i->second.visible);
	auto argument = actionContext(context);
	JSValueConst args[] = { argument };
	auto result = invoke(
		visible,
		args,
		kListenerBudget,
		u"action %1 visible"_q.arg(i->second.key));
	JS_FreeValue(ctx, visible);
	JS_FreeValue(ctx, argument);
	const auto shown = !JS_IsException(result) && (JS_ToBool(ctx, result) > 0);
	JS_FreeValue(ctx, result);
	if (_engine) {
		_engine->drain();
	}
	return shown;
}

void Instance::runAction(int id, const ActionContext &context) {
	const auto i = _registrations.find(id);
	if (!_engine || !_started || i == end(_registrations)) {
		return;
	}
	const auto ctx = _engine->ctx();
	auto click = JS_DupValue(ctx, i->second.fn);
	auto argument = actionContext(context);
	JSValueConst args[] = { argument };
	auto result = invoke(
		click,
		args,
		kListenerBudget,
		u"action %1"_q.arg(i->second.key));
	JS_FreeValue(ctx, click);
	JS_FreeValue(ctx, argument);
	JS_FreeValue(ctx, result);
	if (_engine) {
		_engine->drain();
	}
}

JSValue Instance::NativeSend(
		JSContext *ctx,
		JSValueConst self,
		int argc,
		JSValueConst *argv) {
	const auto instance = From(ctx);
	if (!instance) {
		return JS_ThrowInternalError(ctx, "the script was stopped");
	} else if (argc < 1 || !JS_IsFunction(ctx, argv[0])) {
		return JS_ThrowTypeError(
			ctx,
			"tg.interceptSendMessage(filter?, function)");
	} else if (!instance->_permissions.any(Capability::InterceptSendMessage)) {
		return ThrowNotGranted(
			ctx,
			u"tg.interceptSendMessage"_q,
			GrantText(Capability::InterceptSendMessage, {}));
	}
	static const auto known = std::array<std::string_view, 7>{
		"text",
		"files",
		"document",
		"photo",
		"forward",
		"inline",
		"rich",
	};
	auto kinds = std::vector<std::string>();
	auto length = std::int64_t();
	if (argc > 1
		&& JS_IsArray(argv[1])
		&& JS_GetLength(ctx, argv[1], &length) >= 0) {
		for (auto i = std::int64_t(); i != length; ++i) {
			auto item = JS_GetPropertyUint32(ctx, argv[1], std::uint32_t(i));
			auto name = ToStd(ctx, item);
			JS_FreeValue(ctx, item);
			if (!ranges::contains(known, std::string_view(name))) {
				return JS_ThrowTypeError(
					ctx,
					"tg.interceptSendMessage: kinds are 'text', 'files', "
					"'document', 'photo', 'forward', 'inline', 'rich' "
					"or 'all'");
			}
			kinds.push_back(std::move(name));
		}
	}
	if (kinds.empty()) {
		kinds.push_back("text");
	}
	const auto id = NextRegistrationId();
	instance->_registrations.emplace(id, Registration{
		.kind = Kind::Send,
		.keys = std::move(kinds),
		.fn = JS_DupValue(ctx, argv[0]),
	});
	return instance->disposer(id);
}

bool Instance::interceptsSends(const QString &kind) const {
	const auto name = kind.toStdString();
	return _started
		&& ranges::any_of(_registrations, [&](const auto &pair) {
			return (pair.second.kind == Kind::Send)
				&& ranges::contains(pair.second.keys, name);
		});
}

void Instance::interceptSend(
		SendData data,
		Fn<void(std::optional<SendData>)> done) {
	if (!_engine || !interceptsSends(data.kind) || !data.peer) {
		done(std::move(data));
		return;
	}
	const auto kind = data.kind.toStdString();
	const auto ctx = _engine->ctx();
	const auto entities = Api::EntitiesToMTP(
		_session,
		TextUtilities::ConvertTextTagsToEntities(data.text.tags),
		Api::ConvertOption::SkipLocal);
	auto buffer = mtpBuffer();
	entities.write(buffer);
	auto decoded = DecodeTl(ctx, Bytes(buffer), "Vector<MessageEntity>");
	auto text = JS_NewObject(ctx);
	JS_SetPropertyStr(ctx, text, "text", NewString(ctx, data.text.text));
	JS_SetPropertyStr(
		ctx,
		text,
		"entities",
		decoded.error.empty() ? decoded.value : JS_NewArray(ctx));
	auto message = JS_NewObject(ctx);
	JS_SetPropertyStr(ctx, message, "text", text);
	JS_SetPropertyStr(
		ctx,
		message,
		"chatId",
		JS_NewBigInt64(ctx, MarkedId(data.peer->id)));
	JS_SetPropertyStr(ctx, message, "chat", peerInfo(data.peer));
	JS_SetPropertyStr(
		ctx,
		message,
		"replyTo",
		data.replyTo ? JS_NewInt64(ctx, data.replyTo.bare) : JS_NULL);
	JS_SetPropertyStr(ctx, message, "silent", JS_NewBool(ctx, data.silent));
	JS_SetPropertyStr(
		ctx,
		message,
		"scheduleDate",
		data.scheduled ? JS_NewInt32(ctx, data.scheduled) : JS_NULL);
	JS_SetPropertyStr(ctx, message, "kind", NewString(ctx, data.kind));
	if (!data.files.empty()) {
		auto files = JS_NewArray(ctx);
		for (auto i = 0; i != int(data.files.size()); ++i) {
			const auto &file = data.files[i];
			auto item = JS_NewObject(ctx);
			JS_SetPropertyStr(ctx, item, "name", NewString(ctx, file.name));
			JS_SetPropertyStr(ctx, item, "size", JS_NewInt64(ctx, file.size));
			JS_SetPropertyStr(ctx, item, "type", NewString(ctx, file.type));
			JS_SetPropertyUint32(ctx, files, std::uint32_t(i), item);
		}
		JS_SetPropertyStr(ctx, message, "files", files);
	}
	if (const auto document = data.document) {
		auto item = JS_NewObject(ctx);
		JS_SetPropertyStr(
			ctx,
			item,
			"id",
			JS_NewBigInt64(ctx, int64(document->id)));
		JS_SetPropertyStr(
			ctx,
			item,
			"name",
			NewString(ctx, document->filename()));
		JS_SetPropertyStr(
			ctx,
			item,
			"mimeType",
			NewString(ctx, document->mimeString()));
		JS_SetPropertyStr(ctx, item, "size", JS_NewInt64(ctx, document->size));
		JS_SetPropertyStr(
			ctx,
			item,
			"sticker",
			JS_NewBool(ctx, document->sticker() != nullptr));
		JS_SetPropertyStr(ctx, item, "gif", JS_NewBool(ctx, document->isGifv()));
		JS_SetPropertyStr(ctx, message, "document", item);
	}
	if (const auto photo = data.photo) {
		auto item = JS_NewObject(ctx);
		JS_SetPropertyStr(ctx, item, "id", JS_NewBigInt64(ctx, int64(photo->id)));
		JS_SetPropertyStr(ctx, message, "photo", item);
	}
	if (const auto &info = data.inlineResult) {
		auto item = JS_NewObject(ctx);
		JS_SetPropertyStr(
			ctx,
			item,
			"botId",
			JS_NewBigInt64(ctx, MarkedId(info->bot)));
		JS_SetPropertyStr(
			ctx,
			item,
			"queryId",
			JS_NewBigInt64(ctx, int64(info->queryId)));
		JS_SetPropertyStr(ctx, item, "id", NewString(ctx, info->id));
		JS_SetPropertyStr(ctx, item, "title", NewString(ctx, info->title));
		JS_SetPropertyStr(
			ctx,
			item,
			"description",
			NewString(ctx, info->description));
		JS_SetPropertyStr(ctx, message, "inline", item);
	}
	if (!data.forwards.empty()) {
		auto messages = JS_NewArray(ctx);
		for (auto i = 0; i != int(data.forwards.size()); ++i) {
			const auto &id = data.forwards[i];
			auto item = JS_NewObject(ctx);
			JS_SetPropertyStr(
				ctx,
				item,
				"chatId",
				JS_NewBigInt64(ctx, MarkedId(id.peer)));
			JS_SetPropertyStr(ctx, item, "id", JS_NewInt64(ctx, id.msg.bare));
			JS_SetPropertyUint32(ctx, messages, std::uint32_t(i), item);
		}
		auto forward = JS_NewObject(ctx);
		JS_SetPropertyStr(ctx, forward, "messages", messages);
		JS_SetPropertyStr(ctx, message, "forward", forward);
	}
	if (!data.rich.isEmpty()) {
		auto rich = DecodeTl(ctx, Bytes(data.rich), "InputRichMessage");
		JS_SetPropertyStr(
			ctx,
			message,
			"rich",
			rich.error.empty() ? rich.value : JS_NULL);
	}
	auto handlers = JS_NewArray(ctx);
	auto count = std::uint32_t();
	for (const auto &[id, registration] : _registrations) {
		if (registration.kind == Kind::Send
			&& ranges::contains(registration.keys, kind)) {
			JS_SetPropertyUint32(
				ctx,
				handlers,
				count++,
				JS_DupValue(ctx, registration.fn));
		}
	}
	const auto key = ++_sendRunKey;
	_sendRuns.emplace(key, SendRun{
		.done = std::move(done),
		.data = std::move(data),
	});
	auto global = JS_GetGlobalObject(ctx);
	auto runner = JS_GetPropertyStr(ctx, global, "__teleRunSends");
	JS_FreeValue(ctx, global);
	auto report = JS_NewCFunctionMagic(
		ctx,
		UpdateFault,
		"fault",
		2,
		JS_CFUNC_generic_magic,
		0);
	JSValueConst args[] = { message, handlers, report };
	auto promise = invoke(runner, args, kListenerBudget, u"interceptSendMessage"_q);
	for (const auto value : { runner, report, handlers, message }) {
		JS_FreeValue(ctx, value);
	}
	if (!_engine) {
		return;
	} else if (JS_IsException(promise)) {
		finishSend(key, std::nullopt);
		return;
	}
	JS_FreeValue(ctx, then(promise, SendsSettled, key));
	_engine->drain();
	if (!_sendRuns.contains(key)) {
		return;
	}
	base::call_delayed(kSendBudget, this, [=] {
		if (_sendRuns.contains(key)) {
			fault(
				u"interceptSendMessage"_q,
				u"took longer than 60 s, the message was not sent"_q);
			finishSend(key, std::nullopt);
		}
	});
}

std::optional<TextWithTags> Instance::textFromValue(
		JSValueConst value,
		const QString &where) {
	const auto ctx = _engine->ctx();
	if (JS_IsString(value)) {
		return TextWithTags{ FromStd(ToStd(ctx, value)) };
	} else if (!JS_IsObject(value)) {
		return std::nullopt;
	}
	auto body = JS_GetPropertyStr(ctx, value, "text");
	auto list = JS_GetPropertyStr(ctx, value, "entities");
	const auto text = FromStd(ToStd(ctx, body));
	JS_FreeValue(ctx, body);
	auto tags = TextWithTags::Tags();
	if (JS_IsArray(list)) {
		auto encoded = EncodeTl(ctx, list, "Vector<MessageEntity>");
		auto entities = MTPVector<MTPMessageEntity>();
		auto from = reinterpret_cast<const mtpPrime*>(encoded.bytes.data());
		const auto till = from + (encoded.bytes.size() / sizeof(mtpPrime));
		if (!encoded.error.empty() || !entities.read(from, till)) {
			JS_FreeValue(ctx, list);
			fault(where, u"the entities are wrong: "_q + FromStd(encoded.error));
			return std::nullopt;
		}
		tags = TextUtilities::ConvertEntitiesToTextTags(
			Api::EntitiesFromMTP(_session, entities.v));
	}
	JS_FreeValue(ctx, list);
	return TextWithTags{ text, std::move(tags) };
}

std::optional<SendData> Instance::readSend(
		JSValueConst message,
		SendData data) {
	const auto ctx = _engine->ctx();
	auto text = JS_GetPropertyStr(ctx, message, "text");
	if (JS_IsString(text) || JS_IsObject(text)) {
		auto value = textFromValue(text, u"interceptSendMessage"_q);
		if (!value) {
			JS_FreeValue(ctx, text);
			return std::nullopt;
		}
		data.text = std::move(*value);
	}
	JS_FreeValue(ctx, text);
	auto silent = JS_GetPropertyStr(ctx, message, "silent");
	const auto silentValue = (JS_ToBool(ctx, silent) > 0);
	JS_FreeValue(ctx, silent);
	if (silentValue != data.silent) {
		data.silent = silentValue || data.silentForced;
		data.silentOption = silentValue;
	}
	auto reply = JS_GetPropertyStr(ctx, message, "replyTo");
	auto replyTo = 0;
	data.replyTo = (JS_IsNumber(reply) && !JS_ToInt32(ctx, &replyTo, reply))
		? MsgId(replyTo)
		: MsgId();
	JS_FreeValue(ctx, reply);
	auto schedule = JS_GetPropertyStr(ctx, message, "scheduleDate");
	auto scheduled = 0;
	data.scheduled = (JS_IsNumber(schedule)
		&& !JS_ToInt32(ctx, &scheduled, schedule))
		? TimeId(scheduled)
		: TimeId();
	JS_FreeValue(ctx, schedule);
	return data;
}

JSValue Instance::NativeCommand(
		JSContext *ctx,
		JSValueConst self,
		int argc,
		JSValueConst *argv) {
	const auto instance = From(ctx);
	if (!instance) {
		return JS_ThrowInternalError(ctx, "the script was stopped");
	} else if (argc < 1 || !JS_IsObject(argv[0])) {
		return JS_ThrowTypeError(ctx, "tg.registerCommand needs an options object");
	}
	const auto options = argv[0];
	auto name = StringProperty(ctx, options, "name");
	if (name.startsWith('/')) {
		name = name.mid(1);
	}
	static const auto valid = QRegularExpression(u"^[a-z0-9_]{1,32}$"_q);
	if (!valid.match(name).hasMatch()) {
		return JS_ThrowTypeError(
			ctx,
			"tg.registerCommand: the name must be 1 to 32 of a-z, 0-9 and _");
	}
	auto chats = std::vector<std::string>();
	auto list = JS_GetPropertyStr(ctx, options, "chats");
	auto length = std::int64_t();
	if (JS_IsString(list)) {
		chats.push_back(ToStd(ctx, list));
	} else if (JS_IsArray(list) && JS_GetLength(ctx, list, &length) >= 0) {
		for (auto i = std::int64_t(); i != length; ++i) {
			auto item = JS_GetPropertyUint32(ctx, list, std::uint32_t(i));
			chats.push_back(ToStd(ctx, item));
			JS_FreeValue(ctx, item);
		}
	} else if (!JS_IsUndefined(list)) {
		JS_FreeValue(ctx, list);
		return JS_ThrowTypeError(
			ctx,
			"tg.registerCommand: chats is 'all', 'private', 'groups', "
			"'channels' or an array of them");
	}
	JS_FreeValue(ctx, list);
	for (const auto &chat : chats) {
		if (chat != "all" && chat != "private" && chat != "groups" && chat != "channels") {
			return JS_ThrowTypeError(
				ctx,
				"tg.registerCommand: unknown chats '%s'",
				chat.c_str());
		}
	}
	auto run = JS_GetPropertyStr(ctx, options, "run");
	if (!JS_IsFunction(ctx, run)) {
		JS_FreeValue(ctx, run);
		return JS_ThrowTypeError(ctx, "tg.registerCommand needs a run function");
	}
	const auto &registrations = instance->_registrations;
	const auto taken = ranges::any_of(registrations, [&](const auto &pair) {
		return pair.second.kind == Kind::Command && pair.second.key == name;
	});
	if (taken) {
		JS_FreeValue(ctx, run);
		return JS_ThrowTypeError(
			ctx,
			"tg.registerCommand: /%s is already registered",
			name.toUtf8().constData());
	}
	const auto id = NextRegistrationId();
	instance->_registrations.emplace(id, Registration{
		.kind = Kind::Command,
		.keys = std::move(chats),
		.fn = run,
		.key = name,
		.text = StringProperty(ctx, options, "description"),
		.extra = StringProperty(ctx, options, "args"),
	});
	if (instance->_changed) {
		instance->_changed();
	}
	return instance->disposer(id);
}

std::vector<ScriptCommand> Instance::commands(not_null<PeerData*> peer) const {
	auto result = std::vector<ScriptCommand>();
	if (!_started) {
		return result;
	}
	const auto kind = peer->isUser()
		? "private"
		: peer->isBroadcast()
		? "channels"
		: "groups";
	for (const auto &[id, registration] : _registrations) {
		if (registration.kind != Kind::Command) {
			continue;
		}
		const auto &chats = registration.keys;
		const auto fits = chats.empty()
			|| ranges::contains(chats, std::string("all"))
			|| ranges::contains(chats, std::string(kind));
		if (fits) {
			result.push_back({
				.id = id,
				.name = registration.key,
				.description = registration.text,
				.args = registration.extra,
			});
		}
	}
	return result;
}

void Instance::runCommand(
		int id,
		QString args,
		QString full,
		not_null<PeerData*> peer,
		MsgId topicId,
		PeerId sublistPeerId,
		Fn<void(TextWithTags)> setText,
		Fn<void(std::optional<TextWithTags>, bool)> done) {
	const auto i = _registrations.find(id);
	if (!_engine || !_started || i == end(_registrations)) {
		done(std::nullopt, true);
		return;
	}
	const auto ctx = _engine->ctx();
	const auto where = u"command /%1"_q.arg(i->second.key);
	const auto key = ++_commandRunKey;
	_commandRuns.emplace(key, CommandRun{
		.setText = std::move(setText),
		.done = std::move(done),
		.where = where,
	});
	auto context = JS_NewObject(ctx);
	JS_SetPropertyStr(ctx, context, "chat", peerInfo(peer));
	JS_SetPropertyStr(
		ctx,
		context,
		"chatId",
		JS_NewBigInt64(ctx, MarkedId(peer->id)));
	JS_SetPropertyStr(
		ctx,
		context,
		"topicId",
		topicId ? JS_NewInt64(ctx, topicId.bare) : JS_NULL);
	JS_SetPropertyStr(
		ctx,
		context,
		"sublistPeerId",
		(sublistPeerId
			? JS_NewBigInt64(ctx, MarkedId(sublistPeerId))
			: JS_NULL));
	JS_SetPropertyStr(ctx, context, "text", NewString(ctx, full));
	JS_SetPropertyStr(
		ctx,
		context,
		"setText",
		JS_NewCFunctionMagic(
			ctx,
			CommandSetText,
			"setText",
			1,
			JS_CFUNC_generic_magic,
			key));
	auto global = JS_GetGlobalObject(ctx);
	auto runner = JS_GetPropertyStr(ctx, global, "__teleRunCommand");
	JS_FreeValue(ctx, global);
	auto fn = JS_DupValue(ctx, i->second.fn);
	auto value = NewString(ctx, args);
	JSValueConst call[] = { fn, value, context };
	auto promise = invoke(runner, call, kListenerBudget, where);
	for (const auto item : { runner, fn, value, context }) {
		JS_FreeValue(ctx, item);
	}
	if (!_engine) {
		return;
	} else if (JS_IsException(promise)) {
		finishCommand(key, std::nullopt, true);
		return;
	}
	JS_FreeValue(ctx, then(promise, CommandSettled, key));
	_engine->drain();
	if (!_commandRuns.contains(key)) {
		return;
	}
	base::call_delayed(kCommandBudget, this, [=] {
		if (_commandRuns.contains(key)) {
			fault(where, u"took longer than 60 s"_q);
			finishCommand(key, std::nullopt, true);
		}
	});
}

JSValue Instance::CommandSettled(
		JSContext *ctx,
		JSValueConst self,
		int argc,
		JSValueConst *argv,
		int magic) {
	const auto instance = From(ctx);
	if (!instance) {
		return JS_UNDEFINED;
	}
	const auto key = magic / 2;
	const auto i = instance->_commandRuns.find(key);
	if (i == end(instance->_commandRuns)) {
		return JS_UNDEFINED;
	}
	const auto where = i->second.where;
	const auto value = (argc > 0) ? argv[0] : JS_UNDEFINED;
	if (!(magic % 2)) {
		instance->fault(where, instance->_engine->describe(value));
		instance->finishCommand(key, std::nullopt, true);
	} else if (JS_IsNull(value) || JS_IsUndefined(value)) {
		instance->finishCommand(key, std::nullopt, false);
	} else {
		auto text = instance->textFromValue(value, where);
		instance->finishCommand(key, std::move(text), !text);
	}
	return JS_UNDEFINED;
}

JSValue Instance::CommandSetText(
		JSContext *ctx,
		JSValueConst self,
		int argc,
		JSValueConst *argv,
		int magic) {
	const auto instance = From(ctx);
	if (!instance) {
		return JS_UNDEFINED;
	}
	const auto i = instance->_commandRuns.find(magic);
	if (i == end(instance->_commandRuns)) {
		return ThrowTeleError(
			ctx,
			"handle-expired",
			u"ctx.setText was called after the command finished"_q);
	}
	auto text = instance->textFromValue(
		(argc > 0) ? argv[0] : JS_UNDEFINED,
		i->second.where);
	if (!text) {
		return JS_ThrowTypeError(ctx, "ctx.setText takes a string or { text, entities }");
	}
	i->second.setText(std::move(*text));
	return JS_UNDEFINED;
}

void Instance::finishCommand(
		int key,
		std::optional<TextWithTags> text,
		bool failed) {
	const auto i = _commandRuns.find(key);
	if (i == end(_commandRuns)) {
		return;
	}
	auto done = std::move(i->second.done);
	_commandRuns.erase(i);
	done(std::move(text), failed);
}

JSValue Instance::SendsSettled(
		JSContext *ctx,
		JSValueConst self,
		int argc,
		JSValueConst *argv,
		int magic) {
	const auto instance = From(ctx);
	if (!instance) {
		return JS_UNDEFINED;
	}
	const auto key = magic / 2;
	const auto i = instance->_sendRuns.find(key);
	if (i == end(instance->_sendRuns)) {
		return JS_UNDEFINED;
	}
	const auto value = (argc > 0) ? argv[0] : JS_UNDEFINED;
	if (!(magic % 2)) {
		instance->fault(
			u"interceptSendMessage"_q,
			instance->_engine->describe(value));
		instance->finishSend(key, std::nullopt);
		return JS_UNDEFINED;
	}
	auto verdict = JS_GetPropertyStr(ctx, value, "verdict");
	const auto send = (ToStd(ctx, verdict) == "send");
	JS_FreeValue(ctx, verdict);
	if (!send) {
		instance->finishSend(key, std::nullopt);
		return JS_UNDEFINED;
	}
	auto message = JS_GetPropertyStr(ctx, value, "message");
	auto result = instance->readSend(message, i->second.data);
	JS_FreeValue(ctx, message);
	instance->finishSend(key, std::move(result));
	return JS_UNDEFINED;
}

void Instance::finishSend(int key, std::optional<SendData> result) {
	const auto i = _sendRuns.find(key);
	if (i == end(_sendRuns)) {
		return;
	}
	auto done = std::move(i->second.done);
	_sendRuns.erase(i);
	done(std::move(result));
}

JSValue Instance::NativeDownload(
		JSContext *ctx,
		JSValueConst self,
		int argc,
		JSValueConst *argv) {
	const auto instance = From(ctx);
	if (!instance) {
		return JS_ThrowInternalError(ctx, "the script was stopped");
	} else if (!instance->_permissions.allows(
			Capability::AccountRead,
			"messages")) {
		return ThrowNotGranted(
			ctx,
			u"tg.downloadMedia"_q,
			GrantText(Capability::AccountRead, "messages"));
	} else if (argc < 1 || !JS_IsObject(argv[0])) {
		return JS_ThrowTypeError(
			ctx,
			"tg.downloadMedia needs a Message, a message media, a photo "
			"or a document");
	}
	const auto saveTo = (argc > 3 && JS_IsString(argv[3]))
		? FromStd(ToStd(ctx, argv[3]))
		: QString();
	const auto toDownloads = (saveTo == u"downloads"_q);
	if (!saveTo.isEmpty()
		&& !toDownloads
		&& !QFileInfo(saveTo).isAbsolute()) {
		return JS_ThrowTypeError(
			ctx,
			"tg.downloadMedia: saveTo is 'downloads' or an absolute path");
	}
	const auto session = instance->_session;
	auto &owner = session->data();
	auto type = JS_GetPropertyStr(ctx, argv[0], "_");
	const auto name = ToStd(ctx, type);
	JS_FreeValue(ctx, type);
	const auto tl = name.starts_with("messageMedia")
		? std::string_view("MessageMedia")
		: (name == "photo")
		? std::string_view("Photo")
		: (name == "document")
		? std::string_view("Document")
		: std::string_view();
	if (tl.empty()) {
		return JS_ThrowTypeError(
			ctx,
			"tg.downloadMedia: %s is not a photo or a document",
			name.c_str());
	}
	auto encoded = EncodeTl(ctx, argv[0], tl);
	if (!encoded.error.empty()) {
		return JS_ThrowTypeError(
			ctx,
			"tg.downloadMedia: %s",
			encoded.error.c_str());
	}
	auto from = reinterpret_cast<const mtpPrime*>(encoded.bytes.data());
	const auto till = from + (encoded.bytes.size() / sizeof(mtpPrime));
	auto photo = (PhotoData*)nullptr;
	auto document = (DocumentData*)nullptr;
	if (tl == "MessageMedia") {
		auto media = MTPMessageMedia();
		if (media.read(from, till)) {
			media.match([&](const MTPDmessageMediaPhoto &data) {
				if (const auto value = data.vphoto()) {
					photo = owner.processPhoto(*value);
				}
			}, [&](const MTPDmessageMediaDocument &data) {
				if (const auto value = data.vdocument()) {
					document = owner.processDocument(
						*value,
						data.valt_documents());
				}
			}, [](const auto &) {
			});
		}
	} else if (tl == "Photo") {
		auto value = MTPPhoto();
		if (value.read(from, till)) {
			photo = owner.processPhoto(value);
		}
	} else {
		auto value = MTPDocument();
		if (value.read(from, till)) {
			document = owner.processDocument(value);
		}
	}
	if (!photo && !document) {
		return JS_ThrowTypeError(
			ctx,
			"tg.downloadMedia: this media has no photo or document");
	} else if (document
		&& saveTo.isEmpty()
		&& document->size > Storage::kMaxFileInMemory) {
		return ThrowTeleError(
			ctx,
			"quota-exceeded",
			u"tg.downloadMedia: the file is over 10 MB, pass { saveTo } "
			"to save it to disk"_q);
	}
	auto check = Fn<SaveTarget()>();
	if (!saveTo.isEmpty() && !toDownloads) {
		check = PrepareSaveTarget(
			ctx,
			saveTo,
			document ? document->size : qint64(),
			u"tg.downloadMedia"_q);
		if (!check) {
			return JS_EXCEPTION;
		}
	}
	auto origin = Data::FileOrigin();
	const auto peer = (argc > 1)
		? PeerFromValue(ctx, argv[1], session->userPeerId())
		: std::nullopt;
	auto msgId = 0;
	if (argc > 2) {
		JS_ToInt32(ctx, &msgId, argv[2]);
	}
	if (peer && msgId > 0) {
		origin = Data::FileOriginMessage(FullMsgId(*peer, MsgId(msgId)));
	}
	const auto nameIn = [=](const QString &folder) {
		return document
			? DocumentFileNameForSave(document, false, QString(), QDir(folder))
			: QDir(folder).filePath(u"photo_%1.jpg"_q.arg(photo->id));
	};
	auto created = instance->newPromise();
	const auto key = created.first;
	if (!key) {
		return created.second;
	}
	const auto weak = base::make_weak(instance);
	auto abortId = int32_t();
	if (argc > 4 && JS_IsNumber(argv[4])) {
		JS_ToInt32(ctx, &abortId, argv[4]);
	}
	instance->abortable(key, abortId, [=] {
		if (const auto strong = weak.get()) {
			strong->_transfers.erase(key);
		}
	});
	const auto start = [=](const QString &target) {
		const auto owner = weak.get();
		if (!owner || !owner->_calls.contains(key)) {
			return;
		}
		auto &transfer = owner->_transfers[key];
		const auto finish = [=](QByteArray bytes, QString error) {
			crl::on_main(weak, [=] {
				const auto strong = weak.get();
				if (!strong || !strong->_transfers.contains(key)) {
					return;
				} else if (target.isEmpty() || bytes.isEmpty()) {
					strong->finishTransfer(key, bytes, error);
					return;
				}
				auto file = QFile(target);
				const auto written = file.open(QIODevice::WriteOnly)
					&& (file.write(bytes) == bytes.size());
				strong->finishSave(
					key,
					written ? target : QString(),
					u"can't write %1"_q.arg(QDir::toNativeSeparators(target)));
			});
		};
		if (document && !target.isEmpty()) {
			transfer.document = document->createMediaView();
			const auto done = [=] {
				crl::on_main(weak, [=] {
					const auto info = QFileInfo(target);
					if (const auto strong = weak.get()) {
						strong->finishSave(
							key,
							(info.exists() && info.size() > 0) ? target : QString(),
							u"the download failed"_q);
					}
				});
			};
			document->save(origin, target);
			if (!document->loading()) {
				done();
			} else {
				session->downloaderTaskFinished(
				) | rpl::filter([=] {
					return !document->loading();
				}) | rpl::take(1) | rpl::on_next(done, transfer.lifetime);
			}
		} else if (document) {
			const auto media = document->createMediaView();
			transfer.document = media;
			const auto read = [=] {
				auto bytes = media->bytes();
				if (bytes.isEmpty()) {
					auto file = QFile(document->filepath(true));
					if (file.open(QIODevice::ReadOnly)) {
						bytes = file.readAll();
					}
				}
				return bytes;
			};
			if (!media->loaded(true)) {
				document->save(origin, QString());
			}
			if (media->loaded(true)) {
				finish(read(), QString());
			} else if (!document->loading()) {
				finish(QByteArray(), u"tele couldn't start the download"_q);
			} else {
				session->downloaderTaskFinished(
				) | rpl::filter([=] {
					return media->loaded(true) || !document->loading();
				}) | rpl::take(1) | rpl::on_next([=] {
					finish(
						media->loaded(true) ? read() : QByteArray(),
						u"the download failed"_q);
				}, transfer.lifetime);
			}
		} else {
			const auto media = photo->createMediaView();
			transfer.photo = media;
			const auto read = [=] {
				return media->imageBytes(Data::PhotoSize::Large);
			};
			media->wanted(Data::PhotoSize::Large, origin);
			if (media->loaded()) {
				finish(read(), QString());
			} else {
				session->downloaderTaskFinished(
				) | rpl::filter([=] {
					return media->loaded()
						|| photo->failed(Data::PhotoSize::Large);
				}) | rpl::take(1) | rpl::on_next([=] {
					finish(
						media->loaded() ? read() : QByteArray(),
						u"the download failed"_q);
				}, transfer.lifetime);
			}
		}
		const auto timeout = (document && !target.isEmpty())
			? std::max(kTransferTimeout, crl::time(document->size / kSlowestBytesPerMs))
			: kTransferTimeout;
		base::call_delayed(timeout, owner, [=] {
			if (const auto strong = weak.get()) {
				strong->finishTransfer(key, QByteArray(), u"timed out"_q);
			}
		});
	};
	if (check) {
		crl::async([=] {
			const auto result = check();
			crl::on_main(weak, [=] {
				const auto strong = weak.get();
				if (!strong || !strong->_engine) {
					return;
				} else if (result.code) {
					strong->settle(key, false, MakeTeleError(
						strong->_engine->ctx(),
						result.code,
						result.error));
					return;
				}
				auto target = result.folder
					? nameIn(result.path)
					: result.path;
				if (ShortcutName(target)) {
					target += u".download"_q;
				}
				SkipDownloadRecording(target);
				start(target);
			});
		});
	} else if (toDownloads) {
		const auto path = Core::App().settings().downloadPath();
		auto folder = (path.isEmpty() || path == u"tmp"_q)
			? File::DefaultDownloadPath(session)
			: path;
		if (peer) {
			folder = ChatDownloadPath(session, *peer, folder);
		}
		QDir().mkpath(folder);
		start(nameIn(folder));
	} else {
		start(QString());
	}
	return created.second;
}

void Instance::finishSave(int key, QString path, QString error) {
	if (path.isEmpty()) {
		finishTransfer(key, QByteArray(), error);
		return;
	}
	const auto i = _transfers.find(key);
	if (i == end(_transfers) || !_engine) {
		return;
	}
	_transfers.erase(i);
	settle(key, true, NewString(_engine->ctx(), path));
}

namespace {

[[nodiscard]] JSValue TextValue(
		JSContext *ctx,
		not_null<Main::Session*> session,
		const TextWithTags &value) {
	const auto entities = Api::EntitiesToMTP(
		session,
		TextUtilities::ConvertTextTagsToEntities(value.tags),
		Api::ConvertOption::SkipLocal);
	auto buffer = mtpBuffer();
	entities.write(buffer);
	auto decoded = DecodeTl(ctx, Bytes(buffer), "Vector<MessageEntity>");
	auto result = JS_NewObject(ctx);
	JS_SetPropertyStr(ctx, result, "text", NewString(ctx, value.text));
	JS_SetPropertyStr(
		ctx,
		result,
		"entities",
		decoded.error.empty() ? decoded.value : JS_NewArray(ctx));
	return result;
}

[[nodiscard]] QString GroupName(SettingsGroup group) {
	switch (group) {
	case SettingsGroup::Settings: return u"settings"_q;
	case SettingsGroup::People: return u"people"_q;
	case SettingsGroup::Device: return u"device"_q;
	}
	return u"settings"_q;
}

[[nodiscard]] JSValue SettingValue(JSContext *ctx, const SettingInfo &info) {
	return (info.kind == u"toggle"_q)
		? JS_NewBool(ctx, info.flag)
		: NewString(ctx, info.text);
}

} // namespace

JSValue Instance::NativeApp(
		JSContext *ctx,
		JSValueConst self,
		int argc,
		JSValueConst *argv,
		int magic) {
	const auto instance = From(ctx);
	if (!instance) {
		return JS_ThrowInternalError(ctx, "the script was stopped");
	}
	const auto session = instance->_session;
	const auto window = WindowOf(session);
	const auto given = [&](int index) {
		return argc > index
			&& !JS_IsNull(argv[index])
			&& !JS_IsUndefined(argv[index]);
	};
	const auto peerAt = [&](int index) -> PeerData* {
		const auto id = given(index)
			? PeerFromValue(ctx, argv[index], session->user()->id)
			: std::nullopt;
		return id ? session->data().peerLoaded(*id) : nullptr;
	};
	const auto activePeer = [&]() -> PeerData* {
		return window ? window->activeChatCurrent().peer() : nullptr;
	};
	const auto later = [&](Fn<void(not_null<Window::SessionController*>)> fn) {
		if (!window) {
			return ThrowTeleError(
				ctx,
				"unsupported",
				u"this account has no window"_q);
		}
		const auto weak = base::make_weak(window);
		crl::on_main(weak, [=] {
			if (const auto strong = weak.get()) {
				fn(strong);
			}
		});
		return JS_UNDEFINED;
	};
	const auto enroll = [&](Kind kind, JSValueConst fn) {
		const auto id = NextRegistrationId();
		instance->_registrations.emplace(id, Registration{
			.kind = kind,
			.fn = JS_DupValue(ctx, fn),
		});
		return id;
	};
	switch (magic) {
	case 0:
	case 1: {
		const auto peer = peerAt(0);
		if (!peer) {
			return JS_ThrowTypeError(ctx, "this peer isn't in tele's cache");
		}
		auto msg = std::int64_t();
		auto topic = std::int64_t();
		if (magic == 0 && given(1) && JS_ToInt64(ctx, &msg, argv[1])) {
			return JS_EXCEPTION;
		} else if (magic == 0 && given(2) && JS_ToInt64(ctx, &topic, argv[2])) {
			return JS_EXCEPTION;
		} else if (topic && !peer->isForum()) {
			return JS_ThrowTypeError(
				ctx,
				"tg.ui.openChat: this chat has no topics");
		}
		const auto peerId = peer->id;
		return later([=](not_null<Window::SessionController*> window) {
			if (topic) {
				OpenTopic(window, peer, MsgId(topic), MsgId(msg));
			} else if (magic == 0) {
				window->showPeerHistory(
					peerId,
					Window::SectionShow::Way::ClearStack,
					msg ? MsgId(msg) : ShowAtUnreadMsgId);
			} else {
				window->showPeerInfo(peerId);
			}
		});
	}
	case 2: {
		const auto used = session
			? session
			: window
			? &window->session()
			: nullptr;
		if (!used) {
			return ThrowTeleError(
				ctx,
				"unsupported",
				u"tg.ui.openSettings: no account is logged in"_q);
		}
		return OpenSettings(
			ctx,
			used,
			window,
			given(0) ? ToStd(ctx, argv[0]) : std::string("main"));
	}
	case 3:
		return later([](not_null<Window::SessionController*> window) {
			window->showBackFromStack();
		});
	case 4: {
		auto result = JS_NewObject(ctx);
		const auto peer = activePeer();
		const auto key = window ? window->activeChatCurrent() : Dialogs::Key();
		const auto topic = key.topic();
		const auto sublist = key.sublist();
		JS_SetPropertyStr(
			ctx,
			result,
			"chatId",
			peer ? JS_NewBigInt64(ctx, MarkedId(peer->id)) : JS_NULL);
		JS_SetPropertyStr(
			ctx,
			result,
			"topicId",
			topic ? JS_NewInt64(ctx, topic->rootId().bare) : JS_NULL);
		JS_SetPropertyStr(
			ctx,
			result,
			"sublistPeerId",
			(sublist
				? JS_NewBigInt64(ctx, MarkedId(sublist->sublistPeer()->id))
				: JS_NULL));
		JS_SetPropertyStr(
			ctx,
			result,
			"windowActive",
			JS_NewBool(ctx, window && window->widget()->isActive()));
		return result;
	}
	case 5:
		if (argc < 1 || !JS_IsFunction(ctx, argv[0])) {
			return JS_ThrowTypeError(ctx, "tg.ui.onChatOpened(function)");
		} else {
			const auto id = enroll(Kind::ChatOpened, argv[0]);
			instance->watchChats();
			return instance->disposer(id);
		}
	case 6:
	case 7:
	case 8: {
		const auto reading = (magic == 6);
		const auto what = reading
			? "tg.compose.get"
			: (magic == 7)
			? "tg.compose.set"
			: "tg.compose.insert";
		const auto capability = reading
			? Capability::AccountRead
			: Capability::AccountWrite;
		if (!instance->_permissions.allows(capability, "draft")) {
			return ThrowNotGranted(
				ctx,
				QString::fromLatin1(what),
				GrantText(capability, "draft"));
		}
		const auto index = reading ? 0 : 1;
		const auto peer = given(index) ? peerAt(index) : activePeer();
		const auto found = peer
			? FindComposeField(not_null(peer))
			: std::optional<ComposeField>();
		if (!found) {
			return reading ? JS_NULL : JS_FALSE;
		}
		const auto field = found->field;
		if (reading) {
			auto text = TextValue(ctx, session, field->getTextWithTags());
			auto result = JS_NewObject(ctx);
			JS_SetPropertyStr(
				ctx,
				result,
				"chatId",
				JS_NewBigInt64(ctx, MarkedId(found->peer->id)));
			JS_SetPropertyStr(ctx, result, "text", text);
			return result;
		}
		auto text = (argc > 0)
			? instance->textFromValue(argv[0], QString::fromLatin1(what))
			: std::optional<TextWithTags>();
		if (!text) {
			return JS_ThrowTypeError(
				ctx,
				"%s needs a string or { text, entities }",
				what);
		}
		if (magic == 7) {
			field->setTextWithTags(*text);
			field->setCursorPosition(int(text->text.size()));
		} else {
			const auto position = field->textCursor().position();
			auto result = field->getTextWithTagsPart(0, position);
			AppendTextWithTags(result, *text);
			const auto cursor = int(result.text.size());
			AppendTextWithTags(result, field->getTextWithTagsPart(position));
			field->setTextWithTags(result);
			field->setCursorPosition(cursor);
		}
		return JS_TRUE;
	}
	case 9:
		if (argc < 1 || !JS_IsFunction(ctx, argv[0])) {
			return JS_ThrowTypeError(ctx, "tg.compose.onInput(function)");
		} else if (!instance->_permissions.allows(
				Capability::AccountRead,
				"draft")) {
			return ThrowNotGranted(
				ctx,
				u"tg.compose.onInput"_q,
				GrantText(Capability::AccountRead, "draft"));
		} else {
			const auto id = enroll(Kind::ComposeInput, argv[0]);
			instance->watchCompose();
			return instance->disposer(id);
		}
	case 10: {
		if (argc < 2 || !JS_IsString(argv[0]) || !JS_IsFunction(ctx, argv[1])) {
			return JS_ThrowTypeError(
				ctx,
				"tg.registerShortcut(keys, function)");
		}
		const auto keys = FromStd(ToStd(ctx, argv[0]));
		const auto sequence = QKeySequence::fromString(
			keys,
			QKeySequence::PortableText);
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
		const auto first = sequence.isEmpty()
			? 0
			: sequence[0].toCombined();
#else // Qt >= 6.0.0
		const auto first = sequence.isEmpty() ? 0 : sequence[0];
#endif // Qt < 6.0.0
		if (sequence.isEmpty() || first == Qt::Key_unknown) {
			return JS_ThrowTypeError(
				ctx,
				"tg.registerShortcut: '%s' isn't a key sequence like "
				"'Ctrl+Shift+K'",
				keys.toUtf8().constData());
		}
		const auto id = enroll(Kind::Shortcut, argv[1]);
		instance->_registrations[id].key = sequence.toString(
			QKeySequence::PortableText);
		instance->attachShortcut(id);
		return instance->disposer(id);
	}
	case 11:
	case 12: {
		const auto link = (magic == 11);
		const auto what = link
			? "tg.interceptLink"
			: "tg.interceptNotification";
		const auto capability = link
			? Capability::InterceptLink
			: Capability::InterceptNotification;
		if (argc < 1 || !JS_IsFunction(ctx, argv[0])) {
			return JS_ThrowTypeError(ctx, "%s(function)", what);
		} else if (!instance->_permissions.any(capability)) {
			return ThrowNotGranted(
				ctx,
				QString::fromLatin1(what),
				GrantText(capability, {}));
		}
		const auto id = enroll(
			link ? Kind::Link : Kind::Notification,
			argv[0]);
		return instance->disposer(id);
	}
	case 13:
	case 14: {
		const auto saving = (magic == 14);
		const auto options = given(saving ? 1 : 0)
			? argv[saving ? 1 : 0]
			: JS_UNDEFINED;
		const auto object = JS_IsObject(options);
		const auto title = object
			? StringProperty(ctx, options, "title")
			: QString();
		const auto filterText = object
			? StringProperty(ctx, options, "filter")
			: QString();
		auto bytes = QByteArray();
		if (saving) {
			if (argc > 0 && JS_IsString(argv[0])) {
				bytes = QByteArray::fromStdString(ToStd(ctx, argv[0]));
			} else if (argc > 0
				&& JS_GetTypedArrayType(argv[0]) == JS_TYPED_ARRAY_UINT8) {
				auto size = std::size_t();
				const auto data = JS_GetUint8Array(ctx, &size, argv[0]);
				bytes = QByteArray(
					reinterpret_cast<const char*>(data),
					int(size));
			} else {
				return JS_ThrowTypeError(
					ctx,
					"tg.ui.saveFile needs a Uint8Array or a string");
			}
		}
		if (!window) {
			return ThrowTeleError(
				ctx,
				"unsupported",
				u"this account has no window"_q);
		} else if (!instance->allowWindow()) {
			return ThrowTooManyWindows(ctx);
		}
		auto created = instance->newPromise();
		const auto key = created.first;
		if (!key) {
			return created.second;
		}
		const auto caption = title.isEmpty() ? instance->_name : title;
		const auto filter = filterText.isEmpty()
			? FileDialog::AllFilesFilter()
			: filterText;
		const auto parent = QPointer<QWidget>(window->widget().get());
		const auto weak = base::make_weak(instance);
		const auto cancel = [=] {
			if (const auto strong = weak.get(); strong && strong->_engine) {
				strong->settle(key, true, JS_NULL);
			}
		};
		if (saving) {
			const auto name = object
				? StringProperty(ctx, options, "name")
				: QString();
			const auto save = [=] {
				FileDialog::GetWritePath(parent, caption, filter, name, [=](
						QString &&path) {
					const auto strong = weak.get();
					if (!strong || !strong->_engine) {
						return;
					} else if (path.isEmpty()) {
						strong->settle(key, true, JS_NULL);
						return;
					}
					auto file = QFile(path);
					const auto ctx = strong->_engine->ctx();
					if (!file.open(QIODevice::WriteOnly)
						|| file.write(bytes) != bytes.size()) {
						strong->settle(key, false, MakeTypeError(
							ctx,
							u"tg.ui.saveFile: can't write "_q + path));
						return;
					}
					strong->settle(key, true, NewString(ctx, path));
				}, cancel);
			};
			const auto show = window->uiShow();
			const auto script = instance->_name;
			crl::on_main(weak, [=] {
				if constexpr (::Platform::IsMobile()) {
					ConfirmScriptSave(
						show,
						script,
						name,
						bytes.size(),
						save,
						cancel);
				} else {
					save();
				}
			});
		} else {
			const auto multiple = object
				&& BoolProperty(ctx, options, "multiple");
			const auto done = [=](FileDialog::OpenResult &&result) {
				const auto strong = weak.get();
				if (!strong || !strong->_engine) {
					return;
				}
				const auto ctx = strong->_engine->ctx();
				if constexpr (::Platform::IsMobile()) {
					auto size = qint64(result.remoteContent.size());
					for (const auto &path : result.paths) {
						size += QFileInfo(path).size();
					}
					if (size > kReadLimit) {
						strong->settle(key, false, MakeTeleError(
							ctx,
							"quota-exceeded",
							u"tg.ui.openFile: over %1 MB"_q.arg(
								kReadLimit / (1024 * 1024))));
						return;
					}
				}
				auto list = JS_NewArray(ctx);
				auto index = std::uint32_t();
				const auto add = [&](
						const QString &name,
						const QString &path,
						const QByteArray &content) {
					auto entry = JS_NewObject(ctx);
					JS_SetPropertyStr(ctx, entry, "name", NewString(ctx, name));
					JS_SetPropertyStr(ctx, entry, "path", NewString(ctx, path));
					JS_SetPropertyStr(
						ctx,
						entry,
						"bytes",
						JS_NewUint8ArrayCopy(
							ctx,
							reinterpret_cast<const uint8_t*>(
								content.constData()),
							content.size()));
					JS_SetPropertyUint32(ctx, list, index++, entry);
				};
				for (const auto &path : result.paths) {
					auto file = QFile(path);
					if (file.open(QIODevice::ReadOnly)) {
						add(QFileInfo(path).fileName(), path, file.readAll());
					}
				}
				if (result.paths.isEmpty() && !result.remoteContent.isEmpty()) {
					add(QString(), QString(), result.remoteContent);
				}
				if (!index) {
					JS_FreeValue(ctx, list);
					strong->settle(key, true, JS_NULL);
					return;
				}
				strong->settle(key, true, list);
			};
			crl::on_main(weak, [=] {
				if (multiple) {
					FileDialog::GetOpenPaths(parent, caption, filter, done, cancel);
				} else {
					FileDialog::GetOpenPath(parent, caption, filter, done, cancel);
				}
			});
		}
		return created.second;
	}
	case 15:
	case 16: {
		const auto button = (magic == 15);
		const auto what = button
			? "tg.registerButton"
			: "tg.registerProfileRow";
		if (argc < 1 || !JS_IsObject(argv[0])) {
			return JS_ThrowTypeError(ctx, "%s needs an options object", what);
		}
		const auto options = argv[0];
		const auto label = StringProperty(
			ctx,
			options,
			button ? "icon" : "label");
		auto first = JS_GetPropertyStr(
			ctx,
			options,
			button ? "onClick" : "value");
		auto second = JS_GetPropertyStr(ctx, options, "onClick");
		const auto valid = !label.isEmpty()
			&& JS_IsFunction(ctx, first)
			&& (button
				|| JS_IsUndefined(second)
				|| JS_IsFunction(ctx, second));
		if (!valid) {
			JS_FreeValue(ctx, first);
			JS_FreeValue(ctx, second);
			return JS_ThrowTypeError(
				ctx,
				button
					? "tg.registerButton needs an icon and an onClick function"
					: "tg.registerProfileRow needs a label, a value "
						"function and maybe an onClick function");
		}
		auto place = ButtonPlace::Header;
		auto chats = std::vector<std::string>();
		if (button) {
			const auto where = StringProperty(ctx, options, "place");
			if (where == u"compose"_q) {
				place = ButtonPlace::Compose;
			} else if (!where.isEmpty() && where != u"header"_q) {
				JS_FreeValue(ctx, first);
				JS_FreeValue(ctx, second);
				return JS_ThrowTypeError(
					ctx,
					"tg.registerButton: place is 'header' or 'compose'");
			}
			auto list = JS_GetPropertyStr(ctx, options, "chats");
			auto length = std::int64_t();
			if (JS_IsArray(list) && JS_GetLength(ctx, list, &length) >= 0) {
				for (auto i = std::int64_t(); i != length; ++i) {
					auto item = JS_GetPropertyUint32(
						ctx,
						list,
						std::uint32_t(i));
					chats.push_back(ToStd(ctx, item));
					JS_FreeValue(ctx, item);
				}
			}
			JS_FreeValue(ctx, list);
			for (const auto &chat : chats) {
				if (chat != "all"
					&& chat != "private"
					&& chat != "groups"
					&& chat != "channels") {
					JS_FreeValue(ctx, first);
					JS_FreeValue(ctx, second);
					return JS_ThrowTypeError(
						ctx,
						"tg.registerButton: %s is not all, private, groups "
						"or channels",
						chat.c_str());
				}
			}
		}
		const auto id = enroll(
			button ? Kind::Button : Kind::ProfileRow,
			first);
		auto &registration = instance->_registrations[id];
		registration.text = label;
		if (!button && JS_IsFunction(ctx, second)) {
			registration.visible = JS_DupValue(ctx, second);
		}
		JS_FreeValue(ctx, first);
		JS_FreeValue(ctx, second);
		if (button) {
			const auto weak = base::make_weak(instance);
			RegisterScriptButton(session, {
				.owner = instance,
				.id = QString::number(id),
				.place = place,
				.icon = label,
				.tooltip = StringProperty(ctx, options, "tooltip"),
				.chats = std::move(chats),
				.click = [=](not_null<PeerData*> peer) {
					const auto alive = weak.get();
					if (!alive) {
						return;
					}
					const auto peerId = peer->id;
					crl::on_main(alive, [=] {
						const auto strong = weak.get();
						if (!strong || !strong->_engine) {
							return;
						}
						const auto target = strong->_session->data().peer(
							peerId);
						strong->callOne(
							id,
							false,
							strong->actionContext({ .peer = target }),
							u"button"_q);
					});
				},
			});
		}
		return instance->disposer(id);
	}
	}
	return JS_UNDEFINED;
}

void Instance::callOne(
		int id,
		bool second,
		JSValue payload,
		const QString &where) {
	const auto i = _registrations.find(id);
	if (!_engine || i == end(_registrations)) {
		if (_engine) {
			JS_FreeValue(_engine->ctx(), payload);
		}
		return;
	}
	const auto ctx = _engine->ctx();
	auto fn = JS_DupValue(ctx, second ? i->second.visible : i->second.fn);
	JSValueConst args[] = { payload };
	JS_FreeValue(ctx, invoke(fn, args, kListenerBudget, where));
	if (_engine) {
		JS_FreeValue(ctx, fn);
		JS_FreeValue(ctx, payload);
		_engine->drain();
	}
}

std::vector<Instance::ProfileRowSpec> Instance::profileRows() const {
	auto result = std::vector<ProfileRowSpec>();
	if (!_started) {
		return result;
	}
	for (const auto &[id, registration] : _registrations) {
		if (registration.kind == Kind::ProfileRow) {
			result.push_back({
				.id = id,
				.label = registration.text,
				.clickable = JS_IsFunction(
					_engine->ctx(),
					registration.visible),
			});
		}
	}
	return result;
}

void Instance::profileRowValue(
		int id,
		not_null<PeerData*> peer,
		Fn<void(std::optional<QString>)> done) {
	if (!_engine || !_registrations.contains(id)) {
		done(std::nullopt);
		return;
	}
	runGate(
		Kind::ProfileRow,
		"__teleRunProfileRow",
		peerInfo(peer),
		u"profile row"_q,
		QString(),
		std::move(done),
		id);
}

void Instance::profileRowClick(int id, not_null<PeerData*> peer) {
	if (!_engine) {
		return;
	}
	callOne(id, true, peerInfo(peer), u"profile row"_q);
}

void Instance::callRegistered(
		Kind kind,
		JSValue payload,
		const QString &where) {
	if (!_engine) {
		return;
	}
	const auto ctx = _engine->ctx();
	auto fns = std::vector<JSValue>();
	for (const auto &[key, registration] : _registrations) {
		if (registration.kind == kind) {
			fns.push_back(JS_DupValue(ctx, registration.fn));
		}
	}
	for (const auto fn : fns) {
		if (!_engine) {
			break;
		}
		JSValueConst args[] = { payload };
		JS_FreeValue(ctx, invoke(fn, args, kListenerBudget, where));
	}
	if (_engine) {
		release(fns);
		JS_FreeValue(ctx, payload);
		_engine->drain();
	}
}

void Instance::watchChats() {
	if (_watchingChats || !_engine) {
		return;
	}
	const auto window = WindowOf(_session);
	if (!window) {
		base::call_delayed(1000, this, [=] {
			watchChats();
		});
		return;
	}
	_watchingChats = true;
	window->activeChatValue(
	) | rpl::skip(1) | rpl::on_next([=](Dialogs::Key key) {
		const auto peer = key.peer();
		const auto peerId = peer ? peer->id : PeerId();
		crl::on_main(this, [=] {
			if (!_engine) {
				return;
			}
			const auto ctx = _engine->ctx();
			const auto loaded = peerId
				? _session->data().peerLoaded(peerId)
				: nullptr;
			auto payload = JS_NewObject(ctx);
			JS_SetPropertyStr(
				ctx,
				payload,
				"chatId",
				loaded ? JS_NewBigInt64(ctx, MarkedId(peerId)) : JS_NULL);
			JS_SetPropertyStr(
				ctx,
				payload,
				"chat",
				loaded ? peerInfo(loaded) : JS_NULL);
			callRegistered(Kind::ChatOpened, payload, u"onChatOpened"_q);
		});
	}, _chatsLifetime);
}

JSValue Instance::NativeData(
		JSContext *ctx,
		JSValueConst self,
		int argc,
		JSValueConst *argv,
		int magic) {
	static constexpr auto names = std::array{
		"tg.local.dialogs",
		"tg.local.unread",
		"tg.local.folders",
		"tg.local.draft",
	};
	const auto local = (magic < int(names.size()));
	const auto instance = !local
		? From(ctx)
		: Permitted(
			ctx,
			Capability::AccountRead,
			(magic == 3) ? "draft" : "dialogs",
			names[magic]);
	if (!instance) {
		return local
			? JS_EXCEPTION
			: JS_ThrowInternalError(ctx, "the script was stopped");
	}
	const auto session = instance->_session;
	const auto owner = session ? &session->data() : nullptr;
	const auto setInt = [&](JSValueConst object, const char *name, int value) {
		JS_SetPropertyStr(ctx, object, name, JS_NewInt32(ctx, value));
	};
	if ((magic == 9 || magic == 10)
		&& !instance->_permissions.allows(Capability::Scripts, {})) {
		return ThrowNotGranted(
			ctx,
			(magic == 9) ? u"tg.scripts.emit"_q : u"tg.scripts.on"_q,
			GrantText(Capability::Scripts, {}));
	}
	switch (magic) {
	case 0: {
		const auto options = (argc > 0) ? argv[0] : JS_UNDEFINED;
		auto folder = JS_IsObject(options)
			? JS_GetPropertyStr(ctx, options, "folder")
			: JS_UNDEFINED;
		auto limitValue = JS_IsObject(options)
			? JS_GetPropertyStr(ctx, options, "limit")
			: JS_UNDEFINED;
		auto limit = int64_t(-1);
		if (!JS_IsUndefined(limitValue)
			&& (JS_ToInt64(ctx, &limit, limitValue) < 0 || limit < 0)) {
			limit = -2;
		}
		JS_FreeValue(ctx, limitValue);
		auto filterId = FilterId();
		auto archive = false;
		auto valid = (limit != -2);
		if (JS_IsString(folder)) {
			const auto name = FromStd(ToStd(ctx, folder));
			archive = (name == u"archive"_q);
			valid = valid && (archive || name == u"main"_q);
		} else if (JS_IsNumber(folder)) {
			auto id = int32_t();
			JS_ToInt32(ctx, &id, folder);
			filterId = FilterId(id);
			valid = valid && ranges::contains(
				owner->chatsFilters().list(),
				filterId,
				&Data::ChatFilter::id);
		} else if (!JS_IsUndefined(folder)) {
			valid = false;
		}
		JS_FreeValue(ctx, folder);
		if (!valid) {
			return JS_ThrowTypeError(
				ctx,
				"tg.local.dialogs: folder is 'main', 'archive' or a folder "
				"id from tg.local.folders(), limit is a number");
		}
		const auto list = filterId
			? owner->chatsFilters().chatsList(filterId)
			: owner->chatsList(archive
				? owner->folderLoaded(Data::Folder::kId)
				: nullptr);
		auto result = JS_NewArray(ctx);
		auto index = uint32_t();
		for (const auto &row : *list->indexed()) {
			if (limit >= 0 && index >= uint64_t(limit)) {
				break;
			}
			const auto history = row->history();
			if (!history) {
				continue;
			}
			auto item = JS_NewObject(ctx);
			JS_SetPropertyStr(
				ctx,
				item,
				"chat",
				instance->peerInfo(history->peer));
			setInt(item, "unread", history->unreadCount());
			JS_SetPropertyStr(
				ctx,
				item,
				"unreadMark",
				JS_NewBool(ctx, history->unreadMark()));
			setInt(item, "mentions", history->unreadMentions().count(0));
			setInt(item, "reactions", history->unreadReactions().count(0));
			JS_SetPropertyStr(
				ctx,
				item,
				"muted",
				JS_NewBool(ctx, history->muted()));
			JS_SetPropertyStr(
				ctx,
				item,
				"pinned",
				JS_NewBool(ctx, history->isPinnedDialog(filterId)));
			JS_SetPropertyStr(
				ctx,
				item,
				"archived",
				JS_NewBool(ctx, history->folder() != nullptr));
			setInt(item, "date", int(history->chatListTimeId()));
			if (const auto last = history->chatListMessage()) {
				JS_SetPropertyStr(
					ctx,
					item,
					"lastMessageId",
					JS_NewInt64(ctx, last->id.bare));
			}
			JS_SetPropertyUint32(ctx, result, index++, item);
		}
		return result;
	}
	case 1: {
		const auto state = owner->chatsList()->unreadState();
		auto result = JS_NewObject(ctx);
		setInt(result, "messages", state.messages);
		setInt(result, "messagesMuted", state.messagesMuted);
		setInt(result, "chats", state.chats);
		setInt(result, "chatsMuted", state.chatsMuted);
		setInt(result, "marks", state.marks);
		setInt(result, "mentions", state.mentions);
		setInt(result, "reactions", state.reactions);
		setInt(result, "badge", owner->unreadBadge());
		JS_SetPropertyStr(
			ctx,
			result,
			"badgeMuted",
			JS_NewBool(ctx, owner->unreadBadgeMuted()));
		return result;
	}
	case 2: {
		auto result = JS_NewArray(ctx);
		auto index = uint32_t();
		for (const auto &filter : owner->chatsFilters().list()) {
			if (!filter.id()) {
				continue;
			}
			auto item = JS_NewObject(ctx);
			setInt(item, "id", int(filter.id()));
			JS_SetPropertyStr(
				ctx,
				item,
				"title",
				NewString(ctx, filter.title().text.text));
			JS_SetPropertyStr(
				ctx,
				item,
				"emoji",
				NewString(ctx, filter.iconEmoji()));
			auto chats = JS_NewArray(ctx);
			auto count = uint32_t();
			const auto list = owner->chatsFilters().chatsList(filter.id());
			for (const auto &row : *list->indexed()) {
				if (const auto history = row->history()) {
					JS_SetPropertyUint32(
						ctx,
						chats,
						count++,
						JS_NewBigInt64(ctx, MarkedId(history->peer->id)));
				}
			}
			JS_SetPropertyStr(ctx, item, "chats", chats);
			JS_SetPropertyUint32(ctx, result, index++, item);
		}
		return result;
	}
	case 3: {
		const auto id = (argc > 0)
			? PeerFromValue(ctx, argv[0], session->user()->id)
			: std::nullopt;
		if (!id) {
			return JS_ThrowTypeError(
				ctx,
				"tg.local.draft needs a peer, an input peer or a marked id");
		}
		const auto history = owner->historyLoaded(*id);
		const auto draft = history
			? history->localDraft(MsgId(), PeerId())
			: nullptr;
		return (draft && !draft->textWithTags.text.isEmpty())
			? TextValue(ctx, session, draft->textWithTags)
			: JS_UNDEFINED;
	}
	case 4:
	case 5: {
		const auto toObject = [&](const SettingInfo &info) {
			auto item = JS_NewObject(ctx);
			JS_SetPropertyStr(ctx, item, "id", NewString(ctx, info.id));
			JS_SetPropertyStr(ctx, item, "name", NewString(ctx, info.name));
			JS_SetPropertyStr(
				ctx,
				item,
				"description",
				NewString(ctx, info.description));
			JS_SetPropertyStr(ctx, item, "kind", NewString(ctx, info.kind));
			if (!info.choices.isEmpty()) {
				auto choices = JS_NewArray(ctx);
				for (auto i = 0; i != info.choices.size(); ++i) {
					JS_SetPropertyUint32(
						ctx,
						choices,
						uint32_t(i),
						NewString(ctx, info.choices[i]));
				}
				JS_SetPropertyStr(ctx, item, "choices", choices);
			}
			JS_SetPropertyStr(ctx, item, "value", SettingValue(ctx, info));
			JS_SetPropertyStr(
				ctx,
				item,
				"restartRequired",
				JS_NewBool(ctx, info.restartRequired));
			JS_SetPropertyStr(
				ctx,
				item,
				"group",
				NewString(ctx, GroupName(info.group)));
			return item;
		};
		if (magic == 4) {
			auto result = JS_NewArray(ctx);
			auto index = uint32_t();
			for (const auto &info : SettingsList()) {
				JS_SetPropertyUint32(ctx, result, index++, toObject(info));
			}
			return result;
		}
		const auto found = (argc > 0 && JS_IsString(argv[0]))
			? FindSetting(FromStd(ToStd(ctx, argv[0])))
			: std::nullopt;
		return found ? toObject(*found) : JS_UNDEFINED;
	}
	case 6: {
		if (!instance->_permissions.allows(Capability::Options, {})) {
			return ThrowNotGranted(
				ctx,
				u"tg.options.set"_q,
				GrantText(Capability::Options, {}));
		} else if (argc < 2 || !JS_IsString(argv[0])) {
			return JS_ThrowTypeError(ctx, "tg.options.set(id, value)");
		}
		const auto id = FromStd(ToStd(ctx, argv[0]));
		const auto value = JS_IsBool(argv[1])
			? QJsonValue(JS_ToBool(ctx, argv[1]) != 0)
			: JS_IsString(argv[1])
			? QJsonValue(FromStd(ToStd(ctx, argv[1])))
			: QJsonValue(QJsonValue::Undefined);
		if (value.isUndefined()) {
			return JS_ThrowTypeError(
				ctx,
				"tg.options.set: the value is a boolean or a string");
		}
		auto restart = false;
		const auto error = ChangeSetting(id, value, restart);
		if (!error.isEmpty()) {
			const auto text = (u"tg.options.set: "_q + error).toStdString();
			return JS_ThrowTypeError(ctx, "%s", text.c_str());
		}
		auto result = JS_NewObject(ctx);
		JS_SetPropertyStr(ctx, result, "restart", JS_NewBool(ctx, restart));
		return result;
	}
	case 8: {
		auto result = JS_NewArray(ctx);
		auto index = uint32_t();
		for (const auto &script : Scripts(session)) {
			auto item = JS_NewObject(ctx);
			JS_SetPropertyStr(ctx, item, "id", NewString(ctx, script.id));
			JS_SetPropertyStr(ctx, item, "name", NewString(ctx, script.name));
			JS_SetPropertyStr(
				ctx,
				item,
				"version",
				NewString(ctx, script.version));
			JS_SetPropertyStr(
				ctx,
				item,
				"running",
				JS_NewBool(ctx, script.running));
			JS_SetPropertyStr(
				ctx,
				item,
				"self",
				JS_NewBool(ctx, script.id == instance->_file.id));
			JS_SetPropertyUint32(ctx, result, index++, item);
		}
		return result;
	}
	case 9: {
		if (argc < 1 || !JS_IsString(argv[0])) {
			return JS_ThrowTypeError(
				ctx,
				"tg.scripts.emit(event, data?, { to? })");
		}
		const auto event = FromStd(ToStd(ctx, argv[0]));
		JSValueConst args[] = { (argc > 1) ? argv[1] : JS_NULL };
		auto text = CallGlobal(ctx, "__teleStore", args);
		if (JS_IsException(text)) {
			return text;
		}
		auto size = std::size_t();
		const auto chars = JS_ToCStringLen(ctx, &size, text);
		auto bytes = chars ? QByteArray(chars, int(size)) : QByteArray();
		if (chars) {
			JS_FreeCString(ctx, chars);
		}
		JS_FreeValue(ctx, text);
		const auto target = (argc > 2 && JS_IsString(argv[2]))
			? FromStd(ToStd(ctx, argv[2]))
			: QString();
		return JS_NewInt32(
			ctx,
			EmitScriptEvent(
				session,
				instance->_file.id,
				instance->_name,
				event,
				bytes,
				target));
	}
	case 10: {
		if (argc < 2 || !JS_IsString(argv[0]) || !JS_IsFunction(ctx, argv[1])) {
			return JS_ThrowTypeError(ctx, "tg.scripts.on(event, function)");
		}
		const auto id = NextRegistrationId();
		instance->_registrations.emplace(id, Registration{
			.kind = Kind::ScriptEvent,
			.fn = JS_DupValue(ctx, argv[1]),
			.key = FromStd(ToStd(ctx, argv[0])),
		});
		return instance->disposer(id);
	}
	case 11:
		return instance->connectionValue(ctx);
	case 14:
		return JS_NewBool(ctx, owner->chatsListLoaded());
	case 15: {
		const auto id = (argc > 0)
			? PeerFromValue(ctx, argv[0], session->user()->id)
			: std::nullopt;
		const auto peer = id ? owner->peerLoaded(*id) : nullptr;
		if (!peer) {
			return JS_UNDEFINED;
		}
		auto buffer = mtpBuffer();
		peer->input().write(buffer);
		auto decoded = DecodeTl(ctx, Bytes(buffer), "InputPeer");
		if (!decoded.error.empty()) {
			return JS_UNDEFINED;
		}
		auto result = JS_NewObject(ctx);
		JS_SetPropertyStr(ctx, result, "input", decoded.value);
		JS_SetPropertyStr(
			ctx,
			result,
			"kind",
			JS_NewString(ctx, peer->isUser()
				? (peer->asUser()->isBot() ? "bot" : "user")
				: peer->isChat()
				? "chat"
				: (peer->isMegagroup() || peer->isGigagroup())
				? "supergroup"
				: "channel"));
		return result;
	}
	case 12:
	case 13: {
		if (argc < 1 || !JS_IsFunction(ctx, argv[0])) {
			return JS_ThrowTypeError(
				ctx,
				(magic == 12)
					? "tg.onConnectionChange(function)"
					: "tg.onWake(function)");
		}
		const auto id = NextRegistrationId();
		instance->_registrations.emplace(id, Registration{
			.kind = (magic == 12) ? Kind::Connection : Kind::Wake,
			.fn = JS_DupValue(ctx, argv[0]),
		});
		if (magic == 12) {
			instance->watchConnection();
		} else {
			instance->watchWake();
		}
		return instance->disposer(id);
	}
	case 7: {
		if (argc < 1 || !JS_IsFunction(ctx, argv[0])) {
			return JS_ThrowTypeError(ctx, "tg.options.onChange(function)");
		}
		const auto id = NextRegistrationId();
		instance->_registrations.emplace(id, Registration{
			.kind = Kind::OptionChange,
			.fn = JS_DupValue(ctx, argv[0]),
		});
		instance->watchOptions();
		return instance->disposer(id);
	}
	case 16: {
		const auto timings = instance->timings();
		auto sorted = std::vector<std::pair<QString, HookTiming>>();
		sorted.reserve(timings.hooks.size());
		for (const auto &[name, timing] : timings.hooks) {
			sorted.emplace_back(name, timing);
		}
		ranges::sort(sorted, ranges::greater(), [](const auto &pair) {
			return pair.second.total;
		});
		const auto ms = [&](crl::profile_time value) {
			return JS_NewFloat64(ctx, value / 1000.);
		};
		auto hooks = JS_NewArray(ctx);
		auto calls = std::int64_t();
		auto total = crl::profile_time();
		auto index = uint32_t();
		for (const auto &[name, timing] : sorted) {
			auto item = JS_NewObject(ctx);
			JS_SetPropertyStr(ctx, item, "name", NewString(ctx, name));
			JS_SetPropertyStr(
				ctx,
				item,
				"calls",
				JS_NewInt64(ctx, timing.calls));
			JS_SetPropertyStr(ctx, item, "total", ms(timing.total));
			JS_SetPropertyStr(ctx, item, "max", ms(timing.max));
			JS_SetPropertyUint32(ctx, hooks, index++, item);
			calls += timing.calls;
			total += timing.total;
		}
		auto result = JS_NewObject(ctx);
		JS_SetPropertyStr(ctx, result, "hooks", hooks);
		JS_SetPropertyStr(ctx, result, "calls", JS_NewInt64(ctx, calls));
		JS_SetPropertyStr(ctx, result, "total", ms(total));
		if (timings.slowName.isEmpty()) {
			JS_SetPropertyStr(ctx, result, "lastSlow", JS_NULL);
		} else {
			auto slow = JS_NewObject(ctx);
			JS_SetPropertyStr(
				ctx,
				slow,
				"name",
				NewString(ctx, timings.slowName));
			JS_SetPropertyStr(ctx, slow, "duration", ms(timings.slowDuration));
			JS_SetPropertyStr(
				ctx,
				slow,
				"at",
				JS_NewInt64(ctx, timings.slowAt));
			JS_SetPropertyStr(ctx, result, "lastSlow", slow);
		}
		return result;
	}
	}
	return JS_UNDEFINED;
}

JSValue Instance::connectionValue(JSContext *ctx) const {
	const auto state = _session->account().mtp().dcstate();
	auto result = JS_NewObject(ctx);
	JS_SetPropertyStr(
		ctx,
		result,
		"state",
		NewString(ctx, (state == MTP::ConnectedState)
			? u"connected"_q
			: (state < 0)
			? u"waiting"_q
			: u"connecting"_q));
	if (state < 0) {
		JS_SetPropertyStr(
			ctx,
			result,
			"retryIn",
			JS_NewInt32(ctx, ((-state) / 1000) + 1));
	}
	return result;
}

void Instance::watchConnection() {
	if (_watchingConnection) {
		return;
	}
	_watchingConnection = true;
	const auto name = [=] {
		const auto state = _session->account().mtp().dcstate();
		return (state == MTP::ConnectedState)
			? u"connected"_q
			: (state < 0)
			? u"waiting"_q
			: u"connecting"_q;
	};
	_lastConnection = name();
	Core::App().settings().proxy().connectionTypeChanges(
	) | rpl::on_next([=] {
		crl::on_main(this, [=] {
			const auto now = name();
			if (!_engine || now == _lastConnection) {
				return;
			}
			_lastConnection = now;
			callRegistered(
				Kind::Connection,
				connectionValue(_engine->ctx()),
				u"onConnectionChange"_q);
		});
	}, _connectionLifetime);
}

void Instance::watchWake() {
	if (_wakeTimer) {
		return;
	}
	_lastBeat = QDateTime::currentMSecsSinceEpoch();
	_wakeTimer = std::make_unique<base::Timer>([=] { checkWake(); });
	_wakeTimer->callEach(kWakeBeat);
	Core::App().systemSleepEvents(
	) | rpl::on_next([=] {
		crl::on_main(this, [=] {
			checkWake();
		});
	}, _connectionLifetime);
}

void Instance::checkWake() {
	if (ScriptsPaused()) {
		return;
	}
	const auto now = QDateTime::currentMSecsSinceEpoch();
	const auto slept = now - _lastBeat - kWakeBeat;
	_lastBeat = now;
	if (slept < kWakeGap || !_engine) {
		return;
	}
	const auto ctx = _engine->ctx();
	auto payload = JS_NewObject(ctx);
	JS_SetPropertyStr(ctx, payload, "sleptFor", JS_NewInt64(ctx, slept));
	callRegistered(Kind::Wake, payload, u"onWake"_q);
}

namespace {

[[nodiscard]] QString CallStateName(Calls::Call::State state) {
	using State = Calls::Call::State;
	switch (state) {
	case State::Starting: return u"starting"_q;
	case State::WaitingInit: return u"waitingInit"_q;
	case State::WaitingInitAck: return u"waitingInitAck"_q;
	case State::Established: return u"established"_q;
	case State::FailedHangingUp: return u"failedHangingUp"_q;
	case State::Failed: return u"failed"_q;
	case State::HangingUp: return u"hangingUp"_q;
	case State::MigrationHangingUp: return u"migrationHangingUp"_q;
	case State::Ended: return u"ended"_q;
	case State::EndedByOtherDevice: return u"endedByOtherDevice"_q;
	case State::ExchangingKeys: return u"exchangingKeys"_q;
	case State::Waiting: return u"waiting"_q;
	case State::Requesting: return u"requesting"_q;
	case State::WaitingIncoming: return u"waitingIncoming"_q;
	case State::Ringing: return u"ringing"_q;
	case State::Busy: return u"busy"_q;
	case State::WaitingUserConfirmation: return u"waitingUserConfirmation"_q;
	}
	return u"unknown"_q;
}

[[nodiscard]] bool Playing(const Media::Player::TrackState &state) {
	return !Media::Player::IsPausedOrPausing(state.state)
		&& !Media::Player::IsStoppedOrStopping(state.state);
}

} // namespace

JSValue Instance::playerValue(JSContext *ctx) {
	const auto player = Media::Player::instance();
	const auto type = player->getActiveType();
	const auto id = player->current(type);
	const auto document = id.audio();
	if (!document) {
		return JS_NULL;
	}
	const auto state = player->getState(type);
	const auto song = document->song();
	auto result = JS_NewObject(ctx);
	JS_SetPropertyStr(
		ctx,
		result,
		"type",
		NewString(ctx, (type == AudioMsgId::Type::Voice)
			? u"voice"_q
			: (type == AudioMsgId::Type::Video)
			? u"video"_q
			: u"song"_q));
	JS_SetPropertyStr(
		ctx,
		result,
		"title",
		NewString(ctx, (song && !song->title.isEmpty())
			? song->title
			: document->filename()));
	JS_SetPropertyStr(
		ctx,
		result,
		"performer",
		NewString(ctx, song ? song->performer : QString()));
	const auto frequency = std::max(state.frequency, 1);
	JS_SetPropertyStr(
		ctx,
		result,
		"duration",
		JS_NewInt64(ctx, state.length * 1000 / frequency));
	JS_SetPropertyStr(
		ctx,
		result,
		"position",
		JS_NewInt64(ctx, state.position * 1000 / frequency));
	JS_SetPropertyStr(ctx, result, "playing", JS_NewBool(ctx, Playing(state)));
	const auto context = id.contextId();
	if (context.peer) {
		JS_SetPropertyStr(
			ctx,
			result,
			"chatId",
			JS_NewBigInt64(ctx, MarkedId(context.peer)));
		JS_SetPropertyStr(
			ctx,
			result,
			"messageId",
			JS_NewInt64(ctx, context.msg.bare));
	}
	JS_SetPropertyStr(
		ctx,
		result,
		"documentId",
		JS_NewBigInt64(ctx, int64(document->id)));
	return result;
}

JSValue Instance::callValue(JSContext *ctx) {
	const auto call = Core::App().calls().currentCall();
	if (!call || &call->user()->session() != _session) {
		return JS_NULL;
	}
	auto result = JS_NewObject(ctx);
	JS_SetPropertyStr(ctx, result, "user", peerInfo(call->user()));
	JS_SetPropertyStr(
		ctx,
		result,
		"incoming",
		JS_NewBool(ctx, call->type() == Calls::Call::Type::Incoming));
	JS_SetPropertyStr(
		ctx,
		result,
		"state",
		NewString(ctx, CallStateName(call->state())));
	JS_SetPropertyStr(ctx, result, "muted", JS_NewBool(ctx, call->muted()));
	return result;
}

void Instance::clickRegistration(
		int id,
		Fn<JSValue(JSContext*)> payload,
		const QString &where) {
	const auto i = _registrations.find(id);
	if (i == end(_registrations)
		|| !_engine
		|| !JS_IsFunction(_engine->ctx(), i->second.fn)) {
		return;
	}
	const auto ctx = _engine->ctx();
	auto fn = JS_DupValue(ctx, i->second.fn);
	auto argument = payload ? payload(ctx) : JS_UNDEFINED;
	JSValueConst args[] = { argument };
	JS_FreeValue(
		ctx,
		invoke(
			fn,
			std::span<JSValueConst>(args, payload ? 1 : 0),
			kListenerBudget,
			where));
	if (!_engine) {
		return;
	}
	JS_FreeValue(ctx, fn);
	JS_FreeValue(ctx, argument);
	_engine->drain();
}

void Instance::syncSurfaces() {
	const auto weak = base::make_weak(this);
	auto main = std::vector<AppMenuItem>();
	auto tray = std::vector<AppMenuItem>();
	auto entries = std::vector<ScriptSettingsEntry>();
	auto quick = std::vector<QuickAction>();
	const auto session = _session;
	for (const auto &[id, registration] : _registrations) {
		if (registration.kind == Kind::MenuItem) {
			auto item = AppMenuItem{
				.key = QString::number(id),
				.text = registration.text,
				.emoji = registration.extra,
				.icon = registration.icon,
				.callback = [=] {
					if (const auto strong = weak.get()) {
						strong->clickRegistration(id, nullptr, u"menu item"_q);
					}
				},
				.script = _file.id,
				.session = session,
			};
			const auto toTray = !::Platform::IsMobile()
				&& (registration.key == u"tray"_q);
			(toTray ? tray : main).push_back(
				std::move(item));
		} else if (registration.kind == Kind::SettingsEntry) {
			const auto page = registration.menu;
			entries.push_back({
				.key = QString::number(id),
				.title = registration.text,
				.emoji = registration.extra,
				.icon = registration.icon,
				.open = [=](not_null<Window::SessionController*> window) {
					const auto strong = weak.get();
					auto view = strong
						? strong->pageView(page)
						: std::optional<ScriptPageView>();
					if (view) {
						const auto title = view->title;
						ShowScriptSection(window, title, std::move(*view));
						strong->clickRegistration(
							id,
							nullptr,
							u"settings entry"_q);
					}
				},
				.session = session,
			});
		} else if (registration.kind == Kind::QuickAction) {
			const auto chats = registration.key;
			quick.push_back({
				.key = QString::number(id),
				.emoji = registration.extra,
				.tooltip = registration.text,
				.visible = [=](not_null<HistoryItem*> item) {
					const auto peer = item->history()->peer;
					if (&peer->session() != session) {
						return false;
					}
					return chats.isEmpty()
						|| (chats == u"all"_q)
						|| (chats == u"private"_q && peer->isUser())
						|| (chats == u"groups"_q
							&& (peer->isChat() || peer->isMegagroup()))
						|| (chats == u"channels"_q && peer->isBroadcast());
				},
				.callback = [=](FullMsgId message) {
					if (const auto strong = weak.get()) {
						strong->clickRegistration(id, [=](JSContext *ctx) {
							auto result = JS_NewObject(ctx);
							JS_SetPropertyStr(
								ctx,
								result,
								"chatId",
								JS_NewBigInt64(ctx, MarkedId(message.peer)));
							JS_SetPropertyStr(
								ctx,
								result,
								"messageId",
								JS_NewInt64(ctx, message.msg.bare));
							return result;
						}, u"quick action"_q);
					}
				},
			});
		}
	}
	SetScriptMainMenuItems(this, std::move(main));
	SetScriptTrayMenuItems(this, std::move(tray));
	SetScriptSettingsEntries(this, std::move(entries));
	SetScriptQuickActions(this, std::move(quick));
}

void Instance::watchTheme() {
	if (_watchingTheme) {
		return;
	}
	_watchingTheme = true;
	rpl::merge(
		Window::Theme::IsNightModeValue() | rpl::skip(1) | rpl::to_empty,
		style::PaletteChanged()
	) | rpl::on_next([=] {
		crl::on_main(this, [=] {
			if (!_engine) {
				return;
			}
			const auto ctx = _engine->ctx();
			auto payload = JS_NewObject(ctx);
			JS_SetPropertyStr(
				ctx,
				payload,
				"dark",
				JS_NewBool(ctx, Window::Theme::IsNightMode()));
			callRegistered(Kind::Theme, payload, u"app.theme.onChange"_q);
		});
	}, _systemLifetime);
}

void Instance::watchPlayer() {
	if (_watchingPlayer) {
		return;
	}
	_watchingPlayer = true;
	const auto player = Media::Player::instance();
	const auto key = [=] {
		const auto type = player->getActiveType();
		const auto id = player->current(type);
		return id.audio()
			? (QString::number(id.audio()->id)
				+ (Playing(player->getState(type)) ? u"+"_q : u"-"_q))
			: QString();
	};
	_lastPlayer = key();
	rpl::merge(
		player->trackChanged() | rpl::to_empty,
		player->updatedNotifier() | rpl::to_empty
	) | rpl::on_next([=] {
		const auto now = key();
		if (now == _lastPlayer || !_engine) {
			return;
		}
		_lastPlayer = now;
		crl::on_main(this, [=] {
			if (_engine) {
				callRegistered(
					Kind::Player,
					playerValue(_engine->ctx()),
					u"app.player.onChange"_q);
			}
		});
	}, _systemLifetime);
}

void Instance::watchCalls() {
	if (_watchingCalls) {
		return;
	}
	_watchingCalls = true;
	const auto key = [=] {
		const auto call = Core::App().calls().currentCall();
		return (!call || &call->user()->session() != _session)
			? QString()
			: (QString::number(call->user()->id.value)
				+ CallStateName(call->state())
				+ (call->muted() ? u"+"_q : u"-"_q));
	};
	_lastCall = key();
	Core::App().calls().currentCallValue(
	) | rpl::map([](Calls::Call *call) -> rpl::producer<> {
		if (!call) {
			return rpl::single(rpl::empty);
		}
		return rpl::merge(
			call->stateValue() | rpl::to_empty,
			call->mutedValue() | rpl::to_empty);
	}) | rpl::flatten_latest(
	) | rpl::on_next([=] {
		const auto now = key();
		if (now == _lastCall || !_engine) {
			return;
		}
		_lastCall = now;
		crl::on_main(this, [=] {
			if (_engine) {
				callRegistered(
					Kind::CallState,
					callValue(_engine->ctx()),
					u"calls.onChange"_q);
			}
		});
	}, _systemLifetime);
}

JSValue Instance::NativeSystem(
		JSContext *ctx,
		JSValueConst self,
		int argc,
		JSValueConst *argv,
		int magic) {
	const auto instance = From(ctx);
	if (!instance) {
		return JS_ThrowInternalError(ctx, "the script was stopped");
	}
	static const auto names = std::array<const char*, 42>{
		"tg.app.theme.get",
		"tg.app.theme.setDark",
		"tg.app.theme.color",
		"tg.app.theme.setColors",
		"tg.app.theme.onChange",
		"tg.app.window.setTitle",
		"tg.app.window.setBadge",
		"tg.app.window.flash",
		"tg.app.player.current",
		"tg.app.player",
		"tg.app.player.onChange",
		"tg.calls.current",
		"tg.calls",
		"tg.calls.start",
		"tg.calls.onChange",
		"tg.accounts.list",
		"tg.accounts.switchTo",
		"tg.unsafe.exec",
		"tg.interceptDrop",
		"tg.tele.ignored.list",
		"tg.tele.ignored.set",
		"tg.tele.ghost.get",
		"tg.tele.ghost.set",
		"tg.tele.ghost.list",
		"tg.tele.localNames.list",
		"tg.tele.localNames.set",
		"tg.ui.registerMenuItem",
		"tg.ui.registerSettingsEntry",
		"tg.ui.openSection",
		"tg.registerQuickAction",
		"tg.ui.widgets.roots",
		"widget",
		"widget.children",
		"widget.parent",
		"tg.ui.widgets.find",
		"tg.ui.widgets.observe",
		"widget.setVisible",
		"widget.setText",
		"widget.insert",
		"widget.insertRow",
		"widget.click",
		"widget.addMenuItem",
	};
	const auto capability = [&]() -> std::optional<Capability> {
		switch (magic) {
		case 1: case 3: case 5: case 6: case 7: case 9:
			return Capability::App;
		case 11: case 12: case 13: case 14:
			return Capability::Calls;
		case 15: case 16:
			return Capability::Accounts;
		case 17:
			return Capability::Exec;
		case 18:
			return Capability::InterceptDrop;
		case 20: case 22: case 25:
			return Capability::Options;
		case 30: case 31: case 32: case 33: case 34: case 35:
			return Capability::UiRead;
		case 36: case 37: case 38: case 39: case 41:
			return Capability::UiWrite;
		case 40:
			return Capability::Automate;
		}
		return std::nullopt;
	}();
	if ((magic == 19 || magic == 21 || magic == 23 || magic == 24)
		&& !instance->_permissions.allows(Capability::AccountRead, "peers")) {
		return ThrowNotGranted(
			ctx,
			QString::fromLatin1(names[magic]),
			GrantText(Capability::AccountRead, "peers"));
	}
	const auto peerAt = [&](int index) -> PeerData* {
		const auto session = instance->_session;
		const auto id = (argc > index)
			? PeerFromValue(ctx, argv[index], session->user()->id)
			: std::nullopt;
		return id ? session->data().peerLoaded(*id) : nullptr;
	};
	static const auto ghostModes = std::array{
		std::pair{ GhostOverride::Default, "default" },
		std::pair{ GhostOverride::Always, "always" },
		std::pair{ GhostOverride::Never, "never" },
	};
	const auto ghostName = [](GhostOverride mode) {
		const auto i = ranges::find(ghostModes, mode, [](const auto &pair) {
			return pair.first;
		});
		return (i != end(ghostModes)) ? i->second : "default";
	};
	if (capability && !instance->_permissions.allows(*capability, {})) {
		return ThrowNotGranted(
			ctx,
			QString::fromLatin1(names[magic]),
			GrantText(*capability, {}));
	}
	const auto enroll = [&](Kind kind) {
		if (argc < 1 || !JS_IsFunction(ctx, argv[0])) {
			return JS_ThrowTypeError(ctx, "%s(function)", names[magic]);
		}
		const auto id = NextRegistrationId();
		instance->_registrations.emplace(id, Registration{
			.kind = kind,
			.fn = JS_DupValue(ctx, argv[0]),
		});
		return instance->disposer(id);
	};
	const auto string = [&](int index) {
		return (argc > index && JS_IsString(argv[index]))
			? std::make_optional(FromStd(ToStd(ctx, argv[index])))
			: std::nullopt;
	};
	switch (magic) {
	case 0: {
		auto result = JS_NewObject(ctx);
		JS_SetPropertyStr(
			ctx,
			result,
			"dark",
			JS_NewBool(ctx, Window::Theme::IsNightMode()));
		return result;
	}
	case 1: {
		const auto dark = (argc > 0) && JS_ToBool(ctx, argv[0]);
		if (dark != Window::Theme::IsNightMode()) {
			crl::on_main([] { Window::Theme::ToggleNightMode(); });
		}
		return JS_UNDEFINED;
	}
	case 2: {
		const auto name = string(0);
		const auto color = name ? PaletteColor(*name) : std::nullopt;
		return color ? NewString(ctx, ScriptColorText(*color)) : JS_UNDEFINED;
	}
	case 3: {
		if (argc < 1 || !JS_IsObject(argv[0]) || JS_IsArray(argv[0])) {
			return JS_ThrowTypeError(
				ctx,
				"tg.app.theme.setColors({ name: '#rrggbb' | '#rrggbbaa' })");
		}
		auto properties = (JSPropertyEnum*)nullptr;
		auto count = uint32_t();
		if (JS_GetOwnPropertyNames(
				ctx,
				&properties,
				&count,
				argv[0],
				JS_GPN_STRING_MASK | JS_GPN_ENUM_ONLY) < 0) {
			return JS_EXCEPTION;
		}
		auto colors = std::vector<std::pair<QString, QColor>>();
		auto bad = QString();
		for (auto i = uint32_t(); i != count; ++i) {
			const auto key = JS_AtomToCString(ctx, properties[i].atom);
			const auto name = key ? QString::fromUtf8(key) : QString();
			if (key) {
				JS_FreeCString(ctx, key);
			}
			auto value = JS_GetProperty(ctx, argv[0], properties[i].atom);
			const auto parsed = JS_IsString(value)
				? ParseScriptColor(FromStd(ToStd(ctx, value)))
				: std::nullopt;
			JS_FreeValue(ctx, value);
			if (!parsed) {
				bad = name;
			} else {
				colors.emplace_back(name, *parsed);
			}
		}
		JS_FreePropertyEnum(ctx, properties, count);
		if (!bad.isEmpty()) {
			const auto text = bad.toStdString();
			return JS_ThrowTypeError(
				ctx,
				"tg.app.theme.setColors: %s isn't '#rrggbb' or '#rrggbbaa'",
				text.c_str());
		}
		const auto id = NextRegistrationId();
		auto owner = std::make_unique<char>();
		const auto unknown = SetScriptColors(owner.get(), colors);
		if (!unknown.isEmpty()) {
			RemoveScriptColors(owner.get());
			const auto text = unknown.toStdString();
			return JS_ThrowTypeError(
				ctx,
				"tg.app.theme.setColors: %s isn't a palette color",
				text.c_str());
		}
		instance->_colorOwners.emplace(id, std::move(owner));
		instance->_registrations.emplace(id, Registration{
			.kind = Kind::Colors,
		});
		return instance->disposer(id);
	}
	case 4: {
		auto result = enroll(Kind::Theme);
		instance->watchTheme();
		return result;
	}
	case 5:
		if (::Platform::IsMobile()) {
			return ThrowTeleError(
				ctx,
				"unsupported",
				u"tg.app.window.setTitle: phones show no window title"_q);
		}
		SetScriptWindowTitle(instance, string(0));
		return JS_UNDEFINED;
	case 6: {
		auto value = int32_t();
		const auto set = (argc > 0)
			&& JS_IsNumber(argv[0])
			&& JS_ToInt32(ctx, &value, argv[0]) >= 0;
		SetScriptBadge(
			instance,
			set ? std::make_optional(int(std::max(value, 0))) : std::nullopt);
		return JS_UNDEFINED;
	}
	case 7:
		if (::Platform::IsMobile()) {
			return ThrowTeleError(
				ctx,
				"unsupported",
				u"tg.app.window.flash: phones can't flash a window"_q);
		} else if (const auto window = Core::App().activePrimaryWindow()) {
			QApplication::alert(window->widget(), 0);
		}
		return JS_UNDEFINED;
	case 8:
		return instance->playerValue(ctx);
	case 9: {
		const auto action = string(0).value_or(QString());
		const auto player = Media::Player::instance();
		const auto type = player->getActiveType();
		if (action == u"play"_q) {
			player->play(type);
		} else if (action == u"pause"_q) {
			player->pause(type);
		} else if (action == u"toggle"_q) {
			player->playPause(type);
		} else if (action == u"stop"_q) {
			player->stop(type);
		} else if (action == u"next"_q) {
			return JS_NewBool(ctx, player->next(type));
		} else if (action == u"previous"_q) {
			return JS_NewBool(ctx, player->previous(type));
		} else {
			return JS_ThrowTypeError(ctx, "unknown player action");
		}
		return JS_TRUE;
	}
	case 10: {
		auto result = enroll(Kind::Player);
		instance->watchPlayer();
		return result;
	}
	case 11:
		return instance->callValue(ctx);
	case 12: {
		const auto call = Core::App().calls().currentCall();
		if (!call || &call->user()->session() != instance->_session) {
			return JS_FALSE;
		}
		const auto action = string(0).value_or(QString());
		if (action == u"answer"_q) {
			call->answer();
		} else if (action == u"hangup"_q) {
			call->hangup();
		} else if (action == u"mute"_q || action == u"unmute"_q) {
			call->setMuted(action == u"mute"_q);
		} else {
			return JS_ThrowTypeError(ctx, "unknown call action");
		}
		return JS_TRUE;
	}
	case 13: {
		const auto session = instance->_session;
		const auto id = (argc > 0)
			? PeerFromValue(ctx, argv[0], session->user()->id)
			: std::nullopt;
		const auto peer = id ? session->data().peerLoaded(*id) : nullptr;
		const auto user = peer ? peer->asUser() : nullptr;
		if (!user) {
			return JS_ThrowTypeError(ctx, "tg.calls.start needs a user");
		}
		const auto video = (argc > 1) && JS_ToBool(ctx, argv[1]);
		crl::on_main(session, [=] {
			Core::App().calls().startOutgoingCall(user, { .video = video });
		});
		return JS_UNDEFINED;
	}
	case 14: {
		auto result = enroll(Kind::CallState);
		instance->watchCalls();
		return result;
	}
	case 15: {
		auto result = JS_NewArray(ctx);
		auto index = uint32_t();
		auto &domain = Core::App().domain();
		auto active = (Main::Account*)nullptr;
		auto activeLifetime = rpl::lifetime();
		domain.activeValue(
		) | rpl::take(1) | rpl::on_next([&](Main::Account *account) {
			active = account;
		}, activeLifetime);
		auto accounts = domain.orderedAccounts();
		if (accounts.empty()) {
			for (const auto &[index, owned] : domain.accounts()) {
				accounts.push_back(owned.get());
			}
		}
		const auto own = instance->_session
			? &instance->_session->account()
			: nullptr;
		if (own
			&& !ranges::contains(
				accounts,
				own,
				&not_null<Main::Account*>::get)) {
			accounts.insert(begin(accounts), own);
		}
		for (const auto &account : accounts) {
			const auto self = own && (account.get() == own);
			if (!self && !account->sessionExists()) {
				continue;
			}
			const auto session = self
				? instance->_session
				: &account->session();
			const auto user = session->user();
			auto item = JS_NewObject(ctx);
			JS_SetPropertyStr(
				ctx,
				item,
				"id",
				JS_NewBigInt64(ctx, MarkedId(user->id)));
			JS_SetPropertyStr(ctx, item, "name", NewString(ctx, user->name()));
			JS_SetPropertyStr(
				ctx,
				item,
				"username",
				NewString(ctx, user->username()));
			JS_SetPropertyStr(
				ctx,
				item,
				"active",
				JS_NewBool(ctx, account.get() == active));
			JS_SetPropertyStr(ctx, item, "self", JS_NewBool(ctx, self));
			JS_SetPropertyStr(
				ctx,
				item,
				"unread",
				JS_NewInt32(ctx, session->data().unreadBadge()));
			JS_SetPropertyUint32(ctx, result, index++, item);
		}
		return result;
	}
	case 16: {
		auto id = int64_t();
		if (argc < 1 || JS_ToBigInt64(ctx, &id, argv[0]) < 0) {
			return JS_ThrowTypeError(
				ctx,
				"tg.accounts.switchTo needs an account id from list()");
		}
		for (const auto &[index, owned] : Core::App().domain().accounts()) {
			const auto account = owned.get();
			if (account->sessionExists()
				&& MarkedId(account->session().userPeerId()) == id) {
				const auto raw = account;
				crl::on_main([=] { Core::App().domain().activate(raw); });
				return JS_TRUE;
			}
		}
		return JS_FALSE;
	}
	case 18:
		return enroll(Kind::Drop);
	case 26:
	case 27:
	case 29: {
		const auto options = (argc > 0) ? argv[0] : JS_UNDEFINED;
		auto click = JS_IsObject(options)
			? JS_GetPropertyStr(ctx, options, "onClick")
			: JS_UNDEFINED;
		if (!JS_IsFunction(ctx, click)
			&& !(magic == 27 && JS_IsUndefined(click))) {
			JS_FreeValue(ctx, click);
			return JS_ThrowTypeError(
				ctx,
				"%s({ ..., onClick })",
				names[magic]);
		}
		auto icon = std::optional<ScriptIcon>(ScriptIcon());
		if (magic == 26 || magic == 27) {
			auto iconValue = JS_GetPropertyStr(ctx, options, "icon");
			icon = ReadScriptIcon(ctx, iconValue, instance, names[magic]);
			JS_FreeValue(ctx, iconValue);
			if (!icon) {
				JS_FreeValue(ctx, click);
				return JS_EXCEPTION;
			}
		}
		auto registration = Registration{
			.kind = (magic == 26)
				? Kind::MenuItem
				: (magic == 27)
				? Kind::SettingsEntry
				: Kind::QuickAction,
			.fn = click,
			.key = StringProperty(ctx, options, "place"),
			.text = StringProperty(
				ctx,
				options,
				(magic == 27) ? "title" : (magic == 29) ? "tooltip" : "text"),
			.extra = StringProperty(ctx, options, "emoji"),
			.icon = (icon->empty()
				? nullptr
				: std::make_shared<const ScriptIcon>(*icon)),
		};
		if (magic == 26
			&& registration.key != u"main"_q
			&& registration.key != u"tray"_q) {
			JS_FreeValue(ctx, click);
			return JS_ThrowTypeError(
				ctx,
				"tg.ui.registerMenuItem: place is 'main' or 'tray'");
		} else if (magic == 29 && registration.extra.isEmpty()) {
			JS_FreeValue(ctx, click);
			return JS_ThrowTypeError(
				ctx,
				"tg.registerQuickAction needs an emoji");
		} else if (magic == 29) {
			registration.key = StringProperty(ctx, options, "chats");
		} else if (magic == 27) {
			auto page = JS_GetPropertyStr(ctx, options, "page");
			auto pageId = int32_t();
			if (JS_ToInt32(ctx, &pageId, page) < 0
				|| !instance->_pages.contains(pageId)) {
				JS_FreeValue(ctx, page);
				JS_FreeValue(ctx, click);
				return JS_ThrowTypeError(
					ctx,
					"tg.ui.registerSettingsEntry needs a page from "
					"tg.ui.settingsPage");
			}
			JS_FreeValue(ctx, page);
			registration.menu = pageId;
		}
		const auto id = NextRegistrationId();
		instance->_registrations.emplace(id, std::move(registration));
		instance->syncSurfaces();
		return instance->disposer(id);
	}
	case 30:
	case 32:
	case 34: {
		auto ids = std::vector<int>();
		if (magic == 30) {
			ids = WidgetRoots();
		} else if (magic == 32) {
			auto id = int32_t();
			JS_ToInt32(ctx, &id, (argc > 0) ? argv[0] : JS_UNDEFINED);
			ids = WidgetChildren(id);
		} else {
			auto root = int32_t();
			auto limit = int32_t(1000);
			JS_ToInt32(ctx, &root, (argc > 0) ? argv[0] : JS_UNDEFINED);
			if (argc > 2 && JS_IsNumber(argv[2])) {
				JS_ToInt32(ctx, &limit, argv[2]);
			}
			const auto query = (argc > 1) ? argv[1] : JS_UNDEFINED;
			ids = FindWidgets(root, WidgetQuery{
				.type = StringProperty(ctx, query, "type"),
				.name = StringProperty(ctx, query, "name"),
				.role = StringProperty(ctx, query, "role"),
				.typeCaseInsensitive = BoolProperty(ctx, query, "typeCi"),
				.nameCaseInsensitive = BoolProperty(ctx, query, "nameCi"),
				.includeHidden = BoolProperty(ctx, query, "hidden"),
			}, std::max(limit, 1));
		}
		auto result = JS_NewArray(ctx);
		for (auto i = 0; i != int(ids.size()); ++i) {
			JS_SetPropertyUint32(
				ctx,
				result,
				std::uint32_t(i),
				JS_NewInt32(ctx, ids[i]));
		}
		return result;
	}
	case 31: {
		auto id = int32_t();
		JS_ToInt32(ctx, &id, (argc > 0) ? argv[0] : JS_UNDEFINED);
		const auto info = DescribeWidget(id);
		if (!info) {
			return JS_UNDEFINED;
		}
		auto result = JS_NewObject(ctx);
		JS_SetPropertyStr(ctx, result, "type", NewString(ctx, info->type));
		JS_SetPropertyStr(ctx, result, "role", NewString(ctx, info->role));
		JS_SetPropertyStr(ctx, result, "name", NewString(ctx, info->name));
		JS_SetPropertyStr(ctx, result, "value", NewString(ctx, info->value));
		JS_SetPropertyStr(
			ctx,
			result,
			"description",
			NewString(ctx, info->description));
		JS_SetPropertyStr(
			ctx,
			result,
			"visible",
			JS_NewBool(ctx, info->visible));
		auto rect = JS_NewObject(ctx);
		JS_SetPropertyStr(ctx, rect, "x", JS_NewInt32(ctx, info->rect.x()));
		JS_SetPropertyStr(ctx, rect, "y", JS_NewInt32(ctx, info->rect.y()));
		JS_SetPropertyStr(
			ctx,
			rect,
			"width",
			JS_NewInt32(ctx, info->rect.width()));
		JS_SetPropertyStr(
			ctx,
			rect,
			"height",
			JS_NewInt32(ctx, info->rect.height()));
		JS_SetPropertyStr(ctx, result, "rect", rect);
		return result;
	}
	case 33: {
		auto id = int32_t();
		JS_ToInt32(ctx, &id, (argc > 0) ? argv[0] : JS_UNDEFINED);
		return JS_NewInt32(ctx, WidgetParent(id));
	}
	case 35: {
		if (argc < 2 || !JS_IsFunction(ctx, argv[1])) {
			return JS_ThrowTypeError(
				ctx,
				"tg.ui.widgets.observe(selector, function)");
		}
		const auto query = argv[0];
		const auto id = NextRegistrationId();
		instance->_registrations.emplace(id, Registration{
			.kind = Kind::WidgetObserve,
			.fn = JS_DupValue(ctx, argv[1]),
		});
		const auto weak = base::make_weak(instance);
		instance->_widgetObservers[id] = ObserveWidgets(WidgetQuery{
			.type = StringProperty(ctx, query, "type"),
			.role = StringProperty(ctx, query, "role"),
			.typeCaseInsensitive = BoolProperty(ctx, query, "typeCi"),
		}, [=](int widget) {
			if (const auto strong = weak.get()) {
				strong->clickRegistration(id, [=](JSContext *ctx) {
					return JS_NewInt32(ctx, widget);
				}, u"widgets.observe"_q);
			}
		});
		return instance->disposer(id);
	}
	case 36:
	case 37:
	case 40: {
		auto id = int32_t();
		JS_ToInt32(ctx, &id, (argc > 0) ? argv[0] : JS_UNDEFINED);
		if (magic == 36) {
			SetWidgetVisible(
				instance,
				id,
				(argc > 1) && JS_ToBool(ctx, argv[1]));
			return JS_UNDEFINED;
		} else if (magic == 37) {
			return JS_NewBool(
				ctx,
				SetWidgetText(instance, id, string(1).value_or(QString())));
		}
		return JS_NewBool(ctx, ClickWidget(id));
	}
	case 38: {
		auto id = int32_t();
		auto pageId = int32_t();
		JS_ToInt32(ctx, &id, (argc > 0) ? argv[0] : JS_UNDEFINED);
		JS_ToInt32(ctx, &pageId, (argc > 2) ? argv[2] : JS_UNDEFINED);
		const auto before = (argc > 1) && JS_ToBool(ctx, argv[1]);
		auto view = instance->pageView(pageId);
		const auto window = WindowOf(instance->_session);
		if (!view || !window) {
			return JS_UNDEFINED;
		}
		const auto key = NextRegistrationId();
		const auto weak = base::make_weak(instance);
		const auto block = InsertWidgetBlock(instance, key, id, before, [=] {
			if (const auto strong = weak.get()) {
				strong->forget(key);
			}
		});
		if (!block) {
			return JS_NULL;
		}
		instance->_registrations.emplace(key, Registration{
			.kind = Kind::WidgetChange,
		});
		FillScriptPage(block, window->uiShow(), std::move(*view), [=] {
			crl::on_main([=] {
				if (const auto strong = weak.get()) {
					RemoveWidgetChange(strong, key);
				}
			});
		});
		block->resizeToWidth(block->parentWidget()
			? block->parentWidget()->width()
			: block->width());
		return instance->disposer(key);
	}
	case 41: {
		auto id = int32_t();
		JS_ToInt32(ctx, &id, (argc > 0) ? argv[0] : JS_UNDEFINED);
		if (argc < 3 || !JS_IsFunction(ctx, argv[2])) {
			return JS_ThrowTypeError(
				ctx,
				"widget.addMenuItem({ text, onClick })");
		}
		const auto icon = ReadScriptIcon(
			ctx,
			(argc > 3) ? argv[3] : JS_UNDEFINED,
			instance,
			"widget.addMenuItem");
		if (!icon) {
			return JS_EXCEPTION;
		}
		const auto key = NextRegistrationId();
		const auto weak = base::make_weak(instance);
		const auto added = AddMenuAction(
			instance,
			key,
			id,
			string(1).value_or(QString()),
			icon->painter(),
			[=] {
				crl::on_main([=] {
					if (const auto strong = weak.get()) {
						strong->clickRegistration(
							key,
							nullptr,
							u"widget menu item"_q);
					}
				});
			},
			[=] {
				if (const auto strong = weak.get()) {
					strong->forget(key);
				}
			});
		if (!added) {
			return JS_NULL;
		}
		instance->_registrations.emplace(key, Registration{
			.kind = Kind::WidgetChange,
			.fn = JS_DupValue(ctx, argv[2]),
		});
		return instance->disposer(key);
	}
	case 39: {
		auto id = int32_t();
		auto index = int32_t(-1);
		JS_ToInt32(ctx, &id, (argc > 0) ? argv[0] : JS_UNDEFINED);
		if (argc > 1 && JS_IsNumber(argv[1])) {
			JS_ToInt32(ctx, &index, argv[1]);
		}
		const auto click = (argc > 4) && JS_IsFunction(ctx, argv[4]);
		const auto key = NextRegistrationId();
		const auto weak = base::make_weak(instance);
		const auto inserted = InsertTableRow(
			instance,
			key,
			id,
			index,
			string(2).value_or(QString()),
			string(3).value_or(QString()),
			click ? Fn<void()>([=] {
				if (const auto strong = weak.get()) {
					strong->clickRegistration(
						key,
						nullptr,
						u"widget row"_q);
				}
			}) : Fn<void()>(),
			[=] {
				if (const auto strong = weak.get()) {
					strong->forget(key);
				}
			});
		if (!inserted) {
			return JS_NULL;
		}
		instance->_registrations.emplace(key, Registration{
			.kind = Kind::WidgetChange,
			.fn = click ? JS_DupValue(ctx, argv[4]) : JS_UNDEFINED,
		});
		return instance->disposer(key);
	}
	case 28: {
		auto pageId = int32_t();
		if (argc < 1 || JS_ToInt32(ctx, &pageId, argv[0]) < 0) {
			return JS_ThrowTypeError(ctx, "tg.ui.openSection(page)");
		}
		const auto window = WindowOf(instance->_session);
		auto view = instance->pageView(pageId);
		if (!window || !view) {
			return JS_FALSE;
		}
		const auto title = view->title;
		ShowScriptSection(window, title, std::move(*view));
		return JS_TRUE;
	}
	case 19: {
		auto result = JS_NewArray(ctx);
		auto index = uint32_t();
		for (const auto id : IgnoredUsers(instance->_session)) {
			JS_SetPropertyUint32(
				ctx,
				result,
				index++,
				JS_NewBigInt64(ctx, MarkedId(peerFromUser(id))));
		}
		return result;
	}
	case 20:
	case 22:
	case 25: {
		const auto peer = peerAt(0);
		if (!peer) {
			return JS_ThrowTypeError(
				ctx,
				"%s needs a peer in tele's cache",
				names[magic]);
		}
		if (magic == 20) {
			SetIgnored(peer, (argc > 1) && JS_ToBool(ctx, argv[1]));
		} else if (magic == 22) {
			const auto mode = string(1).value_or(QString()).toStdString();
			const auto i = ranges::find(ghostModes, mode, [](const auto &pair) {
				return std::string(pair.second);
			});
			if (i == end(ghostModes)) {
				return JS_ThrowTypeError(
					ctx,
					"tg.tele.ghost.set: the mode is 'default', 'always' or "
					"'never'");
			}
			SetChatGhostOverride(peer, i->first);
		} else {
			const auto user = peer->asUser();
			if (!user) {
				return JS_ThrowTypeError(
					ctx,
					"tg.tele.localNames.set works for users");
			}
			SetUserLocalName(user, string(1).value_or(QString()));
		}
		return JS_UNDEFINED;
	}
	case 21: {
		const auto peer = peerAt(0);
		return peer
			? JS_NewString(ctx, ghostName(ChatGhostOverride(peer)))
			: JS_UNDEFINED;
	}
	case 23: {
		auto result = JS_NewArray(ctx);
		auto index = uint32_t();
		for (const auto &chat : GhostChats(instance->_session)) {
			auto item = JS_NewObject(ctx);
			JS_SetPropertyStr(
				ctx,
				item,
				"chatId",
				JS_NewBigInt64(ctx, MarkedId(chat.id)));
			JS_SetPropertyStr(
				ctx,
				item,
				"mode",
				JS_NewString(ctx, ghostName(chat.mode)));
			JS_SetPropertyUint32(ctx, result, index++, item);
		}
		return result;
	}
	case 24: {
		auto result = JS_NewArray(ctx);
		auto index = uint32_t();
		for (const auto &entry : LocalNames(instance->_session)) {
			auto item = JS_NewObject(ctx);
			JS_SetPropertyStr(
				ctx,
				item,
				"chatId",
				JS_NewBigInt64(ctx, MarkedId(entry.id)));
			JS_SetPropertyStr(ctx, item, "name", NewString(ctx, entry.name));
			JS_SetPropertyUint32(ctx, result, index++, item);
		}
		return result;
	}
	case 17: {
		const auto program = string(0);
		if (!program || program->isEmpty()) {
			return JS_ThrowTypeError(
				ctx,
				"tg.unsafe.exec(program, args?, { cwd, input, timeout, "
				"detached })");
		}
#ifdef DESKTOP_APP_MOBILE
		const auto created = NewPending(ctx);
		const auto pending = created.first;
		crl::on_main(instance, [=] {
			Reject(
				pending,
				"unsupported",
				u"tg.unsafe.exec: phones can't start programs"_q);
		});
		return created.second;
#else // DESKTOP_APP_MOBILE
		auto args = QStringList();
		auto length = std::int64_t();
		if (argc > 1
			&& JS_IsArray(argv[1])
			&& JS_GetLength(ctx, argv[1], &length) >= 0) {
			for (auto i = std::int64_t(); i != length; ++i) {
				auto item = JS_GetPropertyUint32(
					ctx,
					argv[1],
					std::uint32_t(i));
				args.push_back(FromStd(ToStd(ctx, item)));
				JS_FreeValue(ctx, item);
			}
		}
		const auto options = (argc > 2) ? argv[2] : JS_UNDEFINED;
		const auto cwd = JS_IsObject(options)
			? StringProperty(ctx, options, "cwd")
			: QString();
		const auto input = JS_IsObject(options)
			? StringProperty(ctx, options, "input")
			: QString();
		auto timeout = int64_t();
		auto detached = false;
		if (JS_IsObject(options)) {
			auto value = JS_GetPropertyStr(ctx, options, "timeout");
			if (JS_IsNumber(value)) {
				JS_ToInt64(ctx, &timeout, value);
			}
			JS_FreeValue(ctx, value);
			value = JS_GetPropertyStr(ctx, options, "detached");
			detached = JS_ToBool(ctx, value);
			JS_FreeValue(ctx, value);
		}
		auto created = instance->newPromise();
		const auto key = created.first;
		if (!key) {
			return created.second;
		}
		if (detached) {
			auto pid = qint64();
			const auto started = QProcess::startDetached(
				*program,
				args,
				cwd,
				&pid);
			const auto weak = base::make_weak(instance);
			const auto name = *program;
			crl::on_main(instance, [=] {
				const auto strong = weak.get();
				if (!strong || !strong->_engine) {
					return;
				}
				const auto ctx = strong->_engine->ctx();
				strong->settle(key, started, started
					? JS_NewInt64(ctx, pid)
					: MakeTeleError(
						ctx,
						"internal",
						u"tg.unsafe.exec: can't start "_q + name));
			});
			return created.second;
		}
		const auto process = new QProcess();
		process->setProgram(*program);
		process->setArguments(args);
		if (!cwd.isEmpty()) {
			process->setWorkingDirectory(cwd);
		}
		instance->_processes.emplace(key, process);
		const auto weak = base::make_weak(instance);
		const auto finish = [=](bool ok, QString error) {
			const auto strong = weak.get();
			if (!strong || !strong->_processes.contains(key)) {
				return;
			}
			strong->_processes.erase(key);
			if (!strong->_engine) {
				process->deleteLater();
				return;
			}
			const auto ctx = strong->_engine->ctx();
			if (!ok) {
				strong->settle(key, false, MakeTeleError(
					ctx,
					(error == u"timed out"_q) ? "timed-out" : "internal",
					u"tg.unsafe.exec: "_q + error));
			} else {
				auto result = JS_NewObject(ctx);
				JS_SetPropertyStr(
					ctx,
					result,
					"code",
					JS_NewInt32(ctx, process->exitCode()));
				JS_SetPropertyStr(
					ctx,
					result,
					"crashed",
					JS_NewBool(
						ctx,
						process->exitStatus() == QProcess::CrashExit));
				JS_SetPropertyStr(
					ctx,
					result,
					"stdout",
					NewString(
						ctx,
						QString::fromUtf8(process->readAllStandardOutput())));
				JS_SetPropertyStr(
					ctx,
					result,
					"stderr",
					NewString(
						ctx,
						QString::fromUtf8(process->readAllStandardError())));
				strong->settle(key, true, result);
			}
			process->deleteLater();
		};
		QObject::connect(process, qOverload<int, QProcess::ExitStatus>(
				&QProcess::finished), process, [=](
				int,
				QProcess::ExitStatus) {
			finish(true, QString());
		});
		QObject::connect(process, &QProcess::errorOccurred, process, [=](
				QProcess::ProcessError error) {
			if (error == QProcess::FailedToStart) {
				crl::on_main(process, [=] {
					finish(false, u"can't start "_q + *program);
				});
			}
		});
		process->start();
		if (!input.isEmpty()) {
			process->write(input.toUtf8());
		}
		process->closeWriteChannel();
		if (timeout > 0) {
			base::call_delayed(timeout, instance, [=] {
				const auto strong = weak.get();
				if (strong && strong->_processes.contains(key)) {
					process->kill();
					finish(false, u"timed out"_q);
				}
			});
		}
		return created.second;
#endif // !DESKTOP_APP_MOBILE
	}
	}
	return JS_UNDEFINED;
}

bool Instance::listens(const QString &event) const {
	return ranges::any_of(_registrations, [&](const auto &pair) {
		return (pair.second.kind == Kind::ScriptEvent)
			&& (pair.second.key == event);
	});
}

void Instance::receive(
		const QString &event,
		const QByteArray &payload,
		const QString &fromId,
		const QString &fromName) {
	crl::on_main(this, [=] {
		if (!_engine) {
			return;
		} else if (ScriptsPaused()) {
			_deferred.push_back([=] {
				receive(event, payload, fromId, fromName);
			});
			return;
		}
		const auto ctx = _engine->ctx();
		auto fns = std::vector<JSValue>();
		for (const auto &[key, registration] : _registrations) {
			if (registration.kind == Kind::ScriptEvent
				&& registration.key == event) {
				fns.push_back(JS_DupValue(ctx, registration.fn));
			}
		}
		if (fns.empty()) {
			return;
		}
		auto text = JS_NewStringLen(ctx, payload.constData(), payload.size());
		JSValueConst loadArgs[] = { text };
		auto data = CallGlobal(ctx, "__teleLoad", loadArgs);
		JS_FreeValue(ctx, text);
		if (JS_IsException(data)) {
			JS_FreeValue(ctx, JS_GetException(ctx));
			data = JS_NULL;
		}
		auto from = JS_NewObject(ctx);
		JS_SetPropertyStr(ctx, from, "id", NewString(ctx, fromId));
		JS_SetPropertyStr(ctx, from, "name", NewString(ctx, fromName));
		for (const auto fn : fns) {
			if (!_engine) {
				break;
			}
			JSValueConst args[] = { data, from };
			JS_FreeValue(ctx, invoke(fn, args, kListenerBudget, u"scripts.on"_q));
		}
		if (_engine) {
			release(fns);
			JS_FreeValue(ctx, data);
			JS_FreeValue(ctx, from);
			_engine->drain();
		}
	});
}

void Instance::watchOptions() {
	if (_watchingOptions) {
		return;
	}
	_watchingOptions = true;
	SettingChanges(
	) | rpl::on_next([=](const QString &id) {
		crl::on_main(this, [=] {
			const auto found = FindSetting(id);
			if (!_engine || !found) {
				return;
			}
			const auto ctx = _engine->ctx();
			auto payload = JS_NewObject(ctx);
			JS_SetPropertyStr(ctx, payload, "id", NewString(ctx, id));
			JS_SetPropertyStr(ctx, payload, "value", SettingValue(ctx, *found));
			callRegistered(Kind::OptionChange, payload, u"options.onChange"_q);
		});
	}, _optionsLifetime);
}

void Instance::watchCompose() {
	if (_watchingCompose) {
		return;
	}
	_watchingCompose = true;
	ComposeChanges(
	) | rpl::filter([=](const ComposeField &field) {
		return (&field.peer->session() == _session);
	}) | rpl::on_next([=](const ComposeField &field) {
		const auto peerId = field.peer->id;
		const auto text = field.field->getLastText();
		crl::on_main(this, [=] {
			if (!_engine) {
				return;
			}
			const auto ctx = _engine->ctx();
			auto payload = JS_NewObject(ctx);
			JS_SetPropertyStr(
				ctx,
				payload,
				"chatId",
				JS_NewBigInt64(ctx, MarkedId(peerId)));
			JS_SetPropertyStr(ctx, payload, "text", NewString(ctx, text));
			callRegistered(Kind::ComposeInput, payload, u"compose.onInput"_q);
		});
	}, _composeLifetime);
}

void Instance::attachShortcut(int id) {
	const auto i = _registrations.find(id);
	if (i == end(_registrations) || !_engine) {
		return;
	}
	const auto window = WindowOf(_session);
	if (!window) {
		base::call_delayed(1000, this, [=] {
			attachShortcut(id);
		});
		return;
	}
	auto shortcut = base::make_unique_q<QShortcut>(
		QKeySequence::fromString(i->second.key, QKeySequence::PortableText),
		window->widget().get());
	shortcut->setContext(Qt::WindowShortcut);
	const auto keys = i->second.key;
	QObject::connect(shortcut.get(), &QShortcut::activated, [=] {
		crl::on_main(this, [=] {
			const auto j = _registrations.find(id);
			if (!_engine || j == end(_registrations)) {
				return;
			}
			const auto ctx = _engine->ctx();
			auto fn = JS_DupValue(ctx, j->second.fn);
			JS_FreeValue(
				ctx,
				invoke(fn, {}, kListenerBudget, u"shortcut "_q + keys));
			JS_FreeValue(ctx, fn);
			if (_engine) {
				_engine->drain();
			}
		});
	});
	_shortcuts[id] = std::move(shortcut);
}

bool Instance::interceptsLinks() const {
	return _started
		&& ranges::any_of(_registrations, [](const auto &pair) {
			return pair.second.kind == Kind::Link;
		});
}

void Instance::interceptLink(
		QString url,
		Fn<void(std::optional<QString>)> done) {
	if (!_engine) {
		done(url);
		return;
	}
	runGate(
		Kind::Link,
		"__teleRunLinks",
		NewString(_engine->ctx(), url),
		u"interceptLink"_q,
		url,
		std::move(done));
}

bool Instance::interceptsDrops() const {
	return _started
		&& ranges::any_of(_registrations, [](const auto &pair) {
			return pair.second.kind == Kind::Drop;
		});
}

void Instance::interceptDrop(DropData data, Fn<void(bool)> done) {
	if (!_engine) {
		done(true);
		return;
	}
	const auto ctx = _engine->ctx();
	auto payload = JS_NewObject(ctx);
	JS_SetPropertyStr(
		ctx,
		payload,
		"chatId",
		JS_NewBigInt64(ctx, MarkedId(data.peer)));
	auto files = JS_NewArray(ctx);
	for (auto i = 0; i != int(data.files.size()); ++i) {
		const auto &file = data.files[i];
		auto item = JS_NewObject(ctx);
		JS_SetPropertyStr(ctx, item, "name", NewString(ctx, file.name));
		JS_SetPropertyStr(ctx, item, "path", NewString(ctx, file.path));
		JS_SetPropertyStr(ctx, item, "size", JS_NewInt64(ctx, file.size));
		JS_SetPropertyUint32(ctx, files, std::uint32_t(i), item);
	}
	JS_SetPropertyStr(ctx, payload, "files", files);
	auto urls = JS_NewArray(ctx);
	for (auto i = 0; i != int(data.urls.size()); ++i) {
		JS_SetPropertyUint32(
			ctx,
			urls,
			std::uint32_t(i),
			NewString(ctx, data.urls[i]));
	}
	JS_SetPropertyStr(ctx, payload, "urls", urls);
	JS_SetPropertyStr(ctx, payload, "text", NewString(ctx, data.text));
	JS_SetPropertyStr(ctx, payload, "image", JS_NewBool(ctx, data.image));
	runGate(
		Kind::Drop,
		"__teleRunDrops",
		payload,
		u"interceptDrop"_q,
		u"accept"_q,
		[=](std::optional<QString> result) { done(result.has_value()); });
}

bool Instance::interceptsNotifications() const {
	return _started
		&& ranges::any_of(_registrations, [](const auto &pair) {
			return pair.second.kind == Kind::Notification;
		});
}

void Instance::interceptNotification(
		NotificationData data,
		Fn<void(bool)> done) {
	if (!_engine) {
		done(true);
		return;
	}
	const auto ctx = _engine->ctx();
	static const auto kinds = std::array<const char*, 3>{
		"message",
		"reaction",
		"pollVote",
	};
	auto payload = JS_NewObject(ctx);
	JS_SetPropertyStr(
		ctx,
		payload,
		"chatId",
		JS_NewBigInt64(ctx, MarkedId(data.peer)));
	JS_SetPropertyStr(
		ctx,
		payload,
		"kind",
		JS_NewString(
			ctx,
			kinds[std::clamp(data.kind, 0, int(kinds.size()) - 1)]));
	JS_SetPropertyStr(
		ctx,
		payload,
		"fromId",
		data.from ? JS_NewBigInt64(ctx, MarkedId(data.from)) : JS_NULL);
	auto message = JS_NULL;
	if (_permissions.allows(Capability::AccountRead, "messages")) {
		if (const auto bytes = CachedMessage(_session, data.peer, data.msg)) {
			auto decoded = DecodeTl(ctx, *bytes, "Message", filter());
			if (decoded.error.empty()) {
				message = decoded.value;
			}
		}
	}
	JS_SetPropertyStr(ctx, payload, "message", message);
	runGate(
		Kind::Notification,
		"__teleRunNotifications",
		payload,
		u"interceptNotification"_q,
		u"show"_q,
		[=](std::optional<QString> result) { done(result.has_value()); });
}

void Instance::runGate(
		Kind kind,
		const char *runner,
		JSValue payload,
		QString where,
		QString fallback,
		Fn<void(std::optional<QString>)> done,
		std::optional<int> only) {
	const auto ctx = _engine->ctx();
	auto handlers = JS_NewArray(ctx);
	auto count = std::uint32_t();
	for (const auto &[id, registration] : _registrations) {
		if (registration.kind == kind && (!only || *only == id)) {
			JS_SetPropertyUint32(
				ctx,
				handlers,
				count++,
				JS_DupValue(ctx, registration.fn));
		}
	}
	const auto key = ++_gateRunKey;
	_gateRuns.emplace(key, GateRun{
		.done = std::move(done),
		.where = where,
		.fallback = fallback,
	});
	auto global = JS_GetGlobalObject(ctx);
	auto fn = JS_GetPropertyStr(ctx, global, runner);
	JS_FreeValue(ctx, global);
	auto report = JS_NewCFunctionMagic(
		ctx,
		UpdateFault,
		"fault",
		2,
		JS_CFUNC_generic_magic,
		0);
	JSValueConst args[] = { payload, handlers, report };
	auto promise = invoke(fn, args, kListenerBudget, where);
	for (const auto value : { fn, report, handlers, payload }) {
		JS_FreeValue(ctx, value);
	}
	if (!_engine) {
		return;
	} else if (JS_IsException(promise)) {
		finishGate(key, fallback);
		return;
	}
	JS_FreeValue(ctx, then(promise, GateSettled, key));
	_engine->drain();
	if (!_gateRuns.contains(key)) {
		return;
	}
	base::call_delayed(kMiddlewareBudget, this, [=] {
		if (_gateRuns.contains(key)) {
			fault(where, u"took longer than 10 s"_q);
			finishGate(key, fallback);
		}
	});
}

void Instance::finishGate(int key, std::optional<QString> result) {
	const auto i = _gateRuns.find(key);
	if (i == end(_gateRuns)) {
		return;
	}
	auto done = std::move(i->second.done);
	_gateRuns.erase(i);
	done(std::move(result));
}

JSValue Instance::GateSettled(
		JSContext *ctx,
		JSValueConst self,
		int argc,
		JSValueConst *argv,
		int magic) {
	const auto instance = From(ctx);
	if (!instance) {
		return JS_UNDEFINED;
	}
	const auto key = magic / 2;
	const auto i = instance->_gateRuns.find(key);
	if (i == end(instance->_gateRuns)) {
		return JS_UNDEFINED;
	}
	const auto where = i->second.where;
	const auto fallback = i->second.fallback;
	const auto value = (argc > 0) ? argv[0] : JS_UNDEFINED;
	if (!(magic % 2)) {
		instance->fault(where, instance->_engine->describe(value));
		instance->finishGate(key, fallback);
		return JS_UNDEFINED;
	}
	auto verdict = JS_GetPropertyStr(ctx, value, "verdict");
	auto url = JS_GetPropertyStr(ctx, value, "url");
	const auto drop = (ToStd(ctx, verdict) == "drop");
	const auto result = JS_IsString(url)
		? FromStd(ToStd(ctx, url))
		: fallback;
	JS_FreeValue(ctx, verdict);
	JS_FreeValue(ctx, url);
	instance->finishGate(
		key,
		drop ? std::optional<QString>() : std::optional<QString>(result));
	return JS_UNDEFINED;
}

bool Instance::decorates() const {
	return _started
		&& ranges::any_of(_registrations, [](const auto &pair) {
			return pair.second.kind == Kind::Decorator;
		});
}

void Instance::decorate(FullMsgId id, std::string_view bytes) {
	auto ids = std::vector<int>();
	for (const auto &[key, registration] : _registrations) {
		if (registration.kind == Kind::Decorator) {
			ids.push_back(key);
		}
	}
	for (const auto key : ids) {
		decorateWith(key, id, bytes);
	}
}

void Instance::decorateWith(
		int registration,
		FullMsgId id,
		std::string_view bytes) {
	const auto i = _registrations.find(registration);
	if (!_engine || i == end(_registrations)) {
		return;
	}
	const auto ctx = _engine->ctx();
	auto decoded = DecodeTl(ctx, bytes, "Message", filter());
	if (!decoded.error.empty()) {
		return;
	}
	const auto key = ++_decorateRunKey;
	_decorateRuns.emplace(key, DecorateRun{
		.id = id,
		.registration = registration,
	});
	auto global = JS_GetGlobalObject(ctx);
	auto runner = JS_GetPropertyStr(ctx, global, "__teleRunDecorator");
	JS_FreeValue(ctx, global);
	auto fn = JS_DupValue(ctx, i->second.fn);
	JSValueConst call[] = { fn, decoded.value };
	auto promise = invoke(runner, call, kListenerBudget, u"decorateMessages"_q);
	for (const auto item : { runner, fn, decoded.value }) {
		JS_FreeValue(ctx, item);
	}
	if (!_engine) {
		return;
	} else if (JS_IsException(promise)) {
		_decorateRuns.erase(key);
		return;
	}
	JS_FreeValue(ctx, then(promise, DecoratorSettled, key));
	_engine->drain();
}

std::optional<MessageDecoration> Instance::decorationFromValue(
		JSValueConst value,
		QString &error) {
	const auto ctx = _engine->ctx();
	if (!JS_IsObject(value)) {
		error = u"a decoration is an object"_q;
		return std::nullopt;
	}
	auto result = MessageDecoration();
	const auto readText = [&](
			const char *name,
			std::optional<TextWithEntities> &to) {
		auto text = JS_GetPropertyStr(ctx, value, name);
		if (JS_IsString(text)) {
			to = TextWithEntities{ FromStd(ToStd(ctx, text)) };
		} else if (JS_IsObject(text)) {
			auto body = JS_GetPropertyStr(ctx, text, "text");
			auto list = JS_GetPropertyStr(ctx, text, "entities");
			auto parsed = TextWithEntities{
				JS_IsString(body) ? FromStd(ToStd(ctx, body)) : QString(),
			};
			if (JS_IsArray(list)) {
				auto encoded = EncodeTl(ctx, list, "Vector<MessageEntity>");
				auto entities = MTPVector<MTPMessageEntity>();
				auto from = reinterpret_cast<const mtpPrime*>(
					encoded.bytes.data());
				const auto till = from
					+ (encoded.bytes.size() / sizeof(mtpPrime));
				if (!encoded.error.empty() || !entities.read(from, till)) {
					error = QString::fromLatin1(name)
						+ u".entities are wrong: "_q
						+ FromStd(encoded.error);
				} else {
					parsed.entities = Api::EntitiesFromMTP(
						_session,
						entities.v);
				}
			}
			JS_FreeValue(ctx, body);
			JS_FreeValue(ctx, list);
			to = std::move(parsed);
		} else if (!JS_IsUndefined(text)) {
			error = QString::fromLatin1(name)
				+ u" is a string or { text, entities }"_q;
		}
		JS_FreeValue(ctx, text);
	};
	readText("text", result.text);
	readText("footer", result.footer);
	auto opacity = JS_GetPropertyStr(ctx, value, "opacity");
	auto number = double();
	if (JS_IsNumber(opacity)
		&& !JS_ToFloat64(ctx, &number, opacity)
		&& number >= 0.
		&& number <= 1.) {
		result.opacity = number;
	} else if (!JS_IsUndefined(opacity)) {
		error = u"opacity is a number from 0 to 1"_q;
	}
	JS_FreeValue(ctx, opacity);
	auto hidden = JS_GetPropertyStr(ctx, value, "hidden");
	if (JS_IsBool(hidden)) {
		result.hidden = (JS_ToBool(ctx, hidden) != 0);
	} else if (!JS_IsUndefined(hidden)) {
		error = u"hidden is a boolean"_q;
	}
	JS_FreeValue(ctx, hidden);
	auto badge = JS_GetPropertyStr(ctx, value, "badge");
	if (JS_IsString(badge)) {
		result.badge = FromStd(ToStd(ctx, badge));
	} else if (!JS_IsUndefined(badge)) {
		error = u"badge is a string"_q;
	}
	JS_FreeValue(ctx, badge);
	ReadDecorationButtons(this, value, result, error);
	if (!error.isEmpty()) {
		return std::nullopt;
	}
	return result;
}

JSValue Instance::NativeDecorate(
		JSContext *ctx,
		JSValueConst self,
		int argc,
		JSValueConst *argv,
		int magic) {
	const auto instance = From(ctx);
	if (!instance) {
		return JS_ThrowInternalError(ctx, "the script was stopped");
	}
	const auto session = instance->_session;
	const auto readable = instance->_permissions.allows(
		Capability::AccountRead,
		"messages");
	if (magic != 2
		&& !instance->_permissions.allows(Capability::Display, "messages")) {
		return ThrowNotGranted(
			ctx,
			(magic == 0)
				? u"tg.decorateMessages"_q
				: u"tg.decorateMessage"_q,
			GrantText(Capability::Display, "messages"));
	}
	if (magic == 0) {
		if (argc < 1 || !JS_IsFunction(ctx, argv[0])) {
			return JS_ThrowTypeError(ctx, "tg.decorateMessages(function)");
		} else if (!readable) {
			return ThrowNotGranted(
				ctx,
				u"tg.decorateMessages"_q,
				GrantText(Capability::AccountRead, "messages"));
		}
		const auto id = NextRegistrationId();
		instance->_registrations.emplace(id, Registration{
			.kind = Kind::Decorator,
			.fn = JS_DupValue(ctx, argv[0]),
		});
		const auto weak = base::make_weak(instance);
		crl::on_main(weak, [=] {
			const auto strong = weak.get();
			if (!strong || !strong->_engine) {
				return;
			}
			for (const auto &entry : LoadedCachedMessages(strong->_session)) {
				if (!strong->_engine || !strong->_registrations.contains(id)) {
					return;
				}
				strong->decorateWith(id, entry.id, entry.bytes);
			}
		});
		return instance->disposer(id);
	}
	const auto chat = (argc > 0 && !JS_IsNull(argv[0]))
		? PeerFromValue(ctx, argv[0], session->user()->id)
		: std::optional<PeerId>(PeerId());
	auto id = std::int64_t();
	if (!chat
		|| (magic == 1 && !*chat)
		|| argc < 2
		|| !JS_IsNumber(argv[1])
		|| JS_ToInt64(ctx, &id, argv[1])) {
		return JS_ThrowTypeError(ctx, "needs a chat and a message id");
	} else if (magic == 2) {
		if (!readable) {
			return JS_UNDEFINED;
		}
		const auto bytes = CachedMessage(session, *chat, MsgId(id));
		if (!bytes) {
			return JS_UNDEFINED;
		}
		auto decoded = DecodeTl(ctx, *bytes, "Message", instance->filter());
		return decoded.error.empty() ? decoded.value : JS_UNDEFINED;
	}
	const auto full = FullMsgId(*chat, MsgId(id));
	if (argc < 3 || JS_IsNull(argv[2]) || JS_IsUndefined(argv[2])) {
		SetMessageDecoration(session, full, instance, 0, std::nullopt);
		return JS_UNDEFINED;
	}
	auto error = QString();
	auto value = instance->decorationFromValue(argv[2], error);
	if (!value) {
		return JS_ThrowTypeError(
			ctx,
			"tg.decorateMessage: %s",
			error.toUtf8().constData());
	}
	SetMessageDecoration(session, full, instance, 0, std::move(*value));
	return JS_UNDEFINED;
}

JSValue Instance::DecoratorSettled(
		JSContext *ctx,
		JSValueConst self,
		int argc,
		JSValueConst *argv,
		int magic) {
	const auto instance = From(ctx);
	if (!instance) {
		return JS_UNDEFINED;
	}
	const auto i = instance->_decorateRuns.find(magic / 2);
	if (i == end(instance->_decorateRuns)) {
		return JS_UNDEFINED;
	}
	const auto run = i->second;
	instance->_decorateRuns.erase(i);
	if (!instance->_registrations.contains(run.registration)) {
		return JS_UNDEFINED;
	}
	const auto value = (argc > 0) ? argv[0] : JS_UNDEFINED;
	const auto where = u"decorateMessages"_q;
	if (!(magic % 2)) {
		instance->fault(where, instance->_engine->describe(value));
		return JS_UNDEFINED;
	} else if (JS_IsNull(value) || JS_IsUndefined(value)) {
		SetMessageDecoration(
			instance->_session,
			run.id,
			instance,
			run.registration,
			std::nullopt);
		return JS_UNDEFINED;
	}
	auto error = QString();
	auto decoration = instance->decorationFromValue(value, error);
	if (!decoration) {
		instance->fault(where, error);
		return JS_UNDEFINED;
	}
	SetMessageDecoration(
		instance->_session,
		run.id,
		instance,
		run.registration,
		std::move(*decoration));
	return JS_UNDEFINED;
}

JSValue Instance::NativePeerOverride(
		JSContext *ctx,
		JSValueConst self,
		int argc,
		JSValueConst *argv) {
	const auto instance = Permitted(
		ctx,
		Capability::Display,
		"peers",
		"tg.overridePeer");
	if (!instance) {
		return JS_EXCEPTION;
	}
	const auto session = instance->_session;
	const auto id = (argc > 0)
		? PeerFromValue(ctx, argv[0], session->user()->id)
		: std::nullopt;
	const auto peer = id ? session->data().peerLoaded(*id) : nullptr;
	if (!peer) {
		return JS_ThrowTypeError(
			ctx,
			"tg.overridePeer: this peer isn't in tele's cache");
	} else if (argc < 2 || JS_IsNull(argv[1]) || JS_IsUndefined(argv[1])) {
		SetPeerOverride(peer, instance, std::nullopt);
		return JS_UNDEFINED;
	} else if (!JS_IsObject(argv[1])) {
		return JS_ThrowTypeError(
			ctx,
			"tg.overridePeer: an override is an object or null");
	}
	const auto object = argv[1];
	auto value = PeerOverride();
	auto wrong = std::string();
	const auto field = [&](const char *name, auto &&read) {
		auto property = JS_GetPropertyStr(ctx, object, name);
		if (wrong.empty() && !JS_IsUndefined(property) && !read(property)) {
			wrong = name;
		}
		JS_FreeValue(ctx, property);
	};
	const auto id64 = [&](JSValueConst from, uint64 &to) {
		auto number = std::int64_t();
		if (JS_IsBigInt(from)) {
			JS_ToBigInt64(ctx, &number, from);
		} else if (JS_IsNumber(from)) {
			JS_ToInt64(ctx, &number, from);
		} else {
			return false;
		}
		to = uint64(number);
		return true;
	};
	const auto flag = [&](const char *name, std::optional<bool> &to) {
		field(name, [&](JSValueConst from) {
			if (!JS_IsBool(from)) {
				return false;
			}
			to = (JS_ToBool(ctx, from) != 0);
			return true;
		});
	};
	const auto string = [&](const char *name, std::optional<QString> &to) {
		field(name, [&](JSValueConst from) {
			if (!JS_IsString(from)) {
				return false;
			}
			to = FromStd(ToStd(ctx, from));
			return true;
		});
	};
	string("name", value.name);
	string("badge", value.badge);
	string("label", value.label);
	string("preview", value.preview);
	flag("hidden", value.hidden);
	flag("verified", value.verified);
	flag("scam", value.scam);
	flag("fake", value.fake);
	flag("premium", value.premium);
	field("botVerification", [&](JSValueConst from) {
		if (JS_IsNull(from)) {
			value.botVerifyIcon = 0;
			return true;
		} else if (!JS_IsObject(from)) {
			return false;
		}
		auto icon = JS_GetPropertyStr(ctx, from, "icon");
		auto bot = JS_GetPropertyStr(ctx, from, "bot");
		auto description = JS_GetPropertyStr(ctx, from, "description");
		auto iconId = uint64();
		auto botId = uint64();
		const auto ok = id64(icon, iconId)
			&& (iconId != 0)
			&& (JS_IsUndefined(bot) || id64(bot, botId))
			&& (JS_IsUndefined(description) || JS_IsString(description));
		if (ok) {
			value.botVerifyIcon = iconId;
			value.botVerifyBot = botId;
			value.botVerifyDescription = JS_IsString(description)
				? FromStd(ToStd(ctx, description))
				: QString();
		}
		JS_FreeValue(ctx, icon);
		JS_FreeValue(ctx, bot);
		JS_FreeValue(ctx, description);
		return ok;
	});
	field("emojiStatus", [&](JSValueConst from) {
		auto documentId = uint64();
		if (JS_IsNull(from)) {
			value.emojiStatus = 0;
			return true;
		} else if (!id64(from, documentId)) {
			return false;
		}
		value.emojiStatus = documentId;
		return true;
	});
	field("color", [&](JSValueConst from) {
		auto number = 0;
		if (!JS_IsNumber(from)
			|| JS_ToInt32(ctx, &number, from)
			|| number < 0
			|| number > 255) {
			return false;
		}
		value.color = uint8(number);
		return true;
	});
	if (!wrong.empty()) {
		return JS_ThrowTypeError(
			ctx,
			"tg.overridePeer: %s has the wrong type",
			wrong.c_str());
	}
	SetPeerOverride(peer, instance, std::move(value));
	return JS_UNDEFINED;
}

JSValue Instance::NativeLocal(
		JSContext *ctx,
		JSValueConst self,
		int argc,
		JSValueConst *argv,
		int magic) {
	const auto instance = From(ctx);
	if (!instance || !instance->_local) {
		return JS_ThrowInternalError(ctx, "the script was stopped");
	} else if (magic < 2
		&& !instance->_permissions.allows(Capability::Display, "local")) {
		return ThrowNotGranted(
			ctx,
			(magic == 0) ? u"tg.addLocalMessage"_q : u"localMessage.edit"_q,
			GrantText(Capability::Display, "local"));
	}
	const auto local = instance->_local.get();
	if (magic == 3) {
		auto result = JS_NewArray(ctx);
		auto index = std::uint32_t();
		for (const auto &entry : local->list()) {
			auto decoded = DecodeTl(
				ctx,
				entry.bytes,
				"Message",
				instance->filter());
			if (!decoded.error.empty()) {
				continue;
			}
			auto object = JS_NewObject(ctx);
			JS_SetPropertyStr(ctx, object, "key", JS_NewInt32(ctx, entry.key));
			JS_SetPropertyStr(
				ctx,
				object,
				"persist",
				JS_NewBool(ctx, entry.persist));
			JS_SetPropertyStr(
				ctx,
				object,
				"opacity",
				JS_NewFloat64(ctx, entry.opacity));
			JS_SetPropertyStr(ctx, object, "message", decoded.value);
			JS_SetPropertyUint32(ctx, result, index++, object);
		}
		return result;
	}
	auto key = 0;
	if (magic != 0
		&& (argc < 1 || !JS_IsNumber(argv[0]) || JS_ToInt32(ctx, &key, argv[0]))) {
		return JS_ThrowTypeError(ctx, "a local message key is a number");
	} else if (magic == 2) {
		return JS_NewBool(ctx, local->remove(key));
	}
	const auto index = (magic == 0) ? 0 : 1;
	if (argc <= index || !JS_IsObject(argv[index])) {
		return JS_ThrowTypeError(
			ctx,
			"a local message is a TL message or messageService");
	}
	auto encoded = EncodeTl(ctx, argv[index], "Message");
	if (!encoded.error.empty()) {
		return JS_ThrowTypeError(
			ctx,
			"local message: %s",
			encoded.error.c_str());
	}
	auto opacity = 0.5;
	if (argc > index + 1
		&& !JS_IsUndefined(argv[index + 1])
		&& (!JS_IsNumber(argv[index + 1])
			|| JS_ToFloat64(ctx, &opacity, argv[index + 1]))) {
		return JS_ThrowTypeError(ctx, "opacity is a number from 0 to 1");
	}
	auto error = QString();
	if (magic == 1) {
		if (!local->replace(key, std::move(encoded.bytes), opacity, error)) {
			return JS_ThrowTypeError(ctx, "%s", error.toUtf8().constData());
		} else if (!error.isEmpty()) {
			instance->log(LogLevel::Warning, error);
		}
		return JS_UNDEFINED;
	}
	const auto persist = (argc > 2) && JS_ToBool(ctx, argv[2]);
	const auto result = local->add(
		std::move(encoded.bytes),
		opacity,
		persist,
		error);
	if (!result) {
		return JS_ThrowTypeError(ctx, "%s", error.toUtf8().constData());
	}
	return JS_NewInt32(ctx, result);
}

JSValue Instance::NativeUpload(
		JSContext *ctx,
		JSValueConst self,
		int argc,
		JSValueConst *argv) {
	const auto instance = From(ctx);
	if (!instance) {
		return JS_ThrowInternalError(ctx, "the script was stopped");
	} else if (!instance->_permissions.allows(
			Capability::AccountWrite,
			"send")) {
		return ThrowNotGranted(
			ctx,
			u"tg.uploadFile"_q,
			GrantText(Capability::AccountWrite, "send"));
	}
	auto size = std::size_t();
	const auto data = (argc > 0)
		? JS_GetUint8Array(ctx, &size, argv[0])
		: nullptr;
	if (!data) {
		return JS_ThrowTypeError(ctx, "tg.uploadFile needs a Uint8Array");
	} else if (!size) {
		return JS_ThrowTypeError(ctx, "tg.uploadFile: the file is empty");
	}
	const auto name = (argc > 1 && JS_IsString(argv[1]))
		? FromStd(ToStd(ctx, argv[1]))
		: u"file"_q;
	const auto big = (size > std::size_t(Storage::kMaxFileInMemory));
	auto prepared = MakePreparedFile({
		.id = base::RandomValue<uint64>(),
		.type = big ? SendMediaType::File : SendMediaType::SecondaryFile,
	});
	prepared->filename = name;
	prepared->filesize = int64(size);
	auto bytes = QByteArray(reinterpret_cast<const char*>(data), int(size));
	if (big) {
		prepared->content = std::move(bytes);
	} else {
		prepared->setFileData(bytes);
	}
	const auto session = instance->_session;
	const auto id = FullMsgId(
		session->userPeerId(),
		session->data().nextLocalMessageId());
	auto created = instance->newPromise();
	const auto key = created.first;
	if (!key) {
		return created.second;
	}
	auto &transfer = instance->_transfers[key];
	transfer.upload = id;
	const auto weak = base::make_weak(instance);
	auto abortId = int32_t();
	if (argc > 2 && JS_IsNumber(argv[2])) {
		JS_ToInt32(ctx, &abortId, argv[2]);
	}
	instance->abortable(key, abortId, [=] {
		if (const auto strong = weak.get()) {
			if (strong->_transfers.erase(key)) {
				strong->_session->uploader().cancel(id);
			}
		}
	});
	auto &uploader = session->uploader();
	rpl::merge(
		uploader.secondaryFileReady(),
		uploader.documentReady()
	) | rpl::filter([=](const Storage::UploadedMedia &media) {
		return media.fullId == id;
	}) | rpl::take(1) | rpl::on_next([=](const Storage::UploadedMedia &media) {
		crl::on_main(weak, [=, file = media.info.file] {
			if (const auto strong = weak.get()) {
				strong->finishUpload(key, file);
			}
		});
	}, transfer.lifetime);
	rpl::merge(
		uploader.secondaryFileFailed(),
		uploader.documentFailed()
	) | rpl::filter([=](const FullMsgId &failed) {
		return failed == id;
	}) | rpl::take(1) | rpl::on_next([=] {
		crl::on_main(weak, [=] {
			if (const auto strong = weak.get()) {
				strong->finishTransfer(key, QByteArray(), u"the upload failed"_q);
			}
		});
	}, transfer.lifetime);
	uploader.upload(id, prepared);
	const auto timeout = std::max(
		kTransferTimeout,
		crl::time(int64(size) / kSlowestBytesPerMs));
	base::call_delayed(timeout, instance, [=] {
		if (const auto strong = weak.get()) {
			strong->finishTransfer(key, QByteArray(), u"timed out"_q);
		}
	});
	return created.second;
}

void Instance::finishTransfer(int key, QByteArray bytes, QString error) {
	const auto i = _transfers.find(key);
	if (i == end(_transfers) || !_engine) {
		return;
	}
	const auto upload = i->second.upload;
	_transfers.erase(i);
	const auto ctx = _engine->ctx();
	if (!bytes.isEmpty()) {
		settle(key, true, JS_NewUint8ArrayCopy(
			ctx,
			reinterpret_cast<const uint8_t*>(bytes.constData()),
			bytes.size()));
		return;
	} else if (upload) {
		_session->uploader().cancel(upload);
	}
	const auto timedOut = (error == u"timed out"_q);
	settle(key, false, MakeTeleError(
		ctx,
		timedOut ? "timed-out" : "network",
		(upload ? u"tg.uploadFile: "_q : u"tg.downloadMedia: "_q)
			+ (error.isEmpty() ? u"the file came back empty"_q : error)));
}

void Instance::finishUpload(int key, const MTPInputFile &file) {
	const auto i = _transfers.find(key);
	if (i == end(_transfers) || !_engine) {
		return;
	}
	_transfers.erase(i);
	auto buffer = mtpBuffer();
	file.write(buffer);
	auto decoded = DecodeTl(_engine->ctx(), Bytes(buffer), "InputFile");
	if (!decoded.error.empty()) {
		settle(key, false, rpcError(0, FromStd(decoded.error)));
		return;
	}
	settle(key, true, decoded.value);
}

JSValue Instance::ParseText(
		JSContext *ctx,
		JSValueConst self,
		int argc,
		JSValueConst *argv) {
	const auto instance = From(ctx);
	if (!instance) {
		return JS_ThrowInternalError(ctx, "the script was stopped");
	} else if (argc < 2 || !JS_IsString(argv[0]) || !JS_IsString(argv[1])) {
		return JS_ThrowTypeError(ctx, "a text parser needs a string");
	}
	const auto html = (ToStd(ctx, argv[0]) == "html");
	const auto text = FromStd(ToStd(ctx, argv[1]));
	const auto tagged = html
		? TextUtilities::TextWithTagsFromHtml(text).value_or(
			TextWithTags{ text, {} })
		: ApplyMarkdown(text);
	const auto active = instance->_session ? nullptr : ActiveAccount();
	const auto session = instance->_session
		? instance->_session
		: active
		? active->maybeSession()
		: nullptr;
	if (!session) {
		return ThrowAppScope(ctx);
	}
	const auto entities = Api::EntitiesToMTP(
		session,
		TextUtilities::ConvertTextTagsToEntities(tagged.tags),
		Api::ConvertOption::SkipLocal);
	auto buffer = mtpBuffer();
	entities.write(buffer);
	auto decoded = DecodeTl(ctx, Bytes(buffer), "Vector<MessageEntity>");
	if (!decoded.error.empty()) {
		return JS_ThrowInternalError(ctx, "%s", decoded.error.c_str());
	}
	auto result = JS_NewObject(ctx);
	JS_SetPropertyStr(ctx, result, "text", NewString(ctx, tagged.text));
	JS_SetPropertyStr(ctx, result, "entities", decoded.value);
	return result;
}

JSValue Instance::NativeAbort(
		JSContext *ctx,
		JSValueConst self,
		int argc,
		JSValueConst *argv) {
	const auto instance = From(ctx);
	auto id = int32_t();
	if (!instance
		|| argc < 1
		|| !JS_IsNumber(argv[0])
		|| JS_ToInt32(ctx, &id, argv[0])) {
		return JS_UNDEFINED;
	}
	const auto i = instance->_aborts.find(id);
	if (i != end(instance->_aborts)) {
		auto cancel = std::move(i->second);
		instance->_aborts.erase(i);
		cancel();
	}
	return JS_UNDEFINED;
}

JSValue Instance::rpcError(int code, const QString &type) {
	const auto ctx = _engine->ctx();
	auto global = JS_GetGlobalObject(ctx);
	auto constructor = JS_GetPropertyStr(ctx, global, "__teleRpcError");
	JS_FreeValue(ctx, global);
	const auto text = type.toUtf8();
	JSValue args[] = {
		JS_NewInt32(ctx, code),
		JS_NewStringLen(ctx, text.constData(), text.size()),
	};
	auto result = JS_CallConstructor(ctx, constructor, 2, args);
	JS_FreeValue(ctx, args[1]);
	JS_FreeValue(ctx, constructor);
	return result;
}

JSValue Instance::TgCall(
		JSContext *ctx,
		JSValueConst self,
		int argc,
		JSValueConst *argv) {
	const auto instance = From(ctx);
	if (!instance) {
		return JS_ThrowInternalError(ctx, "the script was stopped");
	} else if (instance->app()) {
		return ThrowAppScope(ctx);
	} else if (argc < 1 || !JS_IsObject(argv[0])) {
		return JS_ThrowTypeError(ctx, "tg.call needs a request object");
	}
	auto encoded = EncodeMethod(ctx, argv[0]);
	if (!encoded.error.empty()) {
		return JS_ThrowTypeError(ctx, "%s", encoded.error.c_str());
	} else if (TakeoverMethod(encoded.method)
		&& !instance->_permissions.any(Capability::DisableApiFiltering)) {
		return ThrowTeleError(
			ctx,
			"forbidden",
			u"tg.call(%1) can take over the account, it needs the grant "
				"'unsafe.disableApiFiltering'"_q.arg(FromStd(encoded.method)));
	}
	const auto &permissions = instance->_permissions;
	auto account = AccountGrantsFor(encoded.method);
	if (account.empty()) {
		account = GiftPaymentGrants(encoded.method, encoded.bytes);
	}
	const auto covered = permissions.allows(Capability::Call, encoded.method)
		|| ranges::any_of(account, [&](const Grant &grant) {
			return permissions.allows(grant.capability, grant.scope);
		});
	if (!covered) {
		const auto &needed = account.empty()
			? Grant{ .capability = Capability::Call, .scope = encoded.method }
			: account.front();
		return ThrowNotGranted(
			ctx,
			u"tg.call(%1)"_q.arg(FromStd(encoded.method)),
			GrantText(needed.capability, needed.scope));
	}
	auto dc = MTP::ShiftedDcId();
	if (argc > 1 && JS_IsObject(argv[1])) {
		auto value = JS_GetPropertyStr(ctx, argv[1], "dc");
		auto number = int32_t();
		const auto given = !JS_IsUndefined(value);
		const auto valid = given
			&& JS_IsNumber(value)
			&& JS_ToInt32(ctx, &number, value) >= 0
			&& number > 0
			&& number < 1000;
		JS_FreeValue(ctx, value);
		if (given && !valid) {
			return JS_ThrowTypeError(ctx, "tg.call: dc is a data center id");
		} else if (valid) {
			dc = BoolProperty(ctx, argv[1], "download")
				? MTP::downloadDcId(MTP::DcId(number), 0)
				: MTP::ShiftedDcId(number);
		}
	}
	auto abortId = int32_t();
	if (argc > 2 && JS_IsNumber(argv[2])) {
		JS_ToInt32(ctx, &abortId, argv[2]);
	}
	return instance->send(
		std::move(encoded.bytes),
		std::move(encoded.resultType),
		dc,
		abortId);
}

JSValue Instance::send(std::string bytes, std::string resultType) {
	return send(std::move(bytes), std::move(resultType), 0);
}

JSValue Instance::send(
		std::string bytes,
		std::string resultType,
		MTP::ShiftedDcId dc,
		int abortId) {
	const auto ctx = _engine->ctx();
	JSValue functions[2];
	auto promise = JS_NewPromiseCapability(ctx, functions);
	if (JS_IsException(promise)) {
		return promise;
	}
	const auto key = ++_callKey;
	_calls.emplace(key, Call{
		.resolve = functions[0],
		.reject = functions[1],
		.type = std::move(resultType),
		.dc = dc,
	});
	abortable(key, abortId, [=] {
		const auto i = _calls.find(key);
		if (i != end(_calls) && i->second.request && _api) {
			_api->request(base::take(i->second.request)).cancel();
		}
	});
	transmit(key, QByteArray(bytes.data(), int(bytes.size())));
	return promise;
}

void Instance::transmit(int key, QByteArray bytes) {
	const auto scope = SendingFromScript();
	const auto call = _calls.find(key);
	const auto dc = (call != end(_calls)) ? call->second.dc : 0;
	const auto request = _api->request(RawRequest(bytes)).toDC(dc).done([=](const RawResult &result) {
		const auto i = _calls.find(key);
		if (i == end(_calls) || !_engine) {
			return;
		}
		applyResult(bytes, result.bytes);
		FeedPeers(_session, result.bytes, i->second.type);
		auto decoded = DecodeTl(
			_engine->ctx(),
			std::string_view(result.bytes.constData(), result.bytes.size()),
			i->second.type,
			filter());
		if (!decoded.error.empty()) {
			settle(
				key,
				false,
				rpcError(0, u"can't read the result: "_q + FromStd(decoded.error)));
		} else {
			settle(key, true, decoded.value);
		}
	}).fail([=](const MTP::Error &error) {
		if (!_engine) {
			return;
		}
		const auto wait = FloodWaitSeconds(error.type());
		if (wait > 0 && wait <= kFloodSleep) {
			base::call_delayed(wait * crl::time(1000) + 10, this, [=] {
				if (_engine && _calls.contains(key)) {
					transmit(key, bytes);
				}
			});
			return;
		}
		settle(key, false, rpcError(error.code(), error.type()));
	}).handleFloodErrors().send();
	if (const auto i = _calls.find(key); i != end(_calls)) {
		i->second.request = request;
	}
}

void Instance::applyResult(const QByteArray &request, const QByteArray &result) {
	const auto shortSent = (result.size() >= 4)
		&& (LeadingId(std::string_view(result.constData(), result.size()))
			== std::uint32_t(mtpc_updateShortSentMessage));
	if (!shortSent || !_engine) {
		ApplyRawUpdates(_session, result);
		return;
	}
	const auto ctx = _engine->ctx();
	auto sent = DecodeTl(
		ctx,
		std::string_view(request.constData(), request.size()),
		"Object");
	auto answer = DecodeTl(
		ctx,
		std::string_view(result.constData(), result.size()),
		"Updates");
	auto expanded = JS_UNDEFINED;
	if (sent.error.empty() && answer.error.empty()) {
		auto name = JS_GetPropertyStr(ctx, sent.value, "_");
		const auto method = ToStd(ctx, name);
		JS_FreeValue(ctx, name);
		if (method == "messages.sendMessage") {
			auto self = JS_NewBigInt64(
				ctx,
				std::int64_t(_session->userId().bare));
			JSValueConst args[] = { sent.value, answer.value, self };
			expanded = CallGlobal(ctx, "__teleExpandShortSent", args);
			JS_FreeValue(ctx, self);
		}
	}
	JS_FreeValue(ctx, sent.value);
	JS_FreeValue(ctx, answer.value);
	auto applied = false;
	if (JS_IsObject(expanded)) {
		auto encoded = EncodeTl(ctx, expanded, "Updates");
		if (encoded.error.empty()) {
			applied = ApplyRawUpdates(
				_session,
				QByteArray(encoded.bytes.data(), int(encoded.bytes.size())));
		} else {
			log(LogLevel::Warning, u"can't show the sent message: "_q
				+ FromStd(encoded.error));
		}
	} else if (JS_IsException(expanded)) {
		JS_FreeValue(ctx, JS_GetException(ctx));
	}
	JS_FreeValue(ctx, expanded);
	if (!applied) {
		ApplyRawUpdates(_session, result);
	}
}

bool Instance::answering() const {
	const auto app = _app ? _app.get() : this;
	return app->answeringSelf()
		|| ranges::any_of(app->_accountViews, [](const AccountView &view) {
			return view.instance->answeringSelf();
		});
}

void Instance::resumeFamily() {
	if (const auto app = _app.get()) {
		app->resumeFamily();
		return;
	}
	const auto weak = base::make_weak(this);
	auto views = std::vector<base::weak_ptr<Instance>>();
	for (const auto &view : _accountViews) {
		views.push_back(base::make_weak(view.instance.get()));
	}
	resume();
	for (const auto &view : views) {
		if (const auto strong = weak ? view.get() : nullptr) {
			strong->resume();
		}
	}
}

bool Instance::answeringSelf() const {
	return !_middlewares.empty()
		|| !_updateRuns.empty()
		|| !_sendRuns.empty()
		|| !_gateRuns.empty()
		|| !_commandRuns.empty();
}

void Instance::startEngine() {
	_engine->setOwner(this);
	_engine->setPausedCheck([=] {
		return ScriptsPaused() && !answering();
	});
}

void Instance::resume() {
	while (_engine && !_postponed.empty()) {
		const auto postponed = _postponed.front();
		_postponed.pop_front();
		settleNow(postponed.key, postponed.ok, postponed.value);
	}
	if (_engine) {
		_engine->resume();
	}
	if (ScriptsPaused()) {
		return;
	}
	while (_engine && !_deferred.empty()) {
		const auto callback = std::move(_deferred.front());
		_deferred.pop_front();
		callback();
	}
	if (_wakeTimer) {
		checkWake();
	}
}

void Instance::settle(int key, bool ok, JSValue value) {
	if (ScriptsPaused() && !answering()) {
		_postponed.push_back({ .key = key, .ok = ok, .value = value });
	} else {
		settleNow(key, ok, value);
	}
}

void Instance::settleNow(int key, bool ok, JSValue value) {
	const auto ctx = _engine->ctx();
	const auto i = _calls.find(key);
	if (i == end(_calls)) {
		JS_FreeValue(ctx, value);
		return;
	}
	auto call = i->second;
	_calls.erase(i);
	if (call.abortId) {
		_aborts.remove(call.abortId);
	}
	JSValueConst args[] = { value };
	auto result = _engine->call(
		ok ? call.resolve : call.reject,
		JS_UNDEFINED,
		args,
		kListenerBudget,
		u"tg.call"_q);
	JS_FreeValue(ctx, result);
	JS_FreeValue(ctx, value);
	JS_FreeValue(ctx, call.resolve);
	JS_FreeValue(ctx, call.reject);
	_engine->drain();
}

} // namespace Tele::Scripting
