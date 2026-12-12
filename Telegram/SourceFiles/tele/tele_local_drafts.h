#pragma once

class History;

namespace Data {
class Thread;
} // namespace Data

namespace Main {
class Session;
} // namespace Main

namespace Tele {

[[nodiscard]] bool KeepsDraftsLocally(not_null<Data::Thread*> thread);
void PersistLocalDrafts();
void RestoreLocalDrafts(not_null<History*> history);
void ClearCloudDrafts(
	not_null<Main::Session*> session,
	Fn<void(QString)> done);

} // namespace Tele
