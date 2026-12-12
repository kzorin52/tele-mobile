#pragma once

#include "data/data_msg_id.h"

class History;
class HistoryItem;

namespace Main {
class Session;
} // namespace Main

namespace Tele {

struct KeptEditVersion {
	not_null<HistoryItem*> item;
	TimeId date = 0;
	bool original = false;
};

struct KeptEditRecord {
	std::vector<KeptEditVersion> versions;
	TimeId since = 0;
	bool original = false;
};

struct KeptThreadRecord {
	FullMsgId id;
	QByteArray blob;
	qint32 appVersion = 0;
};

struct KeptDeletedRestored {
	not_null<HistoryItem*> item;
	bool withChat = false;
	TimeId expires = 0;
	bool inferred = false;
};

void SetupKeptStore(not_null<Main::Session*> session);

void StoreKeptDeleted(
	not_null<HistoryItem*> item,
	bool own,
	bool withChat = false,
	bool inferred = false);
void MarkKeptDeletedWithChat(not_null<Main::Session*> session, FullMsgId id);
void ForgetKeptDeleted(not_null<const HistoryItem*> item);
void ForgetKeptDeletedBelow(
	not_null<Main::Session*> session,
	PeerId peer,
	MsgId till);
[[nodiscard]] std::vector<KeptDeletedRestored> RestoreKeptDeleted(
	not_null<History*> history,
	bool own);

void StoreEditVersions(
	not_null<const HistoryItem*> item,
	const KeptEditRecord &record);
void ForgetEditVersions(not_null<const HistoryItem*> item);
[[nodiscard]] std::optional<KeptEditRecord> RestoreEditVersions(
	not_null<const HistoryItem*> item);

void StoreKeptThread(
	not_null<Main::Session*> session,
	FullMsgId id,
	QByteArray blob);
void ForgetKeptThread(not_null<Main::Session*> session, FullMsgId id);
void ForgetKeptPeer(not_null<Main::Session*> session, PeerId peer);
[[nodiscard]] std::vector<KeptThreadRecord> KeptThreads(
	not_null<Main::Session*> session);

[[nodiscard]] rpl::producer<int64> SavedHistorySizeValue(
	not_null<Main::Session*> session);
void ClearSavedHistory(not_null<Main::Session*> session);

} // namespace Tele
