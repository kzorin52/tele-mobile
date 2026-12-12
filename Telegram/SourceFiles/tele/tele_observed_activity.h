#pragma once

class UserData;

namespace Data {
class Session;
} // namespace Data

namespace Main {
class Session;
} // namespace Main

namespace Tele {

void SetupObservedActivity(not_null<Main::Session*> session);
void NoteActivity(not_null<UserData*> user, TimeId when);
void NoteReactionActivity(
	not_null<Data::Session*> owner,
	PeerId peerId,
	TimeId when);
[[nodiscard]] QString WithObservedActivity(
	not_null<UserData*> user,
	const QString &status,
	TimeId now);

} // namespace Tele
