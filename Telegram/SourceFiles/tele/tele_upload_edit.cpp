#include "tele/tele_upload_edit.h"

#include "data/data_drafts.h"
#include "data/data_groups.h"
#include "data/data_media_types.h"
#include "data/data_session.h"
#include "history/history.h"
#include "history/history_item.h"
#include "main/main_session.h"
#include "storage/storage_account.h"
#include "tele/tele_options.h"

namespace Tele {
namespace {

[[nodiscard]] bool IsEditKey(Data::DraftKey key) {
	using Key = Data::DraftKey;
	return (key == Key::LocalEdit(key.topicRootId(), key.monoforumPeerId()))
		|| (key == Key::LocalEdit(MsgId(), PeerId()))
		|| (key == Key::ScheduledEdit())
		|| (key == Key::WelcomeMessagesEdit());
}

} // namespace

bool EditUploadInComposer(not_null<HistoryItem*> item) {
	return DockedAttachments() && item->isUploading();
}

rpl::producer<FullMsgId> LocalEditIdChanges(
		not_null<Main::Session*> session,
		Fn<FullMsgId()> editing) {
	return session->data().itemIdChanged(
	) | rpl::filter([=](const Data::Session::IdChange &change) {
		return (editing() == FullMsgId(change.newId.peer, change.oldId));
	}) | rpl::map([](const Data::Session::IdChange &change) {
		return change.newId;
	});
}

void FollowLocalEditDrafts(
		not_null<Main::Session*> session,
		rpl::lifetime &lifetime) {
	session->data().itemIdChanged(
	) | rpl::on_next([=](const Data::Session::IdChange &change) {
		const auto item = session->data().message(change.newId);
		if (!item) {
			return;
		}
		const auto history = item->history();
		const auto was = FullMsgId(change.newId.peer, change.oldId);
		auto changed = false;
		for (const auto &[key, draft] : history->draftsMap()) {
			if (IsEditKey(key) && draft->reply.messageId == was) {
				draft->reply.messageId = change.newId;
				changed = true;
			}
		}
		if (changed) {
			session->local().writeDrafts(history);
		}
	}, lifetime);
}

bool EditUploadingMessage(
		not_null<HistoryItem*> item,
		const TextWithEntities &caption,
		const Fn<void(mtpRequestId)> &done,
		const Fn<void(const QString &, mtpRequestId)> &fail) {
	if (!item->isLocal()) {
		return false;
	}
	const auto media = item->media();
	if (!item->isUploading() || !media || !media->allowsEditCaption()) {
		if (fail) {
			fail(QString(), 0);
		}
		return true;
	}
	item->setText(caption);
	auto &owner = item->history()->owner();
	owner.requestItemResize(item);
	if (item->groupId()) {
		owner.groups().refreshMessage(item, true);
	}
	if (done) {
		done(0);
	}
	return true;
}

} // namespace Tele
