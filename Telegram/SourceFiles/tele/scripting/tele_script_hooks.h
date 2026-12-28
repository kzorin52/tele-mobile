#pragma once

#include "data/data_types.h"
#include "mtproto/mtproto_response.h"
#include "tele/scripting/tele_script_timing.h"
#include "tele/scripting/tele_script_ui.h"
#include "tele/tele_notices.h"

class PeerData;
class QMimeData;
class QUrl;
class DocumentData;
class HistoryItem;
class PhotoData;
class UserData;
struct SendingAlbum;
enum class SendMediaType;

namespace MTP {
class Instance;
} // namespace MTP

namespace Main {
class Session;
} // namespace Main

namespace Api {
struct MessageToSend;
struct SendAction;
} // namespace Api

namespace Data {
struct ItemNotification;
struct ResolvedForwardDraft;
} // namespace Data

namespace Ui {
class PopupMenu;
class InputField;
struct PreparedList;
} // namespace Ui

namespace InlineBots {
class Result;
} // namespace InlineBots

namespace Window {
class SessionController;
} // namespace Window

namespace Tele {
enum class MenuKind : uchar;
} // namespace Tele

namespace Tele::Scripting {

class Instance;

[[nodiscard]] bool BeforeSend(
	not_null<MTP::Instance*> instance,
	mtpRequestId requestId,
	const mtpPrime *body,
	int size,
	MTP::ShiftedDcId shiftedDcId,
	mtpRequestId afterRequestId,
	crl::time msCanWait,
	Fn<void(mtpBuffer)> deliver);
[[nodiscard]] bool Held(
	not_null<MTP::Instance*> instance,
	mtpRequestId requestId);
void BeforeResult(
	not_null<MTP::Instance*> instance,
	const MTP::Response &response);
[[nodiscard]] bool BeforeUpdate(
	not_null<MTP::Instance*> instance,
	const MTP::Response &message,
	Fn<void(const MTP::Response&)> deliver);

[[nodiscard]] bool ScriptsHoldSend(
	not_null<Main::Session*> session,
	PeerId peerId);
[[nodiscard]] bool InterceptSendMessage(
	not_null<Main::Session*> session,
	const Api::MessageToSend &message,
	std::optional<MsgId> localMessageId);
[[nodiscard]] bool InterceptSendFiles(
	not_null<Main::Session*> session,
	Ui::PreparedList &list,
	SendMediaType type,
	const std::shared_ptr<SendingAlbum> &album,
	const Api::SendAction &action);
[[nodiscard]] bool InterceptSendExisting(
	const Api::MessageToSend &message,
	DocumentData *document,
	PhotoData *photo,
	std::optional<MsgId> localMessageId);
[[nodiscard]] bool InterceptSendInline(
	not_null<Main::Session*> session,
	not_null<UserData*> bot,
	const std::shared_ptr<InlineBots::Result> &result,
	const Api::SendAction &action,
	std::optional<MsgId> localMessageId,
	const Fn<void(bool)> &done);
[[nodiscard]] bool RewritesResults(
	not_null<Main::Session*> session,
	std::string_view method);
[[nodiscard]] bool InterceptDrop(
	not_null<PeerData*> peer,
	not_null<const QMimeData*> data,
	Fn<void(not_null<const QMimeData*>)> replay);
[[nodiscard]] bool InterceptForward(
	not_null<Main::Session*> session,
	Data::ResolvedForwardDraft &draft,
	const Api::SendAction &action,
	FnMut<void()> &done,
	const Fn<void(const MessageIdsList&)> &sent);
[[nodiscard]] bool InterceptSendRich(
	not_null<HistoryItem*> item,
	const MTPInputRichMessage &richMessage,
	const Api::SendAction &action);

void AppendScriptActions(
	not_null<Ui::PopupMenu*> menu,
	MenuKind kind,
	not_null<PeerData*> peer,
	MsgId messageId = 0,
	const QString &text = QString(),
	MsgId topicId = 0,
	PeerId sublistPeerId = 0);

struct ScriptCommandRow {
	QString name;
	QString description;
	QString args;
	QString script;
};

[[nodiscard]] std::vector<ScriptCommandRow> ScriptCommands(
	not_null<PeerData*> peer);
[[nodiscard]] bool RunTypedCommand(
	not_null<PeerData*> peer,
	not_null<Ui::InputField*> field);
[[nodiscard]] bool ChooseScriptCommand(
	not_null<PeerData*> peer,
	not_null<Ui::InputField*> field,
	const QString &command);

void SetupScripts(not_null<Main::Session*> session);
void StartAppScripts(rpl::lifetime &lifetime);
void FinishAppScripts();
void TurnOffAllScripts();
[[nodiscard]] std::unique_ptr<Instance> AttachAppScript(
	not_null<Main::Session*> session,
	not_null<Instance*> app,
	Fn<void()> gone);
[[nodiscard]] rpl::producer<> ScriptAccountsChanges();

void ScriptNotice(
	not_null<Main::Session*> session,
	const QString &script,
	NoticeTone tone,
	TextWithEntities text,
	std::vector<NoticeButton> buttons = {});

void AddProfileRows(
	not_null<PeerData*> peer,
	Fn<void(
		QString label,
		rpl::producer<TextWithEntities> value,
		Fn<void()> click)> add);

[[nodiscard]] bool CapturesMessages(not_null<Main::Session*> session);
void DispatchMessage(
	not_null<Main::Session*> session,
	FullMsgId id,
	const std::string &bytes);
[[nodiscard]] bool InterceptLink(
	const QString &url,
	const QVariant &context);
[[nodiscard]] bool InterceptNotification(
	const Data::ItemNotification &notification);
void FeedDeleted(
	not_null<Main::Session*> session,
	PeerId channel,
	const QVector<MTPint> &ids);

struct ScriptState {
	QString id;
	QString name;
	QString version;
	QString description;
	QString author;
	QString icon;
	QString homepage;
	QString path;
	QString root;
	QString error;
	QString source;
	QString update;
	QStringList declared;
	QStringList requested;
	QStringList granted;
	bool folder = false;
	bool enabled = false;
	bool running = false;
	bool approval = false;
	bool settings = false;
	bool app = false;

