#pragma once

#include "base/timer.h"
#include "base/unique_qptr.h"
#include "base/weak_ptr.h"
#include "mtproto/sender.h"
#include "tele/scripting/tele_script_engine.h"
#include "tele/scripting/tele_script_messages.h"
#include "tele/scripting/tele_script_permissions.h"
#include "tele/scripting/tele_script_scope.h"
#include "tele/scripting/tele_script_storage.h"
#include "tele/scripting/tele_script_tl.h"
#include "tele/scripting/tele_script_ui.h"
#include "ui/text/text_entity.h"

#include <quickjs.h>

#include <QtCore/QPointer>
#ifndef DESKTOP_APP_MOBILE
#include <QtCore/QProcess>
#endif // !DESKTOP_APP_MOBILE

#include <deque>
#include <map>
#include <string>
#include <vector>

class PeerData;
class QShortcut;

namespace Data {
class DocumentMedia;
class PhotoMedia;
} // namespace Data

namespace Window {
class SessionController;
} // namespace Window

namespace Main {
class Session;
} // namespace Main

namespace Tele::TlRuntime {
struct Combinator;
} // namespace Tele::TlRuntime

namespace Tele::Scripting {

class LocalMessages;

struct ScriptFile {
	QString id;
	QString entry;
	QString root;
	bool folder = false;
};

struct ScriptMeta {
	QString version;
	QString description;
	QString author;
	QString icon;
	QString homepage;
	LocalizedText names;
	LocalizedText descriptions;
	int tele = 0;
	bool app = false;

	friend inline bool operator==(
		const ScriptMeta &,
		const ScriptMeta &) = default;
};

enum class TurnedOff : uchar {
	Failures,
	Busy,
	Windows,
};

struct ActionContext {
	PeerData *peer = nullptr;
	MsgId messageId = 0;
	QString text;
	MsgId topicId = 0;
	PeerId sublistPeerId = 0;
};

struct ScriptIcon;

struct ScriptAction {
	int id = 0;
	QString key;
	QString text;
	std::shared_ptr<const ScriptIcon> icon;
};

struct ScriptCommand {
	int id = 0;
	QString name;
	QString description;
	QString args;
};

struct SendFileInfo {
	QString name;
	int64 size = 0;
	QString type;
};

struct InlineSendInfo {
	PeerId bot = 0;
	uint64 queryId = 0;
	QString id;
	QString title;
	QString description;
};

struct SendData {
	QString kind;
	TextWithTags text;
	PeerData *peer = nullptr;
	MsgId replyTo = 0;
	TimeId scheduled = 0;
	bool silent = false;
	std::optional<bool> silentOption;
	bool silentForced = false;
	std::vector<SendFileInfo> files;
	DocumentData *document = nullptr;
	PhotoData *photo = nullptr;
	std::vector<FullMsgId> forwards;
	std::optional<InlineSendInfo> inlineResult;
	mtpBuffer rich;
};

struct DropFile {
	QString name;
	QString path;
	int64 size = 0;
};

struct DropData {
	PeerId peer = 0;
	std::vector<DropFile> files;
	QStringList urls;
	QString text;
	bool image = false;
};

struct NotificationData {
	PeerId peer = 0;
	MsgId msg = 0;
	PeerId from = 0;
	int kind = 0;
};

struct MiddlewareOutcome {
	std::optional<std::string> bytes;
};

using MiddlewareNext = Fn<void(std::string, Fn<void(std::string)>)>;
using MiddlewareFinish = Fn<void(MiddlewareOutcome)>;

class Instance final : public base::has_weak_ptr {
public:
	Instance(
		Main::Session *session,
		ScriptFile file,
		not_null<ScriptStorage*> storage,
		not_null<ScriptStorage*> localStorage,
		Fn<void(LogLevel, QString, QString, QByteArray)> output,
		Fn<void(TurnedOff)> failed);
	~Instance();

	void setGuardKey(uint64 key);
	[[nodiscard]] std::optional<StripRequest> waiting() const;

