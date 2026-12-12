#include "tele/tele_calcmula.h"

#include "api/api_common.h"
#include "apiwrap.h"
#include "data/components/ephemeral_messages.h"
#include "data/data_session.h"
#include "data/data_user.h"
#include "history/history.h"
#include "history/history_item.h"
#include "main/main_session.h"
#include "storage/localimageloader.h"
#include "tele/tele_launch_flags.h"
#include "tele/tele_lowercase.h"
#include "tele/tele_notices.h"
#include "tele/tele_options.h"
#include "ui/chat/attach/attach_prepare.h"
#include "ui/text/text_entity.h"
#include "window/window_session_controller.h"

#include <QtCore/QCoreApplication>
#include <QtCore/QJsonArray>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <QtCore/QRegularExpression>
#include <QtNetwork/QNetworkAccessManager>
#include <QtNetwork/QNetworkReply>
#include <QtNetwork/QNetworkRequest>

namespace Tele {
namespace {

constexpr auto kTransferTimeout = 10 * 1000;
constexpr auto kMaxSize = qint64(64 * 1024);
constexpr auto kUrl = "https://calcmula.app/api/calc?q=";
constexpr auto kOffError = "calcmula is off for this launch";
constexpr auto kCacheSize = 32;
constexpr auto kCacheLifetime = 5 * 60 * crl::time(1000);
constexpr auto kPendingLifetime = 60 * crl::time(1000);
constexpr auto kBotId = BareId(7530759671);

using Result = CalcmulaResult;

struct Cached {
	QString query;
	Result result;
	crl::time when = 0;
};

struct Pending {
	QString query;
	QString replacement;
	crl::time when = 0;
};

bool Resending = false;
Pending Next;

[[nodiscard]] QString Query(const QString &text) {
	return text.startsWith(u"= "_q) ? text.mid(2).trimmed() : QString();
}

[[nodiscard]] bool FromCalcmulaBot(not_null<HistoryItem*> item) {
	const auto from = item->from();
	if (from->id == peerFromUser(UserId(kBotId))) {
		return true;
	}
	const auto user = from->asUser();
	if (!user || !user->isBot()) {
		return false;
	}
	const auto name = user->username().toLower();
	return (name == u"calcmulabot"_q) || (name == u"calcapp"_q);
}

[[nodiscard]] std::optional<QString> MatrixSource(const QString &block) {
	static const auto line = QRegularExpression(
		uR"(^[[⎡⎢⎣] (.*) [\]⎤⎥⎦]$)"_q);
	static const auto cells = QRegularExpression(u" {2,}"_q);
	auto rows = std::vector<QStringList>();
	for (const auto &text : block.split('\n')) {
		const auto match = line.match(text);
		rows.push_back(match.hasMatch()
			? match.captured(1).trimmed().split(cells)
			: QStringList());
	}
	const auto cols = rows.front().size();
	if (!cols || ranges::any_of(rows, [&](const QStringList &row) {
		return (row.size() != cols);
	})) {
		return std::nullopt;
	}
	auto joined = QStringList();
	for (const auto &row : rows) {
		joined.push_back(row.join(u", "_q));
	}
	return (joined.size() == 1)
		? ('[' + joined.front() + u";]"_q)
		: ('[' + joined.join(u"; "_q) + ']');
}

struct Answer {
	QString exact;
	QString approximate;
};

[[nodiscard]] Answer ValueSource(
		const QString &text,
		const EntityInText &value) {
	const auto shown = text.mid(value.offset(), value.length());
	if (value.type() == EntityType::Pre) {
		return { MatrixSource(shown).value_or(shown) };
	}
	static const auto approximation = QRegularExpression(
		uR"( ≈ (-?(?:∞|[\d.,]+(?:e[+-]?\d+)?)[^\s"'`«»„“”‘’\]]*(?: [^\s"'`«»„“”‘’\]]+)?)$)"_q,
		QRegularExpression::UseUnicodePropertiesOption);
	const auto match = approximation.match(shown);
	return match.hasMatch()
		? Answer{ shown.left(match.capturedStart()), match.captured(1) }
		: Answer{ shown };
}

[[nodiscard]] Answer ReplyAnswer(const TextWithEntities &message) {
	const auto &text = message.text;
	auto quotes = std::vector<EntityInText>();
	auto values = std::vector<EntityInText>();
	for (const auto &entity : message.entities) {
		if (entity.type() == EntityType::Blockquote) {
			quotes.push_back(entity);
		}
	}
	const auto quoted = [&](const EntityInText &entity) {
		return ranges::any_of(quotes, [&](const EntityInText &quote) {
			return (entity.offset() >= quote.offset())
				&& (entity.offset() < quote.offset() + quote.length());
		});
	};
	for (const auto &entity : message.entities) {
		const auto type = entity.type();
		if ((type == EntityType::Bold || type == EntityType::Pre)
			&& !quoted(entity)) {
			values.push_back(entity);
		}
	}
	auto body = text;
	for (const auto &quote : quotes | ranges::views::reverse) {
		body.remove(quote.offset(), quote.length());
	}
	body = body.trimmed();
	if (!body.startsWith('=') || values.empty()) {
		return { body.startsWith(u"= "_q) ? body.mid(2) : body };
	}
	auto lines = std::vector<EntityInText>();
	for (const auto &value : values) {
		const auto before = text.left(value.offset());
		if (value.type() == EntityType::Bold
			&& before.endsWith(u"= "_q)
			&& (before.size() == 2 || before[before.size() - 3] == '\n')) {
			lines.push_back(value);
		}
	}
	if (lines.size() < 2) {
		return ValueSource(text, values.back());
	}
	auto exact = QStringList();
	auto approximate = QStringList();
	auto approximated = false;
	for (const auto &line : lines) {
		const auto source = ValueSource(text, line);
		exact.push_back(source.exact);
		approximated |= !source.approximate.isEmpty();
		approximate.push_back(source.approximate.isEmpty()
			? source.exact
			: source.approximate);
	}
	return {
		'[' + exact.join(u", "_q) + ']',
		approximated ? ('[' + approximate.join(u", "_q) + ']') : QString(),
	};
}

[[nodiscard]] QString Substitute(
		const QString &into,
		const QString &replacement) {
	if (!into.contains('#') && !into.contains('?')) {
		return (replacement + ' ' + into).trimmed();
	}
	static const auto placeholder = QRegularExpression(
		uR"((?<=^|[\s([{,;:=+\-*/%^<>!&|×÷−·])[#?](?=$|[\s)\]},;.[+\-*/%^<>=!&|×÷−·]))"_q,
		QRegularExpression::UseUnicodePropertiesOption);
	auto result = QString();
	auto from = 0;
	auto matches = placeholder.globalMatch(into);
	while (matches.hasNext()) {
		const auto match = matches.next();
		result.append(into.mid(from, match.capturedStart() - from));
		result.append(replacement);
		from = match.capturedEnd();
	}
	result.append(into.mid(from));
	return result;
}

[[nodiscard]] QNetworkAccessManager *Manager() {
	static const auto result = new QNetworkAccessManager(
		QCoreApplication::instance());
	return result;
}

[[nodiscard]] Result Parse(const QByteArray &data) {
	auto error = QJsonParseError();
	const auto document = QJsonDocument::fromJson(data, &error);
	if (error.error != QJsonParseError::NoError || !document.isObject()) {
		return {};
	}
	const auto object = document.object();
	if (!object.value(u"ok"_q).toBool()) {
		const auto text = object.value(u"error"_q).toString().trimmed();
		return { .error = text.isEmpty() ? u"unknown error"_q : text };
	}
	const auto result = object.value(u"result"_q).toObject();
	auto value = result.value(u"formatted"_q).toString().trimmed();
	if (value.isEmpty()) {
		value = result.value(
			u"doc"_q
		).toObject().value(u"summary"_q).toString().trimmed();
	}
	if (value.isEmpty()) {
		return { .error = u"empty result"_q };
	}
	auto parsed = Result{ .value = value };
	const auto warnings = object.value(u"warnings"_q).toArray();
	for (const auto &entry : warnings) {
		const auto warning = entry.toObject();
		const auto suggestion = warning.value(u"suggestion"_q).toObject();
		const auto expression = suggestion.value(
			u"expression"_q
		).toString().trimmed();
		if (!expression.isEmpty()) {
			parsed.suggestion = expression;
			parsed.suggestionValue = suggestion.value(
				u"display"_q
			).toString().trimmed();
			break;
		} else if (parsed.warning.isEmpty()) {
			parsed.warning = warning.value(u"message"_q).toString().trimmed();
		}
	}
	return parsed;
}

void Compute(
		not_null<Main::Session*> session,
		const QString &query,
		Fn<void(Result)> done) {
	if (OfflineForLaunch()) {
		crl::on_main(session.get(), [=] {
			done(Result{ .error = QString::fromLatin1(kOffError) });
		});
		return;
	}
	auto request = QNetworkRequest(QUrl::fromEncoded(
		QByteArray(kUrl) + QUrl::toPercentEncoding(query)));
	request.setAttribute(
		QNetworkRequest::RedirectPolicyAttribute,
		QNetworkRequest::NoLessSafeRedirectPolicy);
	request.setTransferTimeout(std::chrono::milliseconds(kTransferTimeout));
	const auto reply = Manager()->get(request);
	const auto tooLarge = std::make_shared<bool>(false);
	QObject::connect(reply, &QNetworkReply::downloadProgress, reply, [=](
			qint64 ready,
			qint64 total) {
		if (ready > kMaxSize || total > kMaxSize) {
			*tooLarge = true;
			reply->abort();
		}
	});
	const auto guarded = crl::guard(session.get(), std::move(done));
	QObject::connect(reply, &QNetworkReply::finished, reply, [=] {
		reply->deleteLater();
		auto result = *tooLarge
			? Result{ .error = u"response is too large"_q }
			: Parse(reply->readAll());
		if (result.value.isEmpty() && result.error.isEmpty()) {
			const auto error = reply->error();
			result.error = (error == QNetworkReply::OperationCanceledError
				|| error == QNetworkReply::TimeoutError)
				? u"request timed out"_q
				: (error != QNetworkReply::NoError)
				? reply->errorString()
				: u"malformed response"_q;
		}
		if (!result.error.isEmpty()) {
			LOG(("Tele Calcmula Error: %1").arg(result.error));
		}
		guarded(std::move(result));
	});
}

[[nodiscard]] TextWithTags Compose(
		const QString &query,
		const QString &value) {
	return {
		query + u"\n= "_q + value,
		TextUtilities::ConvertEntitiesToTextTags({
			EntityInText(EntityType::Blockquote, 0, int(query.size())),
		}),
	};
}

void ShowError(not_null<History*> history, const QString &error) {
	const auto session = &history->session();
	if (const auto window = session->tryResolveWindow(history->peer)) {
		ShowTeleToast(window, (error == QLatin1String(kOffError))
			? Lower(error)
			: Lower(u"calcmula: %1"_q).arg(Lower(error)));
	}
}

void Resend(FnMut<void()> callback) {
	Resending = true;
	callback();
	Resending = false;
}

[[nodiscard]] std::vector<Cached> &Cache() {
	static auto result = std::vector<Cached>();
	return result;
}

[[nodiscard]] Pending TakePending() {
	auto result = std::exchange(Next, Pending());
	return (crl::now() - result.when <= kPendingLifetime)
		? result
		: Pending();
}

[[nodiscard]] std::optional<QString> Replacement(
		const Pending &pending,
		const QString &query) {
	return (!query.isEmpty() && (pending.query == query))
		? std::make_optional(pending.replacement)
		: std::nullopt;
}

[[nodiscard]] Result CachedResult(const QString &query) {
	auto &cache = Cache();
	const auto now = crl::now();
	cache.erase(ranges::remove_if(cache, [&](const Cached &entry) {
		return (now - entry.when) > kCacheLifetime;
	}), end(cache));
	const auto i = ranges::find(cache, query, &Cached::query);
	return (i != end(cache)) ? i->result : Result();
}

void Remember(const QString &query, const Result &result) {
	auto &cache = Cache();
	cache.erase(ranges::remove(cache, query, &Cached::query), end(cache));
	cache.push_back({ .query = query, .result = result, .when = crl::now() });
	if (int(cache.size()) > kCacheSize) {
		cache.erase(begin(cache));
	}
}

void ComputeCached(
		not_null<Main::Session*> session,
		const QString &query,
		Fn<void(Result)> done) {
	const auto cached = CachedResult(query);
	if (!cached.value.isEmpty()) {
		crl::on_main(session.get(), [=] {
			done(cached);
		});
		return;
	}
	Compute(session, query, [=](Result result) {
		if (!result.value.isEmpty()) {
			Remember(query, result);
		}
		done(std::move(result));
	});
}

void ComputeBuilt(
		not_null<Main::Session*> session,
		const CalcmulaBuilt &built,
		Fn<void(QString, Result)> done) {
	if (built.invalid) {
		crl::on_main(session.get(), [=] {
			done(built.query, Result{
				.error = u"invalid syntax"_q,
			});
		});
		return;
	}
	ComputeCached(session, built.query, [=](Result result) {
		if (result.error.isEmpty()
			|| built.fallback.isEmpty()
			|| built.fallback == built.query) {
			done(built.query, std::move(result));
			return;
		}
		ComputeCached(session, built.fallback, [=](Result second) {
			if (second.error.isEmpty()) {
				done(built.fallback, std::move(second));
			} else {
				done(built.query, result);
			}
		});
	});
}

[[nodiscard]] CalcmulaBuilt Build(
		not_null<Main::Session*> session,
		const std::optional<QString> &replacement,
		const FullReplyTo &replyTo,
		const QString &typed) {
	return replacement
		? CalcmulaBuilt{ .query = *replacement }
		: CalcmulaBuild(session, replyTo, typed);
}

} // namespace

CalcmulaBuilt CalcmulaBuild(
		not_null<Main::Session*> session,
		const FullReplyTo &replyTo,
		const QString &typed) {
	auto result = CalcmulaBuilt{ .query = typed };
	if (typed.isEmpty()) {
		return result;
	} else if (!replyTo.quote.text.isEmpty()) {
		result.query = Substitute(typed, replyTo.quote.text);
		return result;
	}
	const auto item = replyTo.messageId
		? session->data().message(replyTo.messageId)
		: nullptr;
	if (!item || !FromCalcmulaBot(item)) {
		return result;
	}
	const auto original = item->originalText();
	if (original.text.isEmpty()) {
		return result;
	} else if (original.text.startsWith(QLatin1String("= error"))) {
		result.invalid = true;
		return result;
	}
	const auto answer = ReplyAnswer(original);
	result.query = Substitute(typed, answer.exact);
	if (!answer.approximate.isEmpty()) {
		result.fallback = Substitute(typed, answer.approximate);
	}
	return result;
}

void CalcmulaComputeBuilt(
		not_null<Main::Session*> session,
		const CalcmulaBuilt &built,
		Fn<void(QString query, CalcmulaResult result)> done) {
	ComputeBuilt(session, built, std::move(done));
}

bool CalcmulaMessage(const Api::MessageToSend &message) {
	const auto typed = Query(message.textWithTags.text);
	const auto replacement = Replacement(TakePending(), typed);
	if (Resending
		|| (replacement && replacement->isEmpty())
		|| !Calcmula()
		|| typed.isEmpty()
		|| message.action.options.suggest.exists
		|| message.action.replaceMediaOf) {
		return false;
	}
	const auto history = message.action.history;
	const auto session = &history->session();
	if (session->ephemeralMessages().wouldSend(message)) {
		return false;
	}
	const auto built = Build(
		session,
		replacement,
		message.action.replyTo,
		typed);
	const auto original = std::make_shared<Api::MessageToSend>(message);
	ComputeBuilt(session, built, [=](QString query, Result result) {
		auto copy = *original;
		if (!result.error.isEmpty()) {
			ShowError(history, result.error);
		} else {
			copy.textWithTags = Compose(query, result.value);
		}
		Resend([&] {
			session->api().sendMessage(std::move(copy));
		});
	});
	return true;
}

bool CalcmulaCaption(
		const Api::MessageToSend &message,
		Fn<void(Api::MessageToSend&&)> send) {
	const auto typed = Query(message.textWithTags.text);
	const auto replacement = Replacement(TakePending(), typed);
	if (Resending
		|| (replacement && replacement->isEmpty())
		|| !Calcmula()
		|| typed.isEmpty()
		|| message.action.replaceMediaOf) {
		return false;
	}
	const auto history = message.action.history;
	const auto session = &history->session();
	const auto built = Build(
		session,
		replacement,
		message.action.replyTo,
		typed);
	const auto original = std::make_shared<Api::MessageToSend>(message);
	ComputeBuilt(session, built, [=](QString query, Result result) {
		auto copy = *original;
		if (!result.error.isEmpty()) {
			ShowError(history, result.error);
		} else {
			copy.textWithTags = Compose(query, result.value);
		}
		Resend([&] {
			send(std::move(copy));
		});
	});
	return true;
}

bool CalcmulaFiles(
		Ui::PreparedList &list,
		SendMediaType type,
		const std::shared_ptr<SendingAlbum> &album,
		const Api::SendAction &action) {
	const auto pending = TakePending();
	if (Resending || !Calcmula() || action.replaceMediaOf) {
		return false;
	}
	const auto history = action.history;
	const auto session = &history->session();
	auto queries = std::vector<std::pair<int, CalcmulaBuilt>>();
	for (auto i = 0, count = int(list.files.size()); i != count; ++i) {
		const auto typed = Query(list.files[i].caption.text);
		const auto replacement = Replacement(pending, typed);
		if (!typed.isEmpty() && !(replacement && replacement->isEmpty())) {
			queries.emplace_back(
				i,
				Build(session, replacement, action.replyTo, typed));
		}
	}
	if (queries.empty()) {
		return false;
	}
	struct State {
		Ui::PreparedList list;
		int left = 0;
		QString error;
	};
	const auto state = std::make_shared<State>();
	state->list = std::move(list);
	state->left = int(queries.size());
	for (const auto &entry : queries) {
		const auto index = entry.first;
		ComputeBuilt(session, entry.second, [=](QString query, Result result) {
			if (!result.error.isEmpty()) {
				state->error = result.error;
			} else {
				state->list.files[index].caption = Compose(
					query,
					result.value);
			}
			if (--state->left) {
				return;
			} else if (!state->error.isEmpty()) {
				ShowError(history, state->error);
			}
			Resend([&] {
				session->api().sendFiles(
					std::move(state->list),
					type,
					album,
					action);
			});
		});
	}
	return true;
}

QString CalcmulaQuery(const QString &text) {
	return Query(text);
}

CalcmulaResult CalcmulaCached(const QString &query) {
	return CachedResult(query);
}

void CalcmulaCompute(
		not_null<Main::Session*> session,
		const QString &query,
		Fn<void(CalcmulaResult)> done) {
	ComputeCached(session, query, std::move(done));
}

void CalcmulaSendRaw(const QString &text, Fn<void()> send) {
	Next = Pending{ .query = Query(text), .when = crl::now() };
	Resend([&] {
		send();
	});
}

void CalcmulaSendSuggestion(
		const QString &text,
		const QString &expression,
		Fn<void()> send) {
	Next = Pending{
		.query = Query(text),
		.replacement = expression,
		.when = crl::now(),
	};
	send();
}

} // namespace Tele
