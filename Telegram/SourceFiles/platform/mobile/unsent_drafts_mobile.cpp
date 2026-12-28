/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "platform/mobile/unsent_drafts_mobile.h"

#include "data/data_drafts.h"
#include "data/data_forum_topic.h"
#include "data/data_media_types.h"
#include "data/data_saved_sublist.h"
#include "data/data_session.h"
#include "history/history.h"
#include "history/history_item.h"
#include "main/main_session.h"
#include "platform/mobile/helpers_mobile.h"
#include "tele/tele_drafts.h"
#include "tele/tele_failed_sends.h"
#include "tele/tele_lowercase.h"

namespace Platform {
namespace {

[[nodiscard]] Tele::DraftsThread ThreadFor(not_null<HistoryItem*> item) {
	const auto topic = item->topic();
	if (topic && IsServerMsgId(topic->rootId())) {
		return Tele::DraftsThread::From(topic);
	}
	const auto sublist = item->savedSublist();
	if (sublist && sublist->parentChat()) {
		return Tele::DraftsThread::From(sublist);
	}
	return Tele::DraftsThread::From(item->history());
}

[[nodiscard]] Tele::SavedDraft DraftFor(not_null<HistoryItem*> item) {
	const auto thread = ThreadFor(item);
	const auto &text = item->originalText();
	auto reply = item->replyTo();
	if (IsClientMsgId(reply.messageId.msg)) {
		reply = FullReplyTo();
	}
	return {
		.thread = thread,
		.name = Tele::Lower(u"Not sent"_q),
		.text = {
			text.text,
			TextUtilities::ConvertEntitiesToTextTags(text.entities),
		},
		.reply = Tele::NormalizeDraftReply(reply, thread),
		.webpage = Data::WebPageDraft::FromItem(item),
	};
}

} // namespace

void UnsentDrafts::keep() {
	forget();
	EnumerateSessions([&](not_null<Main::Session*> session) {
		for (const auto &item : session->data().unconfirmedTexts()) {
			if (Tele::CanSendTextAgain(item)) {
				_list.push_back({
					.session = session,
					.id = Tele::Drafts(session).add(DraftFor(item)),
				});
			}
		}
	});
}

void UnsentDrafts::forget() {
	for (const auto &entry : base::take(_list)) {
		if (const auto session = entry.session.get()) {
			Tele::Drafts(session).remove(entry.id);
		}
	}
}

} // namespace Platform