	[[nodiscard]] bool load();
	[[nodiscard]] bool run();
	[[nodiscard]] bool app() const;
	[[nodiscard]] std::unique_ptr<Instance> makeAccountView(
		not_null<Main::Session*> session,
		not_null<ScriptStorage*> storage,
		not_null<ScriptStorage*> localStorage);
	void setDetach(Fn<void()> detach);
	void startScratch();
	void evaluate(QString code, Fn<void(bool, QString, QByteArray)> done);
	[[nodiscard]] const Permissions &permissions() const;
	[[nodiscard]] const ScriptFile &file() const;
	[[nodiscard]] QString name() const;
	[[nodiscard]] const ScriptMeta &meta() const;
	[[nodiscard]] bool listens(const QString &event) const;
	void receive(
		const QString &event,
		const QByteArray &payload,
		const QString &fromId,
		const QString &fromName);
	[[nodiscard]] bool allowWindow();
	[[nodiscard]] QString error() const;
	[[nodiscard]] bool overran() const;
	[[nodiscard]] std::vector<QString> files() const;
	[[nodiscard]] HookTimings timings() const;

	[[nodiscard]] bool listens() const;
	[[nodiscard]] std::vector<int> middlewares(std::string_view method) const;
	[[nodiscard]] bool hasRegistration(int id) const;
	void runMiddleware(
		int id,
		const TlRuntime::Combinator &method,
		std::string request,
		MiddlewareNext next,
		MiddlewareFinish finish);
	[[nodiscard]] bool interceptsUpdates() const;
	[[nodiscard]] bool interceptsSends(const QString &kind) const;
	[[nodiscard]] std::vector<ScriptAction> actions(int menu) const;
	[[nodiscard]] bool actionVisible(int id, const ActionContext &context);
	void runAction(int id, const ActionContext &context);
	[[nodiscard]] std::vector<ScriptCommand> commands(
		not_null<PeerData*> peer) const;
	void runCommand(
		int id,
		QString args,
		QString full,
		not_null<PeerData*> peer,
		MsgId topicId,
		PeerId sublistPeerId,
		Fn<void(TextWithTags)> setText,
		Fn<void(std::optional<TextWithTags>, bool)> done);
	[[nodiscard]] bool hasSettings() const;
	[[nodiscard]] std::optional<ScriptPageView> settingsView();
	void setChangedCallback(Fn<void()> callback);
	void interceptSend(
		SendData data,
		Fn<void(std::optional<SendData>)> done);
	void interceptUpdates(
		std::string bytes,
		Fn<void(std::optional<std::string>)> done);
	[[nodiscard]] bool decorates() const;
	void decorate(FullMsgId id, std::string_view bytes);
	[[nodiscard]] bool interceptsLinks() const;
	void interceptLink(QString url, Fn<void(std::optional<QString>)> done);
	[[nodiscard]] bool interceptsNotifications() const;
	[[nodiscard]] bool interceptsDrops() const;
	void interceptDrop(DropData data, Fn<void(bool)> done);
	void interceptNotification(NotificationData data, Fn<void(bool)> done);
	struct ProfileRowSpec {
		int id = 0;
		QString label;
		bool clickable = false;
	};
	[[nodiscard]] std::vector<ProfileRowSpec> profileRows() const;
	void profileRowValue(
		int id,
		not_null<PeerData*> peer,
		Fn<void(std::optional<QString>)> done);
	void profileRowClick(int id, not_null<PeerData*> peer);
	void updates(std::string_view reply);

