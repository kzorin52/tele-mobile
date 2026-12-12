#include "tele/tele_delete_fail.h"

#include "apiwrap.h"
#include "data/data_changes.h"
#include "data/data_groups.h"
#include "data/data_session.h"
#include "history/history.h"
#include "history/history_item.h"
#include "history/view/history_view_element.h"
#include "main/main_session.h"
#include "tele/tele_deleted.h"
#include "tele/tele_lowercase.h"
#include "tele/tele_notices.h"
#include "window/window_session_controller.h"

namespace Tele {
namespace {

// a big deletion goes out in parts of 100 that usually fail together
constexpr auto kSameFailToastSkip = crl::time(3000);

[[nodiscard]] bool RepeatedFailToast(
		not_null<History*> history,
		const QString &error) {
	static auto last = std::tuple<PeerId, QString, crl::time>();
	const auto now = crl::now();
	const auto peer = history->peer->id;
	const auto repeated = (std::get<0>(last) == peer)
		&& (std::get<1>(last) == error)
		&& (now - std::get<2>(last) < kSameFailToastSkip);
	last = { peer, error, now };
	return repeated;
}

} // namespace

void ReinsertDeleted(not_null<HistoryItem*> item) {
	const auto history = item->history();
	if (item->mainView()
		|| !item->isRegular()
		|| !item->isHistoryEntry()
		|| history->isEmpty()
		|| history->isBuildingFrontBlock()) {
		return;
	}
	HistoryView::Element *before = nullptr;
	HistoryView::Element *after = nullptr;
	for (const auto &block : history->blocks) {
		for (const auto &view : block->messages) {
			const auto data = view->data();
			if (!data->isRegular()) {
				continue;
			} else if (data->id > item->id) {
				before = view.get();
				break;
			}
			after = view.get();
		}
		if (before) {
			break;
		}
	}
	if (before && (after || history->loadedAtTop())) {
		history->addNewInTheMiddle(
			item,
			before->block()->indexInHistory(),
			before->indexInBlock());
	} else if (!before && after && history->loadedAtBottom()) {
		history->addNewInTheMiddle(
			item,
			after->block()->indexInHistory(),
			after->indexInBlock() + 1);
	} else {
		return;
	}
	history->owner().groups().refreshMessage(item, true);
	history->owner().notifyHistoryChangeDelayed(history);
	history->session().changes().messageUpdated(
		item,
		Data::MessageUpdate::Flag::NewMaybeAdded);
}

void DeleteFailed(
		not_null<History*> history,
		const QVector<MTPint> &ids,
		const QString &error,
		bool toast) {
	const auto session = &history->session();
	const auto peer = history->peer;
	for (const auto &id : ids) {
		const auto msgId = MsgId(id.v);
		if (const auto item = session->data().message(peer->id, msgId)) {
			UnkeepDeleted(item);
		}
		session->api().requestMessageData(peer, msgId, [=] {
			if (const auto item = session->data().message(peer->id, msgId)) {
				ReinsertDeleted(item);
			}
		});
	}
	if (!toast || RepeatedFailToast(history, error)) {
		return;
	} else if (const auto window = session->tryResolveWindow(peer)) {
		ShowTeleToast(
			window,
			Lower(u"Couldn't delete messages: %1"_q).arg(error));
	}
}

} // namespace Tele