	friend inline bool operator==(
		const ScriptState &,
		const ScriptState &) = default;
};

[[nodiscard]] QString DefaultScriptsFolder();
[[nodiscard]] QString ScriptsFolder();
void SetScriptsFolder(const QString &path);
void PrepareScriptsFolder();

[[nodiscard]] std::vector<ScriptState> Scripts(
	not_null<Main::Session*> session);
void SetScriptEnabled(
	not_null<Main::Session*> session,
	const QString &id,
	bool enabled);
void WhenScriptStarted(
	not_null<Main::Session*> session,
	const QString &id,
	Fn<void()> done);
void ApproveScript(not_null<Main::Session*> session, const QString &id);
void RevokeScriptGrant(
	not_null<Main::Session*> session,
	const QString &id,
	const QString &grant);

struct ScriptStorageUsage {
	int keys = 0;
	qint64 bytes = 0;
	int locals = 0;
	qint64 localBytes = 0;
};
[[nodiscard]] ScriptStorageUsage ScriptStorageInfo(
	not_null<Main::Session*> session,
	const QString &id);
void ClearScriptStorage(not_null<Main::Session*> session, const QString &id);
[[nodiscard]] HookTimings ScriptTimingInfo(
	not_null<Main::Session*> session,
	const QString &id);

[[nodiscard]] QString ScriptInstallTarget(const QString &fileName);
[[nodiscard]] QString InstallScript(
	const QString &fileName,
	const QByteArray &content);
[[nodiscard]] QString UpdateScript(
	const QString &id,
	const QByteArray &content);
[[nodiscard]] QString RemoveScript(
	not_null<Main::Session*> session,
	const QString &id);

struct ScriptPeek {
	QString name;
	QString version;
	QStringList grants;
	int tele = 0;
	bool app = false;
};
[[nodiscard]] ScriptPeek PeekScriptContent(const QByteArray &content);
[[nodiscard]] bool NewerScriptVersion(
	const QString &current,
	const QString &candidate);

struct ScriptDownload {
	QByteArray content;
	QString name;
	QString etag;
	QString error;
	bool notModified = false;
};
[[nodiscard]] bool AllowedScriptLink(const QUrl &url);
void DownloadScript(
	const QUrl &url,
	const QString &etag,
	qint64 limit,
	Fn<void(ScriptDownload)> done);

[[nodiscard]] QString ScriptSource(const QString &id);
void SetScriptSource(
	const QString &id,
	const QString &url,
	const QString &etag = QString(),
	const QString &version = QString());
void CheckScriptUpdates(
	const QString &id = QString(),
	Fn<void(QString)> done = nullptr);
[[nodiscard]] std::optional<ScriptPageView> ScriptSettingsView(
	not_null<Main::Session*> session,
	const QString &id);
[[nodiscard]] rpl::producer<> ScriptsChanged(
	not_null<Main::Session*> session);

struct ScriptLogLine {
	qint64 time = 0;
	QString level;
	QString text;
	QByteArray values;
};

struct ScriptLogged {
	QString id;
	ScriptLogLine line;
};

[[nodiscard]] std::vector<ScriptLogLine> ScriptLog(
	not_null<Main::Session*> session,
	const QString &id);
[[nodiscard]] rpl::producer<ScriptLogged> ScriptLogChanges(
	not_null<Main::Session*> session);
void ClearScriptLog(not_null<Main::Session*> session, const QString &id);
[[nodiscard]] int EmitScriptEvent(
	not_null<Main::Session*> session,
	const QString &from,
	const QString &fromName,
	const QString &event,
	const QByteArray &payload,
	const QString &target);
void ReloadScript(not_null<Main::Session*> session, const QString &id);
void RescanScripts(not_null<Main::Session*> session);
void ScriptFilesChanged();
void EvaluateInScript(
	not_null<Main::Session*> session,
	const QString &target,
	const QString &code,
	Fn<void(bool, QString, QByteArray)> done);

class SendingFromScript final {
public:
	SendingFromScript();
	~SendingFromScript();

	SendingFromScript(const SendingFromScript &) = delete;
	SendingFromScript &operator=(const SendingFromScript &) = delete;

};

} // namespace Tele::Scripting
