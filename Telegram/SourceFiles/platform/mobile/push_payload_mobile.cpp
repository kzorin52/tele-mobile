/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "platform/mobile/push_payload_mobile.h"

#include <QtCore/QJsonArray>
#include <QtCore/QJsonObject>

namespace Platform {
namespace {

class Fields final {
public:
	explicit Fields(const QJsonObject &data)
	: _data(data.contains(u"data"_q)
		? data.value(u"data"_q).toObject()
		: data)
	, _custom(_data.value(u"custom"_q).toObject()) {
	}

	[[nodiscard]] QJsonValue value(const QString &key) const {
		const auto result = _data.value(key);
		return result.isUndefined() ? _custom.value(key) : result;
	}

	[[nodiscard]] QString string(const QString &key) const {
		return value(key).toVariant().toString();
	}

	[[nodiscard]] int64 number(const QString &key) const {
		return value(key).toVariant().toLongLong();
	}

private:
	const QJsonObject _data;
	const QJsonObject _custom;

};

[[nodiscard]] PeerId ParsePeer(const Fields &fields) {
	if (const auto id = fields.number(u"channel_id"_q)) {
		return peerFromChannel(ChannelId(id));
	} else if (const auto id = fields.number(u"chat_id"_q)) {
		return peerFromChat(ChatId(id));
	} else if (const auto id = fields.number(u"from_id"_q)) {
		return peerFromUser(UserId(id));
	}
	return PeerId();
}

} // namespace

PushPayload ParsePushPayload(const QJsonObject &data) {
	const auto fields = Fields(data);
	const auto dashed = fields.string(u"loc-key"_q);
	const auto topic = fields.number(u"topic_id"_q);
	const auto args = fields.value(u"loc_args"_q).toArray();
	const auto alert = data.value(u"aps"_q).toObject(
	).value(u"alert"_q).toObject();
	auto result = PushPayload{
		.type = dashed.isEmpty() ? fields.string(u"loc_key"_q) : dashed,
		.id = {
			.contextId = {
				.sessionId = uint64(fields.number(u"user_id"_q)),
				.peerId = ParsePeer(fields),
				.topicRootId = topic
					? topic
					: fields.number(u"top_msg_id"_q),
				.monoforumPeerId = DeserializePeerId(
					fields.string(u"monoforum_id"_q).toULongLong()),
			},
			.msgId = fields.number(u"msg_id"_q),
		},
		.readTill = fields.number(u"max_id"_q),
		.call = {
			.id = uint64(fields.number(u"call_id"_q)),
			.name = args.isEmpty()
				? alert.value(u"title"_q).toString()
				: args.first().toString(),
			.updates = QByteArray::fromBase64(
				fields.string(u"updates"_q).toLatin1(),
				QByteArray::Base64UrlEncoding),
		},
	};
	result.call.video = result.type.contains(u"VIDEO"_q);
	const auto list = fields.string(u"messages"_q);
	for (const auto &id : QStringView(list).split(',', Qt::SkipEmptyParts)) {
		result.messages.push_back(id.toLongLong());
	}
	return result;
}

} // namespace Platform
