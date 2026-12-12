#pragma once

#include "base/weak_ptr.h"
#include "mtproto/sender.h"
#include "tele/tele_tl_runtime.h"

#include <QtCore/QJsonArray>
#include <QtCore/QJsonObject>

namespace Main {
class Session;
class SessionShow;
} // namespace Main

namespace Tele {

[[nodiscard]] bool IsDangerousMethod(std::string_view method);

class MtpConsoleRequests final : public base::has_weak_ptr {
public:
	struct Callbacks {
		Fn<void(int, QString)> status;
		Fn<void(int, QString)> confirm;
		Fn<void(QJsonObject)> done;
		Fn<void()> historyChanged;
	};

	MtpConsoleRequests(
		std::shared_ptr<Main::SessionShow> show,
		Callbacks callbacks);

	void send(
		int id,
		const QJsonValue &request,
		const QString &text,
		bool confirmed);
	void cancel(int id);
	void forget(int index);

	[[nodiscard]] QByteArray result(int id) const;
	[[nodiscard]] QByteArray resultPart(int id, int from, int till) const;
	[[nodiscard]] QJsonArray history() const;
	[[nodiscard]] QByteArray peers() const;

	[[nodiscard]] static QByteArray SchemaJson();

private:
	struct Current {
		int id = 0;
		TlRuntime::Value value;
		QString text;
		QString method;
		mtpRequestId requestId = 0;
		crl::time started = 0;
		QStringList resolved;
	};
	struct Result {
		int id = 0;
		QByteArray bytes;
		QByteArray json;
	};
	struct Entry {
		QString text;
		QString method;
		QString status;
		TimeId date = 0;
		int elapsed = 0;
		bool ok = false;
	};

	[[nodiscard]] TlRuntime::Request serialize() const;
	[[nodiscard]] TlRuntime::Resolution resolve(
		const TlRuntime::Value &value,
		std::string_view type) const;
	void prepare(int id);
	void resolveUsernames(int id, const QStringList &usernames);
	void sendRaw(int id, QByteArray bytes, QString type);
	void noteResolved(const QString &text, QString input) const;
	void received(int id, const QByteArray &bytes, const QString &type);
	void failed(int id, const MTP::Error &error);
	void finishLocal(int id, const QString &error);
	[[nodiscard]] bool applyUpdates(const QByteArray &bytes) const;
	void remember(QString status, bool ok, int elapsed);

	[[nodiscard]] QString folder() const;
	void readHistory();
	void writeHistory() const;

	const std::shared_ptr<Main::SessionShow> _show;
	const not_null<Main::Session*> _session;
	const Callbacks _callbacks;
	MTP::Sender _api;
	Current _current;
	std::vector<Result> _results;
	std::vector<Entry> _history;
	base::flat_set<QString> _tried;
	mutable std::vector<std::pair<QString, QString>> _resolved;

};

} // namespace Tele
