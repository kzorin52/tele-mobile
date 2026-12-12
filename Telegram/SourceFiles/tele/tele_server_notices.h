#pragma once

#include "tele/tele_notices.h"

class QJsonValue;

namespace Main {
class Session;
} // namespace Main

namespace Tele {

struct FeedNotice {
	QString id;
	int rev = 0;
	NoticeTone tone = NoticeTone::Info;
	QString title;
	TextWithEntities text;
	QString photo;
	std::vector<NoticeButton> buttons;
	bool toast = false;
	std::optional<int> buildsMin;
	std::optional<int> buildsMax;
	std::optional<std::vector<QString>> platforms;
	std::optional<std::vector<QByteArray>> users;
	TimeId from = 0;
	TimeId until = 0;
};

[[nodiscard]] std::vector<FeedNotice> ParseFeedNotices(
	const QJsonValue &value);

[[nodiscard]] bool ServerNoticeToastRecent();
void SetupServerNotices(not_null<Main::Session*> session);
void ApplyFeedNotices(
	not_null<Main::Session*> session,
	std::vector<FeedNotice> list);

} // namespace Tele
