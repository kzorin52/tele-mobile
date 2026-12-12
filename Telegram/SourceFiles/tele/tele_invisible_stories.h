#pragma once

#include "data/data_msg_id.h"

class PeerData;

namespace Data {
class Story;
struct ReactionId;
} // namespace Data

namespace Main {
class Session;
} // namespace Main

namespace Ui {
class Show;
} // namespace Ui

namespace Window {
class SessionController;
} // namespace Window

namespace Tele {

[[nodiscard]] bool LiveStoryAllowed(
	std::shared_ptr<Ui::Show> viewerShow,
	Window::SessionController *controller,
	not_null<Data::Story*> story,
	Fn<void()> open);
[[nodiscard]] bool SkipLiveStory(
	Data::Story *story,
	std::shared_ptr<Ui::Show> show,
	Fn<bool()> jump,
	Fn<void()> close);

[[nodiscard]] StoryId LocalStoryReadTill(
	not_null<Main::Session*> session,
	PeerId peer);
[[nodiscard]] std::vector<std::pair<PeerId, StoryId>> LocalStoryReads(
	not_null<Main::Session*> session);
void RememberStoryRead(not_null<Main::Session*> session, FullStoryId id);

[[nodiscard]] bool StoryRevealAllowed(
	std::shared_ptr<Ui::Show> show,
	PeerData *peer,
	Fn<void()> proceed);
void SendStoryReaction(
	std::shared_ptr<Ui::Show> show,
	not_null<Data::Story*> story,
	const Data::ReactionId &id);

} // namespace Tele
