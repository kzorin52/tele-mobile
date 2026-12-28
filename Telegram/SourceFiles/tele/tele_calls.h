#pragma once

class PeerData;

namespace Ui {
class Show;
struct GroupCallBarContent;
} // namespace Ui

namespace Tele {

[[nodiscard]] QString CallsUnavailableText();
[[nodiscard]] bool CallsUnavailable();

[[nodiscard]] bool HideCallButton();
[[nodiscard]] bool HideGroupCallButton();
[[nodiscard]] rpl::producer<> CallButtonsChanges();

void ConfirmCall(
	std::shared_ptr<Ui::Show> show,
	PeerData *peer,
	Fn<void()> action);
void ConfirmGroupCall(
	std::shared_ptr<Ui::Show> show,
	not_null<PeerData*> peer,
	Fn<void()> action);

[[nodiscard]] rpl::producer<Ui::GroupCallBarContent> GroupCallBarFilter(
	rpl::producer<Ui::GroupCallBarContent> content);

} // namespace Tele
