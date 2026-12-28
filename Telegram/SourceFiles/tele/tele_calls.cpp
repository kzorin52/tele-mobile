#include "tele/tele_calls.h"

#include "base/platform/base_platform_info.h"
#include "data/data_peer.h"
#include "tele/tele_lowercase.h"
#include "tele/tele_options.h"
#include "ui/boxes/confirm_box.h"
#include "ui/chat/group_call_bar.h"
#include "ui/chat/group_call_userpics.h"
#include "ui/layers/show.h"
#include "ui/toast/toast.h"

namespace Tele {
namespace {

[[nodiscard]] bool IsHide(const QString &value) {
	return ::Platform::IsIOS() || (value == u"hide"_q);
}

[[nodiscard]] bool IsConfirm(const QString &value) {
	return (value == u"confirm"_q);
}

void Confirm(
		std::shared_ptr<Ui::Show> show,
		QString text,
		QString confirmText,
		Fn<void()> action) {
	show->showBox(Ui::MakeConfirmBox({
		.text = std::move(text),
		.confirmed = [=](Fn<void()> close) {
			close();
			action();
		},
		.confirmText = std::move(confirmText),
	}));
}

} // namespace

QString CallsUnavailableText() {
	return Lower(u"Calls and live streams aren't available on iPhone."_q);
}

bool CallsUnavailable() {
	if (!::Platform::IsIOS()) {
		return false;
	}
	Ui::Toast::Show(CallsUnavailableText());
	return true;
}

bool HideCallButton() {
	return IsHide(CallButton());
}

bool HideGroupCallButton() {
	return IsHide(GroupCallButton());
}

rpl::producer<> CallButtonsChanges() {
	return rpl::merge(
		CallButtonValue() | rpl::skip(1) | rpl::to_empty,
		GroupCallButtonValue() | rpl::skip(1) | rpl::to_empty);
}

void ConfirmCall(
		std::shared_ptr<Ui::Show> show,
		PeerData *peer,
		Fn<void()> action) {
	if (!peer || !peer->isUser() || !IsConfirm(CallButton())) {
		action();
		return;
	}
	Confirm(
		std::move(show),
		Lower(u"Call %1?"_q).arg(peer->name()),
		Lower(u"Call"_q),
		std::move(action));
}

void ConfirmGroupCall(
		std::shared_ptr<Ui::Show> show,
		not_null<PeerData*> peer,
		Fn<void()> action) {
	if (!IsConfirm(GroupCallButton())) {
		action();
		return;
	}
	const auto join = (peer->groupCall() != nullptr);
	const auto broadcast = peer->isBroadcast();
	const auto text = join
		? (broadcast
			? u"Join the live stream?"_q
			: u"Join the voice chat?"_q)
		: (broadcast
			? u"Start a live stream?"_q
			: u"Start a voice chat?"_q);
	Confirm(
		std::move(show),
		Lower(text),
		Lower(join ? u"Join"_q : u"Start"_q),
		std::move(action));
}

rpl::producer<Ui::GroupCallBarContent> GroupCallBarFilter(
		rpl::producer<Ui::GroupCallBarContent> content) {
	return rpl::combine(
		std::move(content),
		GroupCallButtonValue() | rpl::map(IsHide)
	) | rpl::map([](Ui::GroupCallBarContent content, bool hide) {
		if (hide) {
			content.shown = false;
		}
		return content;
	});
}

} // namespace Tele
