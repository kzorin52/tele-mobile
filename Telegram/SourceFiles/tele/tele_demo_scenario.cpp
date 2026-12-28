#include "tele/tele_demo_scenario.h"

#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QJsonArray>
#include <QtCore/QJsonDocument>
#include <QtCore/QDateTime>
#include <QtCore/QRegularExpression>

namespace Tele::Demo {
namespace {

[[nodiscard]] PeerKind ParseKind(const QString &type) {
	if (type == u"bot"_q) {
		return PeerKind::Bot;
	} else if (type == u"group"_q) {
		return PeerKind::Group;
	} else if (type == u"supergroup"_q) {
		return PeerKind::Supergroup;
	} else if (type == u"channel"_q) {
		return PeerKind::Channel;
	}
	return PeerKind::User;
}

[[nodiscard]] QStringList Strings(const QJsonValue &value) {
	auto result = QStringList();
	if (value.isString()) {
		result.push_back(value.toString());
	}
	for (const auto &item : value.toArray()) {
		result.push_back(item.toString());
	}
	return result;
}

[[nodiscard]] QString ResolvePath(const QDir &base, const QString &path) {
	if (path.isEmpty()) {
		return QString();
	}
	return QDir::cleanPath(base.absoluteFilePath(path));
}

[[nodiscard]] ScenarioPeer ParsePeer(
		const QJsonObject &object,
		const QDir &base) {
	auto result = ScenarioPeer();
	result.key = object.value(u"key"_q).toString();
	result.kind = ParseKind(object.value(u"type"_q).toString());
	const auto name = object.value(u"name"_q).toString().trimmed();
	const auto isUser = (result.kind == PeerKind::User)
		|| (result.kind == PeerKind::Bot);
	const auto split = isUser ? name.indexOf(' ') : -1;
	if (split > 0) {
		result.firstName = name.left(split);
		result.lastName = name.mid(split + 1).trimmed();
	} else {
		result.firstName = name;
	}
	if (object.contains(u"lastName"_q)) {
		result.firstName = name;
		result.lastName = object.value(u"lastName"_q).toString();
	}
	result.username = object.value(u"username"_q).toString();
	result.phone = object.value(u"phone"_q).toString();
	result.about = object.value(u"about"_q).toString();
	result.avatar = ResolvePath(base, object.value(u"avatar"_q).toString());
	result.story = ResolvePath(base, object.value(u"story"_q).toString());
	result.widget = ResolvePath(base, object.value(u"widget"_q).toString());
	result.status = object.value(u"status"_q).toString();
	result.members = Strings(object.value(u"members"_q));
	result.webApp = object.value(u"webApp"_q).toString();
	result.botPhoto = ResolvePath(
		base,
		object.value(u"botPhoto"_q).toString());
	result.color = object.value(u"color"_q).toInt(-1);
	result.emojiStatus = object.value(u"emojiStatus"_q).toInt(-1);
	result.subscribers = object.value(u"subscribers"_q).toInt(0);
	result.verified = object.value(u"verified"_q).toBool();
	result.premium = object.value(u"premium"_q).toBool();
	result.admin = object.value(u"admin"_q).toBool();
	result.forum = object.value(u"forum"_q).toBool();
	result.left = object.value(u"left"_q).toBool();
	return result;
}

[[nodiscard]] std::vector<ScenarioReaction> ParseReactions(
		const QJsonValue &value) {
	auto result = std::vector<ScenarioReaction>();
	for (const auto &item : value.toArray()) {
		if (item.isString()) {
			result.push_back({ .emoji = item.toString(), .count = 1 });
			continue;
		}
		const auto object = item.toObject();
		auto reaction = ScenarioReaction{
			.emoji = object.value(u"emoji"_q).toString(),
			.by = Strings(object.value(u"by"_q)),
			.count = object.value(u"count"_q).toInt(0),
		};
		reaction.count = std::max(
			reaction.count,
			int(reaction.by.size()));
		if (!reaction.emoji.isEmpty() && reaction.count > 0) {
			result.push_back(std::move(reaction));
		}
	}
	return result;
}

[[nodiscard]] ScenarioMessage ParseMessage(
		const QJsonValue &value,
		const QDir &base) {
	auto result = ScenarioMessage();
	if (value.isString()) {
		result.text = value.toString();
		return result;
	}
	const auto object = value.toObject();
	result.label = object.value(u"label"_q).toString();
	result.from = object.value(u"from"_q).toString();
	result.text = object.value(u"text"_q).toString();
	result.time = object.value(u"time"_q).toVariant().toString();
	result.reply = object.value(u"reply"_q).toString();
	result.media = ResolvePath(base, object.value(u"media"_q).toString());
	result.topic = object.value(u"topic"_q).toString();
	result.comments = object.value(u"comments"_q).toString();
	result.duration = object.value(u"duration"_q).toInt(0);
	result.reactions = ParseReactions(object.value(u"reactions"_q));
	result.views = object.value(u"views"_q).toInt(-1);
	result.out = object.value(u"out"_q).toBool()
		|| (result.from == u"me"_q);
	result.edited = object.value(u"edited"_q).toBool();
	result.gif = object.value(u"gif"_q).toBool();
	result.round = object.value(u"round"_q).toBool();
	result.invoice = object.value(u"invoice"_q).toString();
	result.embed = object.value(u"embed"_q).toString();
	result.poll = object.value(u"poll"_q).toString();
	result.replyStory = object.value(u"replyStory"_q).toString();
	for (const auto &item : object.value(u"buttons"_q).toArray()) {
		const auto button = item.toObject();
		result.buttons.push_back({
			.text = button.value(u"text"_q).toString(),
			.url = button.value(u"url"_q).toString(),
			.webApp = button.value(u"webApp"_q).toString(),
			.data = button.value(u"data"_q).toString(),
		});
	}
	return result;
}

[[nodiscard]] ScenarioEvent ParseEvent(
		const QJsonObject &object,
		const QDir &base) {
	using Timing = ScenarioEvent::Timing;
	auto result = ScenarioEvent();
	if (object.contains(u"afterSend"_q)) {
		result.timing = Timing::Send;
		result.delay = object.value(u"afterSend"_q).toInt();
	} else if (object.contains(u"then"_q)) {
		result.timing = Timing::Previous;
		result.delay = object.value(u"then"_q).toInt();
	} else {
		result.delay = object.value(u"after"_q).toInt();
	}
	result.chat = object.value(u"chat"_q).toString();
	result.from = object.value(u"from"_q).toString();
	result.text = object.value(u"text"_q).toString();
	result.reply = object.value(u"reply"_q).toString();
	result.label = object.value(u"label"_q).toString();
	result.call = object.value(u"call"_q).toString();
	result.status = object.value(u"status"_q).toString();
	result.typing = object.value(u"typing"_q).toInt(0);
	result.read = object.value(u"read"_q).toBool();
	result.action = object.value(u"do"_q).toString();
	result.to = object.value(u"to"_q).toString();
	result.topic = object.value(u"topic"_q).toString();
	result.embed = object.value(u"embed"_q).toString();
	result.mention = object.value(u"mention"_q).toBool();
	result.count = object.value(u"count"_q).toInt(0);
	result.content = ParseMessage(object, base);
	if (object.contains(u"set"_q)) {
		result.set = ParsePeer(object.value(u"set"_q).toObject(), base);
	}
	const auto react = object.value(u"react"_q);
	if (react.isString()) {
		result.react.emoji = react.toString();
	} else if (react.isObject()) {
		const auto data = react.toObject();
		result.react.emoji = data.value(u"emoji"_q).toString();
		result.reactTo = data.value(u"to"_q).toString();
		result.react.unread = data.value(u"unread"_q).toBool();
	}
	return result;
}

struct Marker {
	QString open;
	QString close;
	EntityType type = EntityType::Invalid;
};

void AppendMarkdown(TextWithEntities &result, const QString &text) {
	static const auto markers = std::vector<Marker>{
		{ u"**"_q, u"**"_q, EntityType::Bold },
		{ u"__"_q, u"__"_q, EntityType::Italic },
		{ u"~~"_q, u"~~"_q, EntityType::StrikeOut },
		{ u"||"_q, u"||"_q, EntityType::Spoiler },
	};
	auto i = 0;
	const auto size = int(text.size());
	while (i < size) {
		if (text.mid(i, 3) == u"```"_q) {
			const auto close = text.indexOf(u"```"_q, i + 3);
			if (close > i) {
				auto inner = text.mid(i + 3, close - i - 3);
				auto language = QString();
				const auto newline = inner.indexOf('\n');
				if (newline > 0 && !inner.left(newline).contains(' ')) {
					language = inner.left(newline);
					inner = inner.mid(newline + 1);
				} else if (newline == 0) {
					inner = inner.mid(1);
				}
				if (inner.endsWith('\n')) {
					inner.chop(1);
				}
				result.entities.push_back({
					EntityType::Pre,
					int(result.text.size()),
					int(inner.size()),
					language,
				});
				result.text += inner;
				i = close + 3;
				continue;
			}
		} else if (text[i] == '`') {
			const auto close = text.indexOf('`', i + 1);
			if (close > i + 1) {
				const auto inner = text.mid(i + 1, close - i - 1);
				result.entities.push_back({
					EntityType::Code,
					int(result.text.size()),
					int(inner.size()),
				});
				result.text += inner;
				i = close + 1;
				continue;
			}
		} else if (text[i] == '[') {
			static const auto link = QRegularExpression(
				u"^\\[([^\\]]+)\\]\\(([^)\\s]+)\\)"_q);
			const auto match = link.match(text.mid(i));
			if (match.hasMatch()) {
				const auto label = match.captured(1);
				const auto url = match.captured(2);
				const auto emoji = url.startsWith(u"emoji:"_q);
				result.entities.push_back({
					emoji ? EntityType::CustomEmoji : EntityType::CustomUrl,
					int(result.text.size()),
					int(label.size()),
					(emoji
						? QString::number(kEmojiIdBase + url.mid(6).toInt())
						: url),
				});
				result.text += label;
				i += int(match.capturedLength());
				continue;
			}
		}
		auto handled = false;
		for (const auto &marker : markers) {
			if (text.mid(i, marker.open.size()) != marker.open) {
				continue;
			}
			const auto from = i + int(marker.open.size());
			const auto close = text.indexOf(marker.close, from);
			if (close <= from) {
				continue;
			}
			const auto start = int(result.text.size());
			AppendMarkdown(result, text.mid(from, close - from));
			result.entities.push_back({
				marker.type,
				start,
				int(result.text.size()) - start,
			});
			i = close + int(marker.close.size());
			handled = true;
			break;
		}
		if (!handled) {
			result.text += text[i++];
		}
	}
}

} // namespace

TextWithEntities ParseText(const QString &markdown) {
	auto result = TextWithEntities();
	AppendMarkdown(result, markdown);
	ranges::stable_sort(result.entities, [](
			const EntityInText &a,
			const EntityInText &b) {
		return (a.offset() < b.offset())
			|| (a.offset() == b.offset() && a.length() > b.length());
	});
	TextUtilities::ParseEntities(
		result,
		TextParseLinks
			| TextParseMentions
			| TextParseHashtags
			| TextParseBotCommands
			| TextParseMultiline);
	return result;
}

std::optional<Scenario> LoadScenario(const QString &path, QString *error) {
	const auto fail = [&](const QString &text) {
		if (error) {
			*error = text;
		}
		return std::optional<Scenario>();
	};
	auto file = QFile(path);
	if (!file.open(QIODevice::ReadOnly)) {
		return fail(u"can't open %1"_q.arg(path));
	}
	auto parseError = QJsonParseError();
	const auto document = QJsonDocument::fromJson(file.readAll(), &parseError);
	if (parseError.error != QJsonParseError::NoError) {
		return fail(u"bad json at %1: %2"_q
			.arg(parseError.offset)
			.arg(parseError.errorString()));
	} else if (!document.isObject()) {
		return fail(u"the scenario must be a json object"_q);
	}
	const auto root = document.object();
	const auto base = QFileInfo(path).absoluteDir();

	auto result = Scenario();
	result.path = QFileInfo(path).absoluteFilePath();
	result.self = ParsePeer(root.value(u"self"_q).toObject(), base);
	result.self.key = u"me"_q;
	result.self.kind = PeerKind::User;
	if (result.self.firstName.isEmpty()) {
		result.self.firstName = u"Demo"_q;
	}
	for (const auto &item : root.value(u"peers"_q).toArray()) {
		auto peer = ParsePeer(item.toObject(), base);
		if (peer.key.isEmpty() || peer.key == u"me"_q) {
			return fail(u"every peer needs a unique key other than me"_q);
		}
		for (const auto &existing : result.peers) {
			if (existing.key == peer.key) {
				return fail(u"duplicate peer key %1"_q.arg(peer.key));
			}
		}
		if (peer.firstName.isEmpty()) {
			peer.firstName = peer.key;
		}
		result.peers.push_back(std::move(peer));
	}
	const auto known = [&](const QString &key) {
		return ranges::contains(result.peers, key, &ScenarioPeer::key);
	};
	for (const auto &item : root.value(u"chats"_q).toArray()) {
		const auto object = item.toObject();
		auto chat = ScenarioChat();
		chat.peer = object.value(u"peer"_q).toString();
		if (!known(chat.peer)) {
			return fail(u"chat with unknown peer %1"_q.arg(chat.peer));
		} else if (ranges::contains(result.chats, chat.peer, &ScenarioChat::peer)) {
			return fail(u"duplicate chat %1"_q.arg(chat.peer));
		}
		chat.draft = object.value(u"draft"_q).toString();
		chat.unread = object.value(u"unread"_q).toInt(0);
		chat.pinned = object.value(u"pinned"_q).toBool();
		chat.muted = object.value(u"muted"_q).toBool();
		chat.archived = object.value(u"archived"_q).toBool();
		chat.outboxRead = object.value(u"outboxRead"_q).toBool(true);
		for (const auto &message : object.value(u"messages"_q).toArray()) {
			chat.messages.push_back(ParseMessage(message, base));
		}
		result.chats.push_back(std::move(chat));
	}
	for (const auto &item : root.value(u"folders"_q).toArray()) {
		const auto object = item.toObject();
		result.folders.push_back({
			.title = object.value(u"title"_q).toString(),
			.emoji = object.value(u"emoji"_q).toString(),
			.chats = Strings(object.value(u"chats"_q)),
		});
	}
	for (const auto &item : root.value(u"events"_q).toArray()) {
		auto event = ParseEvent(item.toObject(), base);
		if (!known(event.chat)) {
			return fail(u"event in unknown chat %1"_q.arg(event.chat));
		}
		result.events.push_back(std::move(event));
	}
	for (const auto &emoji : Strings(root.value(u"emoji"_q))) {
		result.emoji.push_back(ResolvePath(base, emoji));
	}
	for (const auto &script : Strings(root.value(u"scripts"_q))) {
		result.scripts.push_back(ResolvePath(base, script));
	}
	result.scriptsOn = Strings(root.value(u"scriptsOn"_q));
	result.options = root.value(u"options"_q).toObject();
	result.mapsToken = root.value(u"mapsToken"_q).toString();
	result.wallet = root.value(u"wallet"_q).toObject();
	result.theme = root.value(u"theme"_q).toString();
	const auto window = root.value(u"window"_q).toObject();
	result.width = window.value(u"width"_q).toInt(0);
	result.height = window.value(u"height"_q).toInt(0);
	result.sendDelay = root.value(u"sendDelay"_q).toInt(result.sendDelay);
	result.readDelay = root.value(u"readDelay"_q).toInt(result.readDelay);
	result.loadDelay = root.value(u"loadDelay"_q).toInt(result.loadDelay);
	result.offline = root.value(u"offline"_q).toInt(result.offline);
	result.notifications = root.value(u"notifications"_q).toBool();
	result.scale = root.value(u"scale"_q).toInt(0);
	result.infoPanel = root.value(u"infoPanel"_q).toBool();
	result.hideCaret = root.value(u"hideCaret"_q).toBool();
	result.rects = root.value(u"rects"_q).toString(u"demo-rects.json"_q);
	return result;
}

TimeId ParseTime(const QString &value, TimeId now) {
	const auto text = value.trimmed();
	if (text.isEmpty()) {
		return 0;
	}
	static const auto relative = QRegularExpression(
		u"^-(\\d+)\\s*([smhd])$"_q);
	if (const auto match = relative.match(text); match.hasMatch()) {
		const auto amount = match.captured(1).toInt();
		const auto unit = match.captured(2);
		const auto seconds = (unit == u"s"_q)
			? 1
			: (unit == u"m"_q)
			? 60
			: (unit == u"h"_q)
			? 3600
			: 86400;
		return now - amount * seconds;
	}
	static const auto clock = QRegularExpression(
		u"^(yesterday\\s+)?(\\d{1,2}):(\\d{2})$"_q);
	if (const auto match = clock.match(text); match.hasMatch()) {
		auto date = QDateTime::fromSecsSinceEpoch(now).date();
		if (!match.captured(1).isEmpty()) {
			date = date.addDays(-1);
		}
		const auto time = QTime(
			match.captured(2).toInt(),
			match.captured(3).toInt());
		return TimeId(QDateTime(date, time).toSecsSinceEpoch());
	}
	auto ok = false;
	const auto absolute = text.toLongLong(&ok);
	return ok ? TimeId(absolute) : 0;
}

} // namespace Tele::Demo
