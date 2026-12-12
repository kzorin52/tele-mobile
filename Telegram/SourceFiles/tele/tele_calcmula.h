#pragma once

struct SendingAlbum;
struct FullReplyTo;
enum class SendMediaType;

namespace Api {
struct MessageToSend;
struct SendAction;
} // namespace Api

namespace Main {
class Session;
} // namespace Main

namespace Ui {
struct PreparedList;
} // namespace Ui

namespace Tele {

struct CalcmulaResult {
	QString value;
	QString error;
	QString warning;
	QString suggestion;
	QString suggestionValue;
};

struct CalcmulaBuilt {
	QString query;
	QString fallback;
	bool invalid = false;
};

[[nodiscard]] bool CalcmulaMessage(const Api::MessageToSend &message);
[[nodiscard]] bool CalcmulaCaption(
	const Api::MessageToSend &message,
	Fn<void(Api::MessageToSend&&)> send);
[[nodiscard]] bool CalcmulaFiles(
	Ui::PreparedList &list,
	SendMediaType type,
	const std::shared_ptr<SendingAlbum> &album,
	const Api::SendAction &action);

[[nodiscard]] QString CalcmulaQuery(const QString &text);
[[nodiscard]] CalcmulaResult CalcmulaCached(const QString &query);
void CalcmulaCompute(
	not_null<Main::Session*> session,
	const QString &query,
	Fn<void(CalcmulaResult)> done);
[[nodiscard]] CalcmulaBuilt CalcmulaBuild(
	not_null<Main::Session*> session,
	const FullReplyTo &replyTo,
	const QString &typed);
void CalcmulaComputeBuilt(
	not_null<Main::Session*> session,
	const CalcmulaBuilt &built,
	Fn<void(QString query, CalcmulaResult result)> done);
void CalcmulaSendRaw(const QString &text, Fn<void()> send);
void CalcmulaSendSuggestion(
	const QString &text,
	const QString &expression,
	Fn<void()> send);

} // namespace Tele
