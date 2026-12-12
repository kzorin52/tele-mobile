#include "tele/tele_mtp_console_requests.h"

#include "apiwrap.h"
#include "base/unixtime.h"
#include "core/application.h"
#include "data/data_channel.h"
#include "data/data_chat.h"
#include "data/data_session.h"
#include "data/data_user.h"
#include "dialogs/dialogs_indexed_list.h"
#include "dialogs/dialogs_main_list.h"
#include "history/history.h"
#include "main/main_session.h"
#include "main/session/session_show.h"
#include "storage/details/storage_file_utilities.h"
#include "storage/serialize_common.h"
#include "storage/storage_account.h"
#include "tele/tele_local_password.h"
#include "tele/tele_lowercase.h"
#include "tele/tele_mtp_dump.h"
#include "tele/tele_raw_request.h"
#include "tele/tele_view_tl.h"
#include "window/window_controller.h"

#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QJsonDocument>
#include <QtCore/QRegularExpression>

namespace Tele {
namespace {

using namespace Storage::details;
using Value = TlRuntime::Value;

constexpr auto kMagic = quint32(0x7E1EC015);
constexpr auto kVersion = qint32(1);
constexpr auto kMaxHistory = 50;
constexpr auto kMaxResults = 8;
constexpr auto kChannelShift = int64(1000000000000);
constexpr auto kMaxPeers = 40;

using Action = LocalPasswordAction;

struct Danger {
	const char *method = nullptr;
	std::optional<Action> action;
};

const auto kDangerous = std::array<Danger, 34>{ {
	{ "account.deleteAccount" },
	{ "account.resetAuthorization" },
	{ "auth.resetAuthorizations" },
	{ "auth.logOut" },
	{ "account.updatePasswordSettings" },
	{ "channels.deleteChannel" },
	{ "channels.deleteHistory" },
	{ "messages.deleteHistory" },
	{ "messages.deleteChat" },
	{ "messages.deleteMessages" },
	{ "channels.deleteMessages" },
	{ "messages.editChatCreator" },
	{ "channels.deleteParticipantHistory" },
	{ "messages.deleteSavedHistory" },
	{ "messages.deleteScheduledMessages" },
	{ "photos.deletePhotos" },
	{ "stories.deleteStories" },
	{ "stickers.deleteStickerSet" },
	{ "contacts.deleteContacts" },
	{ "contacts.deleteByPhones" },
	{ "channels.leaveChannel" },
	{ "messages.deleteChatUser" },
	{ "account.setAccountTTL" },
	{ "payments.sendStarsForm", Action::BotPayments },
	{ "payments.sendPaymentForm", Action::BuyGifts },
	{ "payments.transferStarGift", Action::TransferGifts },
	{ "payments.convertStarGift", Action::ConvertGifts },
	{ "payments.upgradeStarGift", Action::UpgradeGifts },
	{ "payments.updateStarGiftPrice", Action::SellGifts },
	{ "payments.resolveStarGiftOffer", Action::SellGifts },
	{ "payments.sendStarGiftOffer", Action::BuyGifts },
	{ "payments.craftStarGift", Action::UpgradeGifts },
	{ "messages.sendPaidReaction", Action::PaidReactions },
	{ "payments.fulfillStarsSubscription", Action::Subscriptions },
} };

const auto kPatternDanger = Danger();

const auto kInvoiceActions = std::array<std::pair<const char*, Action>, 11>{ {
	{ "inputInvoiceMessage", Action::PaidMedia },
	{ "inputInvoiceSlug", Action::BotPayments },
	{ "inputInvoiceChatInviteSubscription", Action::Subscriptions },
	{ "inputInvoiceStarGift", Action::SendGifts },
	{ "inputInvoicePremiumGiftStars", Action::SendGifts },
	{ "inputInvoiceStarGiftUpgrade", Action::UpgradeGifts },
	{ "inputInvoiceStarGiftPrepaidUpgrade", Action::UpgradeGifts },
	{ "inputInvoiceStarGiftDropOriginalDetails", Action::UpgradeGifts },
	{ "inputInvoiceStarGiftTransfer", Action::TransferGifts },
	{ "inputInvoiceStarGiftResale", Action::BuyGifts },
	{ "inputInvoiceStarGiftAuctionBid", Action::BuyGifts },
} };

[[nodiscard]] const TlRuntime::Schema &ConsoleSchema() {
	return TlRuntime::BundledSchema();
}

[[nodiscard]] bool MatchesDangerPattern(std::string_view method) {
	const auto dot = method.find('.');
	const auto name = (dot == std::string_view::npos)
		? method
		: method.substr(dot + 1);
	return (method.find(".delete") != std::string_view::npos)
		|| (method.find("leave") != std::string_view::npos)
		|| (method.ends_with("TTL") && !name.starts_with("get"));
}

[[nodiscard]] const Danger *FindDanger(std::string_view method) {
	for (const auto &danger : kDangerous) {
		if (method == danger.method) {
			return &danger;
		}
	}
	return MatchesDangerPattern(method) ? &kPatternDanger : nullptr;
}

void CollectMethods(
		const Value &value,
		std::vector<const Value*> &result) {
	if (value.type == Value::Type::Object
		&& ConsoleSchema().method(value.text)) {
		result.push_back(&value);
	}
	for (const auto &[name, field] : value.fields) {
		CollectMethods(field, result);
	}
	for (const auto &item : value.items) {
		CollectMethods(item, result);
	}
}

[[nodiscard]] std::optional<Action> PasswordAction(const Value &method) {
	const auto danger = FindDanger(method.text);
	if (!danger || !danger->action) {
		return std::nullopt;
	}
	for (const auto &[name, field] : method.fields) {
		if (name != "invoice" || field.type != Value::Type::Object) {
			continue;
		}
		for (const auto &[invoice, action] : kInvoiceActions) {
			if (field.text == invoice) {
				return action;
			}
		}
	}
	return danger->action;
}

[[nodiscard]] std::optional<Value> ValueFromJson(const QJsonValue &json) {
	if (!json.isObject()) {
		return std::nullopt;
	}
	const auto object = json.toObject();
	auto result = Value();
	const auto text = [&](const QString &key) {
		return object.value(key).toString().toStdString();
	};
	if (object.contains(u"o"_q)) {
		result.type = Value::Type::Object;
		result.text = text(u"o"_q);
		for (const auto &entry : object.value(u"f"_q).toArray()) {
			const auto pair = entry.toArray();
			auto field = (pair.size() == 2)
				? ValueFromJson(pair[1])
				: std::nullopt;
			if (!field) {
				return std::nullopt;
			}
			result.fields.emplace_back(
				pair[0].toString().toStdString(),
				std::move(*field));
		}
	} else if (object.contains(u"v"_q)) {
		result.type = Value::Type::Vector;
		for (const auto &entry : object.value(u"v"_q).toArray()) {
			auto item = ValueFromJson(entry);
			if (!item) {
				return std::nullopt;
			}
			result.items.push_back(std::move(*item));
		}
	} else if (object.contains(u"n"_q)) {
		result.type = Value::Type::Number;
		result.text = text(u"n"_q);
	} else if (object.contains(u"s"_q)) {
		result.type = Value::Type::String;
		result.text = text(u"s"_q);
	} else if (object.contains(u"w"_q)) {
		result.type = Value::Type::Word;
		result.text = text(u"w"_q);
	} else if (object.contains(u"b"_q)) {
		result.type = Value::Type::Bool;
		result.flag = object.value(u"b"_q).toBool();
	} else {
		return std::nullopt;
	}
	return result;
}

struct Target {
	QString username;
	BareId channel = 0;
};

[[nodiscard]] bool ValidUsername(const QString &username) {
	static const auto regexp = QRegularExpression(
		u"^[A-Za-z0-9_]{1,64}$"_q);
	return regexp.match(username).hasMatch();
}

[[nodiscard]] std::optional<Target> ParseTarget(QString text) {
	if (text.startsWith('@')) {
		const auto username = text.mid(1);
		return ValidUsername(username)
			? std::make_optional(Target{ .username = username })
			: std::nullopt;
	}
	const auto lower = text.toLower();
	if (lower.startsWith(u"tg://resolve?"_q)) {
		for (const auto &part : text.mid(13).split('&')) {
			if (part.startsWith(u"domain="_q, Qt::CaseInsensitive)) {
				const auto username = part.mid(7);
				return ValidUsername(username)
					? std::make_optional(Target{ .username = username })
					: std::nullopt;
			}
		}
		return std::nullopt;
	}
	auto path = text;
	for (const auto &scheme : { u"https://"_q, u"http://"_q }) {
		if (lower.startsWith(scheme)) {
			path = text.mid(scheme.size());
			break;
		}
	}
	auto found = false;
	for (const auto &host : {
			u"t.me/"_q,
			u"www.t.me/"_q,
			u"telegram.me/"_q,
			u"telegram.dog/"_q }) {
		if (path.startsWith(host, Qt::CaseInsensitive)) {
			path = path.mid(host.size());
			found = true;
			break;
		}
	}
	if (!found) {
		static const auto plain = QRegularExpression(
			u"^[A-Za-z][A-Za-z0-9_]{2,63}$"_q);
		return plain.match(text).hasMatch()
			? std::make_optional(Target{ .username = text })
			: std::nullopt;
	}
	path = path.section('?', 0, 0).section('#', 0, 0);
	const auto parts = path.split('/', Qt::SkipEmptyParts);
	if (parts.isEmpty()) {
		return std::nullopt;
	} else if (parts[0] == u"c"_q && parts.size() > 1) {
		auto ok = false;
		const auto channel = parts[1].toULongLong(&ok);
		return (ok && channel)
			? std::make_optional(Target{ .channel = BareId(channel) })
			: std::nullopt;
	}
	const auto username = (parts[0] == u"s"_q && parts.size() > 1)
		? parts[1]
		: parts[0];
	return ValidUsername(username)
		? std::make_optional(Target{ .username = username })
		: std::nullopt;
}

[[nodiscard]] PeerData *FindPeer(not_null<Main::Session*> session, int64 id) {
	auto &data = session->data();
	if (id < 0) {
		return (id <= -kChannelShift)
			? data.peerLoaded(peerFromChannel(
				ChannelId(BareId(-id - kChannelShift))))
			: data.peerLoaded(peerFromChat(ChatId(BareId(-id))));
	}
	const auto bare = BareId(id);
	for (const auto peerId : {
			peerFromUser(UserId(bare)),
			peerFromChannel(ChannelId(bare)),
			peerFromChat(ChatId(bare)) }) {
		if (const auto peer = data.peerLoaded(peerId)) {
			return peer;
		}
	}
	return nullptr;
}

[[nodiscard]] int64 BotApiId(not_null<PeerData*> peer) {
	if (const auto user = peer->asUser()) {
		return int64(peerToUser(user->id).bare);
	} else if (const auto chat = peer->asChat()) {
		return -int64(peerToChat(chat->id).bare);
	}
	return -kChannelShift - int64(peerToChannel(peer->id).bare);
}

[[nodiscard]] QString DescribeInput(const MTPInputPeer &input) {
	return input.match([](const MTPDinputPeerUser &data) {
		return u"inputPeerUser(user_id:%1, access_hash:%2)"_q
			.arg(int64(data.vuser_id().v))
			.arg(int64(data.vaccess_hash().v));
	}, [](const MTPDinputPeerChat &data) {
		return u"inputPeerChat(chat_id:%1)"_q.arg(int64(data.vchat_id().v));
	}, [](const MTPDinputPeerChannel &data) {
		return u"inputPeerChannel(channel_id:%1, access_hash:%2)"_q
			.arg(int64(data.vchannel_id().v))
			.arg(int64(data.vaccess_hash().v));
	}, [](const MTPDinputPeerSelf &) {
		return u"inputPeerSelf"_q;
	}, [](const auto &) {
		return QString();
	});
}

[[nodiscard]] QString DescribeInput(const MTPInputUser &input) {
	return input.match([](const MTPDinputUser &data) {
		return u"inputUser(user_id:%1, access_hash:%2)"_q
			.arg(int64(data.vuser_id().v))
			.arg(int64(data.vaccess_hash().v));
	}, [](const MTPDinputUserSelf &) {
		return u"inputUserSelf"_q;
	}, [](const auto &) {
		return QString();
	});
}

[[nodiscard]] QString DescribeInput(const MTPInputChannel &input) {
	return input.match([](const MTPDinputChannel &data) {
		return u"inputChannel(channel_id:%1, access_hash:%2)"_q
			.arg(int64(data.vchannel_id().v))
			.arg(int64(data.vaccess_hash().v));
	}, [](const auto &) {
		return QString();
	});
}

[[nodiscard]] std::string ToStd(const QByteArray &bytes) {
	return std::string(bytes.constData(), bytes.size());
}

[[nodiscard]] QString FromStd(std::string_view text) {
	return QString::fromUtf8(text.data(), text.size());
}

void ActivateWindowOf(const std::shared_ptr<Main::SessionShow> &show) {
	if (const auto window = Core::App().findWindow(show->toastParent())) {
		window->activate();
	}
}

} // namespace

bool IsDangerousMethod(std::string_view method) {
	return FindDanger(method) != nullptr;
}

MtpConsoleRequests::MtpConsoleRequests(
	std::shared_ptr<Main::SessionShow> show,
	Callbacks callbacks)
: _show(std::move(show))
, _session(&_show->session())
, _callbacks(std::move(callbacks))
, _api(&_session->mtp()) {
	readHistory();
}

QByteArray MtpConsoleRequests::SchemaJson() {
	static const auto result = QByteArray::fromStdString(
		ConsoleSchema().json(
			int(MTP::details::kCurrentLayer),
			[](std::string_view method) {
				return FindDanger(method) != nullptr;
			}));
	return result;
}

void MtpConsoleRequests::send(
		int id,
		const QJsonValue &request,
		const QString &text,
		bool confirmed) {
	if (_current.id) {
		cancel(_current.id);
	}
	auto value = ValueFromJson(request);
	if (!value || value->type != Value::Type::Object) {
		finishLocal(id, Lower(u"The request is malformed."_q));
		return;
	}
	_tried.clear();
	const auto method = FromStd(value->text);
	_current = Current{
		.id = id,
		.value = std::move(*value),
		.text = text,
		.method = method,
	};
	const auto checked = serialize();
	if (!checked.error.empty()) {
		finishLocal(id, FromStd(checked.error));
		return;
	}
	auto methods = std::vector<const Value*>();
	CollectMethods(_current.value, methods);
	if (!confirmed) {
		auto destructive = QStringList();
		auto paid = QStringList();
		for (const auto method : methods) {
			if (const auto danger = FindDanger(method->text)) {
				(danger->action ? paid : destructive).push_back(
					FromStd(method->text));
			}
		}
		destructive.removeDuplicates();
		paid.removeDuplicates();
		if (!destructive.isEmpty() || !paid.isEmpty()) {
			auto parts = QStringList();
			if (!destructive.isEmpty()) {
				parts.push_back(Lower(u"%1 can't be undone."_q).arg(
					destructive.join(u", "_q)));
			}
			if (!paid.isEmpty()) {
				parts.push_back(Lower(
					u"%1 can spend Stars or give away gifts."_q).arg(
						paid.join(u", "_q)));
			}
			parts.push_back(Lower(u"Send it anyway?"_q));
			_callbacks.confirm(id, parts.join(' '));
			return;
		}
	}
	for (const auto method : methods) {
		const auto action = PasswordAction(*method);
		if (!action || !LocalPasswordNeeded(*action)) {
			continue;
		}
		if (!_show->valid()) {
			finishLocal(id, Lower(u"Open the main window to enter "
				"the local password."_q));
			return;
		}
		_callbacks.status(id, Lower(u"Waiting for the local password"_q));
		ActivateWindowOf(_show);
		RequireLocalPassword(_show, *action, crl::guard(this, [=] {
			if (_current.id == id) {
				prepare(id);
			}
		}), crl::guard(this, [=] {
			if (_current.id == id) {
				finishLocal(id, Lower(u"Cancelled."_q));
			}
		}));
		return;
	}
	prepare(id);
}

void MtpConsoleRequests::cancel(int id) {
	if (_current.id != id) {
		return;
	}
	if (_current.requestId) {
		_api.request(_current.requestId).cancel();
	}
	_current = Current();
}

TlRuntime::Request MtpConsoleRequests::serialize() const {
	return TlRuntime::Serialize(
		ConsoleSchema(),
		_current.value,
		[=](const Value &value, std::string_view type) {
			return resolve(value, type);
		});
}

TlRuntime::Resolution MtpConsoleRequests::resolve(
		const Value &value,
		std::string_view type) const {
	const auto fail = [](QString error) {
		return TlRuntime::Resolution{ .error = error.toStdString() };
	};
	const auto wrapper = (type == "InputNotifyPeer")
		? "inputNotifyPeer"
		: (type == "InputDialogPeer")
		? "inputDialogPeer"
		: nullptr;
	if (wrapper) {
		auto result = resolve(value, "InputPeer");
		if (!result.bytes.empty()) {
			const auto id = ConsoleSchema().constructor(wrapper)->id;
			auto prefix = std::string(4, '\0');
			for (auto i = 0; i != 4; ++i) {
				prefix[i] = char((id >> (8 * i)) & 0xFF);
			}
			result.bytes = prefix + result.bytes;
		}
		return result;
	}
	const auto name = FromStd(type);
	const auto user = (type == "InputUser");
	const auto channel = (type == "InputChannel");
	if (!user && !channel && type != "InputPeer") {
		return fail(Lower(u"expected %1"_q).arg(name));
	}
	const auto text = FromStd(value.text).trimmed();
	const auto input = [&](not_null<PeerData*> peer) {
		if (user) {
			const auto found = peer->asUser();
			if (!found) {
				return fail(Lower(u"%1 isn't a user"_q).arg(text));
			}
			const auto result = found->inputUser();
			noteResolved(text, DescribeInput(result));
			return TlRuntime::Resolution{ .bytes = ToStd(
				SerializeTl(result)) };
		} else if (channel) {
			const auto found = peer->asChannel();
			if (!found) {
				return fail(Lower(u"%1 isn't a channel"_q).arg(text));
			}
			const auto result = found->inputChannel();
			noteResolved(text, DescribeInput(result));
			return TlRuntime::Resolution{ .bytes = ToStd(
				SerializeTl(result)) };
		}
		const auto result = peer->input();
		noteResolved(text, DescribeInput(result));
		return TlRuntime::Resolution{ .bytes = ToStd(SerializeTl(result)) };
	};
	const auto lower = text.toLower();
	if (lower == u"me"_q || lower == u"@me"_q || lower == u"self"_q) {
		if (user) {
			return { .bytes = ToStd(
				SerializeTl(MTPInputUser(MTP_inputUserSelf()))) };
		} else if (!channel) {
			return { .bytes = ToStd(
				SerializeTl(MTPInputPeer(MTP_inputPeerSelf()))) };
		}
		return input(_session->user());
	}
	auto numeric = false;
	const auto id = text.toLongLong(&numeric);
	if (numeric) {
		const auto peer = FindPeer(_session, id);
		return peer
			? input(peer)
			: fail(Lower(u"Peer %1 isn't loaded"_q).arg(text));
	}
	const auto target = ParseTarget(text);
	if (!target) {
		return fail(Lower(u"Can't use %1 as %2"_q).arg(text, name));
	} else if (target->channel) {
		const auto peer = _session->data().peerLoaded(
			peerFromChannel(ChannelId(target->channel)));
		return peer
			? input(peer)
			: fail(Lower(u"Channel %1 isn't loaded"_q).arg(
				QString::number(target->channel)));
	} else if (const auto peer = _session->data().peerByUsername(
			target->username)) {
		return input(peer);
	} else if (_tried.contains(target->username.toLower())) {
		return fail(Lower(u"Couldn't find @%1"_q).arg(target->username));
	}
	return { .pending = true };
}

void MtpConsoleRequests::noteResolved(
		const QString &text,
		QString input) const {
	if (input.isEmpty()) {
		return;
	}
	const auto i = ranges::find(
		_resolved,
		text,
		&std::pair<QString, QString>::first);
	if (i == end(_resolved)) {
		_resolved.emplace_back(text, std::move(input));
	}
}

void MtpConsoleRequests::prepare(int id) {
	_resolved.clear();
	auto request = serialize();
	if (!request.error.empty()) {
		finishLocal(id, FromStd(request.error));
		return;
	} else if (request.pending.empty()) {
		sendRaw(
			id,
			QByteArray::fromStdString(request.bytes),
			FromStd(request.type));
		return;
	}
	auto usernames = QStringList();
	for (const auto &text : request.pending) {
		const auto target = ParseTarget(FromStd(text).trimmed());
		if (target && !target->username.isEmpty()) {
			usernames.push_back(target->username);
		}
	}
	usernames.removeDuplicates();
	if (usernames.isEmpty()) {
		finishLocal(id, Lower(u"Couldn't resolve the peers."_q));
		return;
	}
	_callbacks.status(
		id,
		Lower(u"Resolving %1"_q).arg(u"@"_q + usernames.join(u", @"_q)));
	resolveUsernames(id, usernames);
}

void MtpConsoleRequests::resolveUsernames(
		int id,
		const QStringList &usernames) {
	const auto left = std::make_shared<int>(usernames.size());
	const auto finish = [=] {
		if (!--*left && _current.id == id) {
			prepare(id);
		}
	};
	for (const auto &username : usernames) {
		_tried.emplace(username.toLower());
		_api.request(MTPcontacts_ResolveUsername(
			MTP_flags(0),
			MTP_string(username),
			MTPstring()
		)).done([=](const MTPcontacts_ResolvedPeer &result) {
			const auto &data = result.data();
			_session->data().processUsers(data.vusers());
			_session->data().processChats(data.vchats());
			finish();
		}).fail(finish).send();
	}
}

void MtpConsoleRequests::sendRaw(int id, QByteArray bytes, QString type) {
	auto resolved = QStringList();
	for (const auto &[text, input] : _resolved) {
		resolved.push_back(text + u" \u2192 "_q + input);
	}
	_current.resolved = resolved;
	_callbacks.status(id, resolved.isEmpty()
		? Lower(u"Sending"_q)
		: Lower(u"Sending, %1"_q).arg(resolved.join(u", "_q)));
	_current.started = crl::now();
	_current.requestId = _api.request(
		RawRequest(std::move(bytes))
	).done([=](const RawResult &result) {
		received(id, result.bytes, type);
	}).fail([=](const MTP::Error &error) {
		failed(id, error);
	}).send();
}

void MtpConsoleRequests::received(
		int id,
		const QByteArray &bytes,
		const QString &type) {
	if (_current.id != id) {
		return;
	}
	const auto elapsed = int(crl::now() - _current.started);
	const auto parsed = TlRuntime::Parse(
		ConsoleSchema(),
		std::string_view(bytes.constData(), bytes.size()),
		type.toStdString());
	auto json = std::string("{\"type\":");
	MtpDump::AppendJsonString(json, type.toStdString());
	json += ",\"size\":" + std::to_string(bytes.size()) + ",\"error\":";
	MtpDump::AppendJsonString(json, parsed.error);
	json += ",\"tree\":" + (parsed.json.empty()
		? std::string("{\"err\":\"empty\"}")
		: parsed.json) + '}';
	_results.push_back({
		.id = id,
		.bytes = bytes,
		.json = QByteArray::fromStdString(json),
	});
	if (_results.size() > kMaxResults) {
		_results.erase(begin(_results));
	}
	const auto applied = applyUpdates(bytes);
	const auto method = _current.method;
	const auto resolved = _current.resolved;
	remember(u"ok"_q, true, elapsed);
	_current = Current();
	_callbacks.done(QJsonObject{
		{ u"id"_q, id },
		{ u"ok"_q, true },
		{ u"method"_q, method },
		{ u"type"_q, type },
		{ u"elapsed"_q, elapsed },
		{ u"size"_q, int(bytes.size()) },
		{ u"applied"_q, applied },
		{ u"resolved"_q, QJsonArray::fromStringList(resolved) },
	});
}

void MtpConsoleRequests::failed(int id, const MTP::Error &error) {
	if (_current.id != id) {
		return;
	}
	const auto elapsed = int(crl::now() - _current.started);
	const auto resolved = _current.resolved;
	remember(
		QString::number(error.code()) + ' ' + error.type(),
		false,
		elapsed);
	_current = Current();
	_callbacks.done(QJsonObject{
		{ u"id"_q, id },
		{ u"ok"_q, false },
		{ u"code"_q, error.code() },
		{ u"type"_q, error.type() },
		{ u"error"_q, error.description() },
		{ u"elapsed"_q, elapsed },
		{ u"resolved"_q, QJsonArray::fromStringList(resolved) },
	});
}

void MtpConsoleRequests::finishLocal(int id, const QString &error) {
	if (_current.id == id) {
		_current = Current();
	}
	_callbacks.done(QJsonObject{
		{ u"id"_q, id },
		{ u"ok"_q, false },
		{ u"error"_q, error },
	});
}

bool MtpConsoleRequests::applyUpdates(const QByteArray &bytes) const {
	return ApplyRawUpdates(_session, bytes);
}

void MtpConsoleRequests::remember(QString status, bool ok, int elapsed) {
	const auto text = _current.text;
	_history.erase(ranges::remove(_history, text, &Entry::text), end(_history));
	_history.insert(begin(_history), Entry{
		.text = text,
		.method = _current.method,
		.status = std::move(status),
		.date = base::unixtime::now(),
		.elapsed = elapsed,
		.ok = ok,
	});
	if (_history.size() > kMaxHistory) {
		_history.resize(kMaxHistory);
	}
	writeHistory();
	_callbacks.historyChanged();
}

void MtpConsoleRequests::forget(int index) {
	if (index < 0) {
		_history.clear();
	} else if (index < int(_history.size())) {
		_history.erase(begin(_history) + index);
	} else {
		return;
	}
	writeHistory();
	_callbacks.historyChanged();
}

QByteArray MtpConsoleRequests::result(int id) const {
	const auto i = ranges::find(_results, id, &Result::id);
	return (i != end(_results)) ? i->json : QByteArray();
}

QByteArray MtpConsoleRequests::resultPart(int id, int from, int till) const {
	const auto i = ranges::find(_results, id, &Result::id);
	if (i == end(_results)
		|| from < 0
		|| till <= from
		|| till > i->bytes.size()) {
		return QByteArray();
	}
	return i->bytes.mid(from, till - from);
}

QJsonArray MtpConsoleRequests::history() const {
	auto result = QJsonArray();
	for (const auto &entry : _history) {
		result.push_back(QJsonObject{
			{ u"t"_q, entry.text },
			{ u"m"_q, entry.method },
			{ u"d"_q, double(entry.date) },
			{ u"e"_q, entry.elapsed },
			{ u"s"_q, entry.status },
			{ u"ok"_q, entry.ok },
		});
	}
	return result;
}

QByteArray MtpConsoleRequests::peers() const {
	auto result = QJsonArray();
	const auto add = [&](not_null<PeerData*> peer) {
		const auto username = peer->username();
		result.push_back(QJsonObject{
			{ u"u"_q, username },
			{ u"id"_q, QString::number(BotApiId(peer)) },
			{ u"n"_q, peer->name() },
			{ u"k"_q, peer->isUser()
				? u"user"_q
				: peer->isChat()
				? u"chat"_q
				: peer->isMegagroup()
				? u"group"_q
				: u"channel"_q },
		});
	};
	for (const auto &row : *_session->data().chatsList()->indexed()) {
		const auto history = row->history();
		if (!history || history->peer->isSelf()) {
			continue;
		}
		add(history->peer);
		if (result.size() >= kMaxPeers) {
			break;
		}
	}
	return QJsonDocument(result).toJson(QJsonDocument::Compact);
}

QString MtpConsoleRequests::folder() const {
	const auto support = _session->local().supportModePath();
	return QFileInfo(support).absolutePath() + '/';
}

void MtpConsoleRequests::readHistory() {
	auto file = FileReadDescriptor();
	const auto key = _session->local().peekLegacyLocalKey();
	if (!key
		|| !ReadEncryptedFile(file, u"tele_mtpconsole"_q, folder(), key)) {
		return;
	}
	auto magic = quint32();
	auto version = qint32();
	auto owner = quint64();
	auto count = quint32();
	file.stream >> magic >> version >> owner >> count;
	if (file.stream.status() != QDataStream::Ok
		|| magic != kMagic
		|| version != kVersion
		|| owner != _session->uniqueId()
		|| count > kMaxHistory) {
		return;
	}
	auto list = std::vector<Entry>();
	list.reserve(count);
	for (auto i = quint32(); i != count; ++i) {
		auto entry = Entry();
		auto date = qint32();
		auto elapsed = qint32();
		auto ok = qint32();
		file.stream
			>> entry.text
			>> entry.method
			>> entry.status
			>> date
			>> elapsed
			>> ok;
		if (file.stream.status() != QDataStream::Ok) {
			return;
		}
		entry.date = TimeId(date);
		entry.elapsed = int(elapsed);
		entry.ok = (ok != 0);
		list.push_back(std::move(entry));
	}
	_history = std::move(list);
}

void MtpConsoleRequests::writeHistory() const {
	const auto key = _session->local().peekLegacyLocalKey();
	if (!key) {
		return;
	}
	auto size = sizeof(quint32) * 3 + sizeof(quint64);
	for (const auto &entry : _history) {
		size += Serialize::stringSize(entry.text)
			+ Serialize::stringSize(entry.method)
			+ Serialize::stringSize(entry.status)
			+ sizeof(qint32) * 3;
	}
	auto data = EncryptedDescriptor(size);
	data.stream
		<< kMagic
		<< kVersion
		<< quint64(_session->uniqueId())
		<< quint32(_history.size());
	for (const auto &entry : _history) {
		data.stream
			<< entry.text
			<< entry.method
			<< entry.status
			<< qint32(entry.date)
			<< qint32(entry.elapsed)
			<< qint32(entry.ok ? 1 : 0);
	}
	auto file = FileWriteDescriptor(u"tele_mtpconsole"_q, folder());
	file.writeEncrypted(data, key);
}

} // namespace Tele