	[[nodiscard]] static Instance *From(JSContext *ctx);
	[[nodiscard]] JSContext *context() const;
	[[nodiscard]] not_null<Main::Session*> session() const;
	[[nodiscard]] rpl::lifetime &extensionsLifetime();
	[[nodiscard]] std::pair<int, JSValue> newPromise();
	void settle(int key, bool ok, JSValue value);
	void abortable(int key, int abortId, Fn<void()> cancel);
	[[nodiscard]] int keep(JSValueConst function);
	void callKept(int id, Fn<JSValue(JSContext*)> payload, const QString &where);
	void postKept(int id, Fn<JSValue(JSContext*)> payload, const QString &where);
	void forgetKept(int id);

private:
	struct Call {
		JSValue resolve = JS_UNDEFINED;
		JSValue reject = JS_UNDEFINED;
		std::string type;
		MTP::ShiftedDcId dc = 0;
		mtpRequestId request = 0;
		int abortId = 0;
	};
	enum class Kind : uchar {
		Extension,
		Listener,
		Rpc,
		Update,
		Unload,
		Send,
		Action,
		Command,
		Decorator,
		Link,
		Notification,
		ChatOpened,
		ComposeInput,
		Shortcut,
		Button,
		ProfileRow,
		ToastAction,
		OptionChange,
		ScriptEvent,
		Connection,
		Wake,
		Theme,
		Player,
		CallState,
		Colors,
		Drop,
		MenuItem,
		SettingsEntry,
		QuickAction,
		WidgetObserve,
		WidgetChange,
		Accounts,
	};
	struct Registration {
		Kind kind = Kind::Listener;
		std::vector<std::string> keys;
		JSValue fn = JS_UNDEFINED;
		JSValue visible = JS_UNDEFINED;
		int menu = -1;
		QString key;
		QString text;
		QString extra;
		std::shared_ptr<const ScriptIcon> icon;
	};
	struct Middleware {
		MiddlewareNext next;
		MiddlewareFinish finish;
		const TlRuntime::Combinator *method = nullptr;
		QString where;
		bool nextCalled = false;
		bool filtered = false;
	};
	struct UpdateRun {
		Fn<void(std::optional<std::string>)> done;
	};
	struct Page {
		JSValue items = JS_UNDEFINED;
		JSValue rendered = JS_UNDEFINED;
		QString title;
		std::vector<PageRow> rows;
		rpl::event_stream<> invalidated;
		rpl::event_stream<> closed;
	};
	struct CommandRun {
		Fn<void(TextWithTags)> setText;
		Fn<void(std::optional<TextWithTags>, bool)> done;
		QString where;
	};
	struct GateRun {
		Fn<void(std::optional<QString>)> done;
		QString where;
		QString fallback;
	};
	struct DecorateRun {
		FullMsgId id;
		int registration = 0;
	};
	struct SendRun {
		Fn<void(std::optional<SendData>)> done;
		SendData data;
	};
	struct Postponed {
		int key = 0;
		bool ok = false;
		JSValue value = JS_UNDEFINED;
	};
	struct AccountView {
		not_null<Main::Session*> session;
		std::unique_ptr<Instance> instance;
	};
	struct AccountsSnapshot {
		std::vector<std::int64_t> ids;
		std::int64_t active = 0;
	};
	struct Transfer {
		std::shared_ptr<Data::DocumentMedia> document;
		std::shared_ptr<Data::PhotoMedia> photo;
		FullMsgId upload;
		rpl::lifetime lifetime;
	};

