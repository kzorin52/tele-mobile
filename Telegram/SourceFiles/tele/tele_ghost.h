#pragma once

class History;
class HistoryItem;
class PeerData;

namespace Api {
struct SendAction;
struct SendOptions;
} // namespace Api

namespace Data {
struct ReactionId;
struct RecentReaction;
} // namespace Data

namespace Main {
class Session;
} // namespace Main

namespace MTP {
class Instance;
} // namespace MTP

namespace Ui {
class PopupMenu;
class VerticalLayout;
struct PreparedList;
} // namespace Ui

namespace Ui::Menu {
struct MenuCallback;
} // namespace Ui::Menu

namespace Tele {

enum class GhostOverride : uchar {
	Default,
	Always,
	Never,
};

struct GhostChat {
	PeerId id;
	GhostOverride mode = GhostOverride::Default;
};

[[nodiscard]] bool HideRead(not_null<PeerData*> peer);
[[nodiscard]] bool HideTyping(not_null<PeerData*> peer);
[[nodiscard]] bool HideOnline();
[[nodiscard]] bool InvisibleStories(not_null<PeerData*> peer);
[[nodiscard]] bool SkipReadInbox(not_null<History*> history, MsgId tillId);
[[nodiscard]] bool HideContentsRead(not_null<HistoryItem*> item);
void ApplyLocalReactionsRead(
	not_null<HistoryItem*> item,
	base::flat_map<
		Data::ReactionId,
		std::vector<Data::RecentReaction>> &recent,
	bool min);
void ReadOnSend(const Api::SendAction &action);
void OfflineAfterActivity(
	not_null<MTP::Instance*> instance,
	mtpRequestId requestId,
	mtpTypeId type,
	bool toMainDc);

void ApplyGhostSchedule(
	Api::SendAction &action,
	const QString &caption = QString());
void ApplyGhostSchedule(
	Api::SendAction &action,
	const Ui::PreparedList &list);
[[nodiscard]] Api::SendAction WithGhostSchedule(Api::SendAction action);
[[nodiscard]] bool IsGhostScheduled(const Api::SendAction &action);
void RefreshGhostSchedule(
	not_null<PeerData*> peer,
	Api::SendOptions &options);

void AddMarkReadAction(not_null<Ui::PopupMenu*> menu, HistoryItem *item);
void AddGhostMenuToggle(not_null<Ui::VerticalLayout*> container);

[[nodiscard]] GhostOverride ChatGhostOverride(not_null<PeerData*> peer);
void SetChatGhostOverride(
	not_null<PeerData*> peer,
	GhostOverride mode);
void SetChatsGhostOverride(
	not_null<Main::Session*> session,
	GhostOverride mode,
	const std::vector<not_null<PeerData*>> &peers);
[[nodiscard]] std::vector<GhostChat> GhostChats(
	not_null<Main::Session*> session);
[[nodiscard]] std::vector<not_null<PeerData*>> GhostChatPeers(
	not_null<Main::Session*> session,
	GhostOverride mode);
[[nodiscard]] rpl::producer<> GhostChatsChanges();
[[nodiscard]] rpl::producer<int> GhostChatsCountValue(
	not_null<Main::Session*> session,
	GhostOverride mode);
void AddGhostChatAction(
	PeerData *peer,
	const Ui::Menu::MenuCallback &addAction);
[[nodiscard]] QString NormalizeGhostChats(const QString &value);

} // namespace Tele
