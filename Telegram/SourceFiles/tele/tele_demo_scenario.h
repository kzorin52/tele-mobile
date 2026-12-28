#pragma once

#include <QtCore/QJsonObject>

namespace Tele::Demo {

enum class PeerKind : uchar {
	User,
	Bot,
	Group,
	Supergroup,
	Channel,
};

struct ScenarioPeer {
	QString key;
	PeerKind kind = PeerKind::User;
	QString firstName;
	QString lastName;
	QString username;
	QString phone;
	QString about;
	QString avatar;
	QString story;
	QString widget;
	QString status;
	QStringList members;
	QString webApp;
	int color = -1;
	int subscribers = 0;
	bool verified = false;
	bool premium = false;
	bool admin = false;
	bool forum = false;
};

struct ScenarioReaction {
	QString emoji;
	QStringList by;
	int count = 0;
};

struct ScenarioButton {
	QString text;
	QString url;
	QString webApp;
};

struct ScenarioMessage {
	QString invoice;
	QString embed;
	QString label;
	QString from;
	QString text;
	QString time;
	QString reply;
	QString media;
	QString topic;
	QString comments;
	std::vector<ScenarioReaction> reactions;
	std::vector<ScenarioButton> buttons;
	int duration = 0;
	int views = -1;
	bool out = false;
	bool edited = false;
};

struct ScenarioChat {
	QString peer;
	std::vector<ScenarioMessage> messages;
	int unread = 0;
	bool pinned = false;
	bool muted = false;
	bool outboxRead = true;
	bool archived = false;
};

struct ScenarioFolder {
	QString title;
	QString emoji;
	QStringList chats;
};

struct ScenarioEvent {
	enum class Timing : uchar {
		Start,
		Send,
		Previous,
	};
	Timing timing = Timing::Start;
	int delay = 0;
	QString chat;
	QString from;
	QString text;
	QString reply;
	QString label;
	QString reactTo;
	ScenarioReaction react;
	QString call;
	int typing = 0;
	bool read = false;
};

struct Scenario {
	QString path;
	ScenarioPeer self;
	std::vector<ScenarioPeer> peers;
	std::vector<ScenarioChat> chats;
	std::vector<ScenarioFolder> folders;
	std::vector<ScenarioEvent> events;
	QStringList scripts;
	QStringList scriptsOn;
	QJsonObject options;
	QString mapsToken;
	QJsonObject wallet;
	QString theme;
	QString rects;
	int width = 0;
	int height = 0;
	int scale = 0;
	int sendDelay = 300;
	int readDelay = 1500;
	int loadDelay = 15;
	int offline = 0;
	bool notifications = false;
	bool infoPanel = false;
	bool hideCaret = false;
};

[[nodiscard]] std::optional<Scenario> LoadScenario(
	const QString &path,
	QString *error);

[[nodiscard]] TimeId ParseTime(const QString &value, TimeId now);
[[nodiscard]] TextWithEntities ParseText(const QString &markdown);

} // namespace Tele::Demo