	static JSValue TgCall(
		JSContext *ctx,
		JSValueConst self,
		int argc,
		JSValueConst *argv);
	static JSValue TgRegister(
		JSContext *ctx,
		JSValueConst self,
		int argc,
		JSValueConst *argv,
		int magic);
	static JSValue Dispose(
		JSContext *ctx,
		JSValueConst self,
		int argc,
		JSValueConst *argv,
		int magic);
	static JSValue TgOnUnload(
		JSContext *ctx,
		JSValueConst self,
		int argc,
		JSValueConst *argv);
	static JSValue NextCalled(
		JSContext *ctx,
		JSValueConst self,
		int argc,
		JSValueConst *argv,
		int magic);
	static JSValue MiddlewareSettled(
		JSContext *ctx,
		JSValueConst self,
		int argc,
		JSValueConst *argv,
		int magic);
	static JSValue UpdatesSettled(
		JSContext *ctx,
		JSValueConst self,
		int argc,
		JSValueConst *argv,
		int magic);
	static JSValue UpdateFault(
		JSContext *ctx,
		JSValueConst self,
		int argc,
		JSValueConst *argv,
		int magic);
	static JSValue TgStorage(
		JSContext *ctx,
		JSValueConst self,
		int argc,
		JSValueConst *argv,
		int magic);
	static JSValue TgPeersGet(
		JSContext *ctx,
		JSValueConst self,
		int argc,
		JSValueConst *argv);
	static JSValue TgPeersSelf(
		JSContext *ctx,
		JSValueConst self,
		int argc,
		JSValueConst *argv);
	static JSValue TgPeersResolve(
		JSContext *ctx,
		JSValueConst self,
		int argc,
		JSValueConst *argv);
	static JSValue TgUi(
		JSContext *ctx,
		JSValueConst self,
		int argc,
		JSValueConst *argv,
		int magic);
	static JSValue TgClipboard(
		JSContext *ctx,
		JSValueConst self,
		int argc,
		JSValueConst *argv,
		int magic);
	static JSValue TgRandomId(
		JSContext *ctx,
		JSValueConst self,
		int argc,
		JSValueConst *argv);
	static JSValue ParseText(
		JSContext *ctx,
		JSValueConst self,
		int argc,
		JSValueConst *argv);
	static JSValue NativePeer(
		JSContext *ctx,
		JSValueConst self,
		int argc,
		JSValueConst *argv);
	static JSValue NativeEvent(
		JSContext *ctx,
		JSValueConst self,
		int argc,
		JSValueConst *argv,
		int magic);
	static JSValue NativeDeleted(
		JSContext *ctx,
		JSValueConst self,
		int argc,
		JSValueConst *argv);
	static JSValue NativeRead(
		JSContext *ctx,
		JSValueConst self,
		int argc,
		JSValueConst *argv);
	static JSValue TgDialog(
		JSContext *ctx,
		JSValueConst self,
		int argc,
		JSValueConst *argv,
		int magic);
	static JSValue NativeAction(
		JSContext *ctx,
		JSValueConst self,
		int argc,
		JSValueConst *argv,
		int magic);
	static JSValue NativePage(
		JSContext *ctx,
		JSValueConst self,
		int argc,
		JSValueConst *argv,
		int magic);
	static JSValue NativeCommand(
		JSContext *ctx,
		JSValueConst self,
		int argc,
		JSValueConst *argv);
	static JSValue CommandSettled(
		JSContext *ctx,
		JSValueConst self,
		int argc,
		JSValueConst *argv,
		int magic);
	static JSValue CommandSetText(
		JSContext *ctx,
		JSValueConst self,
		int argc,
		JSValueConst *argv,
		int magic);
	static JSValue NativeSend(
		JSContext *ctx,
		JSValueConst self,
		int argc,
		JSValueConst *argv);
	static JSValue SendsSettled(
		JSContext *ctx,
		JSValueConst self,
		int argc,
		JSValueConst *argv,
		int magic);
	static JSValue NativeDownload(
		JSContext *ctx,
		JSValueConst self,
		int argc,
		JSValueConst *argv);
	static JSValue NativeUpload(
		JSContext *ctx,
		JSValueConst self,
		int argc,
		JSValueConst *argv);
	static JSValue NativeApp(
		JSContext *ctx,
		JSValueConst self,
		int argc,
		JSValueConst *argv,
		int magic);
	static JSValue NativeData(
		JSContext *ctx,
		JSValueConst self,
		int argc,
		JSValueConst *argv,
		int magic);
	static JSValue NativeSystem(
		JSContext *ctx,
		JSValueConst self,
		int argc,
		JSValueConst *argv,
		int magic);
	static JSValue GateSettled(
		JSContext *ctx,
		JSValueConst self,
		int argc,
		JSValueConst *argv,
		int magic);
	static JSValue NativeDecorate(
		JSContext *ctx,
		JSValueConst self,
		int argc,
		JSValueConst *argv,
		int magic);
	static JSValue DecoratorSettled(
		JSContext *ctx,
		JSValueConst self,
		int argc,
		JSValueConst *argv,
		int magic);
	static JSValue NativePeerOverride(
		JSContext *ctx,
		JSValueConst self,
		int argc,
		JSValueConst *argv);
	static JSValue NativeLocal(
		JSContext *ctx,
		JSValueConst self,
		int argc,
		JSValueConst *argv,
		int magic);
	static JSValue NativeAbort(
		JSContext *ctx,
		JSValueConst self,
		int argc,
		JSValueConst *argv);
	static JSValue TgAccounts(
		JSContext *ctx,
		JSValueConst self,
		int argc,
		JSValueConst *argv,
		int magic);
	static JSValue Evaluated(
		JSContext *ctx,
		JSValueConst self,
		int argc,
		JSValueConst *argv,
		int magic);

