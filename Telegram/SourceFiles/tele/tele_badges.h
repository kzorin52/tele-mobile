#pragma once

class PeerData;
class UserData;

namespace Main {
class Session;
} // namespace Main

namespace Ui {
struct BotVerifyDetails;
} // namespace Ui

namespace Tele {

struct FeedUsername {
	QString alias;
	QString username;
	int position = -1;

	friend inline bool operator==(
		const FeedUsername &,
		const FeedUsername &) = default;
};

void StartBadges();
void RefreshBadges(Fn<void(QString)> done);
void ClearBadgesCache(Fn<void(QString)> done);
void RequestFeedNotices(not_null<Main::Session*> session);

[[nodiscard]] bool Verified(not_null<PeerData*> peer);
[[nodiscard]] bool Scam(not_null<PeerData*> peer);
[[nodiscard]] bool Fake(not_null<PeerData*> peer);
[[nodiscard]] std::optional<QString> SupportText(not_null<UserData*> user);
void OverrideVerifyDetails(
	not_null<PeerData*> peer,
	Ui::BotVerifyDetails &details);

[[nodiscard]] const std::vector<FeedUsername> &FeedUsernames();
[[nodiscard]] rpl::producer<> FeedUsernamesChanges();

[[nodiscard]] std::optional<QString> NormalizeServerUrl(const QString &url);

} // namespace Tele
