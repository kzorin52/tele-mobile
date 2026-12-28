#include "tele/mobile/touch_tap.h"

#include "data/data_document.h"
#include "data/data_file_click_handler.h"
#include "data/data_message_reactions.h"
#include "data/data_session.h"
#include "history/history.h"
#include "history/history_item.h"
#include "history/view/history_view_element.h"
#include "history/view/history_view_quick_action.h"
#include "history/view/media/history_view_media_unwrapped.h"
#include "tele/mobile/mobile_mode.h"

namespace Tele::Mobile {
namespace {

constexpr auto kSecondTapWait = crl::time(160);
constexpr auto kSecondTapDistance = 40;
constexpr auto kLateTimer = crl::time(30);

[[nodiscard]] bool OpensMedia(
		not_null<HistoryView::Element*> view,
		const ClickHandlerPtr &link) {
	const auto raw = link.get();
	if (dynamic_cast<PhotoOpenClickHandler*>(raw)) {
		return true;
	} else if (dynamic_cast<VoiceSeekClickHandler*>(raw)) {
		return false;
	} else if (const auto open = dynamic_cast<DocumentOpenClickHandler*>(raw)) {
		const auto document = open->document();
		return !document->isVideoMessage()
			&& (document->isVideoFile()
				|| document->isAnimation()
				|| document->sticker());
	}
	const auto unwrapped = dynamic_cast<HistoryView::UnwrappedMedia*>(
		view->media());
	return unwrapped && unwrapped->ownsLink(link);
}

[[nodiscard]] bool CanReact(not_null<HistoryItem*> item) {
	const auto favorite = item->history()->owner().reactions().favoriteId();
	return !favorite.empty()
		&& ranges::contains(
			Data::LookupPossibleReactions(item).recent,
			favorite,
			&Data::Reaction::id);
}

} // namespace

MessageTap::MessageTap(
	Fn<void(QPoint)> single,
	Fn<void(QPoint)> twice)
: _single(std::move(single))
, _twice(std::move(twice))
, _timer([=] { waited(); }) {
}

void MessageTap::begin(QPoint global) {
	_second = false;
	if (!_pending) {
		return;
	} else if ((global - *_pending).manhattanLength()
		< style::ConvertScale(kSecondTapDistance)) {
		_second = true;
		_timer.cancel();
		_pending = std::nullopt;
	} else {
		flush();
	}
}

void MessageTap::end(QPoint global, bool wait) {
	if (base::take(_second) && wait) {
		const auto twice = _twice;
		twice(global);
	} else if (wait) {
		_pending = global;
		_due = crl::now() + kSecondTapWait;
		_timer.callOnce(kSecondTapWait);
	} else {
		const auto single = _single;
		single(global);
	}
}

void MessageTap::cancel() {
	_second = false;
	_pending = std::nullopt;
	_timer.cancel();
}

void MessageTap::waited() {
	if (_due && (crl::now() - _due > kLateTimer)) {
		_due = 0;
		_timer.callOnce(kLateTimer);
	} else {
		flush();
	}
}

void MessageTap::flush() {
	_timer.cancel();
	if (const auto global = base::take(_pending)) {
		const auto single = _single;
		single(*global);
	}
}

bool WaitsForSecondTap(
		not_null<HistoryView::Element*> view,
		const ClickHandlerPtr &link) {
	using Action = HistoryView::DoubleClickQuickAction;
	const auto action = HistoryView::CurrentQuickAction();
	const auto item = view->data();
	return Enabled()
		&& (action != Action::None)
		&& item->isRegular()
		&& (!link || OpensMedia(view, link))
		&& (action != Action::React || CanReact(item));
}

} // namespace Tele::Mobile