	[[nodiscard]] JSValue makeTg();
	[[nodiscard]] bool attach(not_null<Instance*> app);
	[[nodiscard]] JSValue accountTg(not_null<Main::Session*> session);
	void dropAccount(not_null<Main::Session*> session);
	[[nodiscard]] std::vector<JSValue> takeRejects();
	void rejectOrphans();
	void watchAccounts();
	void checkAccounts();
	[[nodiscard]] AccountsSnapshot snapshotAccounts() const;
	[[nodiscard]] JSValue makeNatives();
	[[nodiscard]] JSValue peerInfo(not_null<PeerData*> peer);
	[[nodiscard]] JSValue resolve(QString username);
	void resolveRemote(int key, QString username);
	[[nodiscard]] JSValue invoke(
		JSValueConst function,
		std::span<JSValueConst> args,
		crl::time budget,
		const QString &where);
	[[nodiscard]] std::vector<JSValue> listenersFor(std::string_view name) const;
	[[nodiscard]] JSValue disposer(int id);
	void forget(int id);
	void release(std::vector<JSValue> &values);
	void fault(const QString &where, const QString &text);
	void countFailure();
	void turnOff(TurnedOff why, const QString &reason);
	[[nodiscard]] bool answeringSelf() const;
	void resumeFamily();
	void settleNow(int key, bool ok, JSValue value);
	[[nodiscard]] bool answering() const;
	void startEngine();
	void resume();
	void nextResult(int key, int call, std::string bytes);
	void finishMiddleware(int key, MiddlewareOutcome outcome);
	void finishUpdates(int key, std::optional<std::string> result);
	void finishTransfer(int key, QByteArray bytes, QString error);
	void finishSave(int key, QString path, QString error);
	void finishSend(int key, std::optional<SendData> result);
	void release(Registration &registration);
	void finishCommand(int key, std::optional<TextWithTags> text, bool failed);
	[[nodiscard]] std::optional<TextWithTags> textFromValue(
		JSValueConst value,
		const QString &where);
	[[nodiscard]] JSValue actionContext(const ActionContext &context);
	[[nodiscard]] std::optional<std::vector<PageRow>> renderPage(int id);
	void pageEvent(int id, int index, QVariant value);
	[[nodiscard]] QString pageLabel(int id, int index, double value);
	void openPage(int id, std::shared_ptr<Ui::Show> show);
	[[nodiscard]] std::optional<ScriptPageView> pageView(int id);
	void disposePage(int id);
	[[nodiscard]] std::optional<SendData> readSend(JSValueConst message, SendData data);
	void decorateWith(int registration, FullMsgId id, std::string_view bytes);
	void runGate(
		Kind kind,
		const char *runner,
		JSValue payload,
		QString where,
		QString fallback,
		Fn<void(std::optional<QString>)> done,
		std::optional<int> only = std::nullopt);
	void callOne(int id, bool second, JSValue payload, const QString &where);
	void finishGate(int key, std::optional<QString> result);
	void watchChats();
	void watchCompose();
	void watchOptions();
	void watchConnection();
	void watchWake();
	void checkWake();
	[[nodiscard]] JSValue connectionValue(JSContext *ctx) const;
	[[nodiscard]] JSValue playerValue(JSContext *ctx);
	[[nodiscard]] JSValue callValue(JSContext *ctx);
	void watchTheme();
	void syncSurfaces();
	void clickRegistration(
		int id,
		Fn<JSValue(JSContext*)> payload,
		const QString &where);
	void watchPlayer();
	void watchCalls();
	void attachShortcut(int id);
	void callRegistered(Kind kind, JSValue payload, const QString &where);
	[[nodiscard]] std::optional<MessageDecoration> decorationFromValue(
		JSValueConst value,
		QString &error);
	void finishUpload(int key, const MTPInputFile &file);
	[[nodiscard]] JSValue then(
		JSValue promise,
		JSCFunctionMagic *function,
		int key);
	[[nodiscard]] DecodeFilter filter() const;
	[[nodiscard]] JSValue rpcErrorFrom(std::string_view bytes);
	[[nodiscard]] JSValue send(
		std::string bytes,
		std::string resultType);
	void transmit(int key, QByteArray bytes);
	[[nodiscard]] JSValue send(
		std::string bytes,
		std::string resultType,
		MTP::ShiftedDcId dc,
		int abortId = 0);
	void applyResult(const QByteArray &request, const QByteArray &result);
	[[nodiscard]] JSValue rpcError(int code, const QString &type);
	void log(LogLevel level, QString text, QByteArray values = {});
	void stop();

	Main::Session *const _session = nullptr;
	const ScriptFile _file;
	const Fn<void(LogLevel, QString, QString, QByteArray)> _output;
	const Fn<void(TurnedOff)> _failed;
	uint64 _guardKey = 0;
	base::weak_ptr<Instance> _app;
	std::vector<crl::time> _opened;
	crl::time _loggedFrom = 0;
	int _logged = 0;
	const not_null<ScriptStorage*> _storage;
	std::unique_ptr<LocalMessages> _local;
	base::flat_map<int, Fn<void()>> _aborts;
	std::unique_ptr<Engine> _engine;
	std::optional<MTP::Sender> _api;
	std::vector<AccountView> _accountViews;
	Fn<void()> _detach;
	AccountsSnapshot _accounts;
	rpl::lifetime _accountsLifetime;
	bool _watchingAccounts = false;
	bool _stopping = false;
	std::vector<JSValue> _orphanedRejects;
	JSValue _definition = JS_UNDEFINED;
	JSValue _tg = JS_UNDEFINED;
	JSValue _cleanup = JS_UNDEFINED;
	JSValue _setup = JS_UNDEFINED;
	JSValue _unwrap = JS_UNDEFINED;
	QString _name;
	ScriptMeta _meta;
	QString _error;
	Permissions _permissions;
	std::map<int, Registration> _registrations;
	int _registrationKey = 0;
	std::map<int, Middleware> _middlewares;
	int _middlewareKey = 0;
	std::map<int, UpdateRun> _updateRuns;
	std::map<int, Transfer> _transfers;
	std::map<int, SendRun> _sendRuns;
	std::map<int, CommandRun> _commandRuns;
	std::map<int, DecorateRun> _decorateRuns;
	int _decorateRunKey = 0;
	std::map<int, GateRun> _gateRuns;
	int _gateRunKey = 0;
	std::map<int, base::unique_qptr<QShortcut>> _shortcuts;
	rpl::lifetime _chatsLifetime;
	rpl::lifetime _composeLifetime;
	rpl::lifetime _optionsLifetime;
	rpl::lifetime _connectionLifetime;
	rpl::lifetime _systemLifetime;
	std::map<int, rpl::lifetime> _widgetObservers;
	rpl::lifetime _extensionsLifetime;
	std::map<int, std::unique_ptr<char>> _colorOwners;
#ifndef DESKTOP_APP_MOBILE
	std::map<int, QPointer<QProcess>> _processes;
#endif // !DESKTOP_APP_MOBILE
	QString _lastPlayer;
	QString _lastCall;
	bool _watchingTheme = false;
	bool _watchingPlayer = false;
	bool _watchingCalls = false;
	std::unique_ptr<base::Timer> _wakeTimer;
	qint64 _lastBeat = 0;
	QString _lastConnection;
	bool _watchingChats = false;
	bool _watchingCompose = false;
	bool _watchingOptions = false;
	bool _watchingConnection = false;
	int _commandRunKey = 0;
	int _sendRunKey = 0;
	std::map<int, std::unique_ptr<Page>> _pages;
	int _pageKey = 0;
	int _settingsPage = 0;
	Fn<void()> _changed;
	int _updateRunKey = 0;
	std::map<int, Call> _calls;
	std::deque<Postponed> _postponed;
	std::deque<Fn<void()>> _deferred;
	rpl::lifetime _resumedLifetime;
	int _callKey = 0;
	int _failures = 0;
	std::map<int, Fn<void(bool, QString, QByteArray)>> _evaluations;
	int _evaluationKey = 0;
	bool _started = false;

};

} // namespace Tele::Scripting
