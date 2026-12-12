#include "tele/tele_send_files.h"

#include "api/api_common.h"
#include "api/api_sending.h"
#include "apiwrap.h"
#include "base/random.h"
#include "base/weak_ptr.h"
#include "boxes/send_files_box.h"
#include "core/application.h"
#include "core/core_settings.h"
#include "data/business/data_shortcut_messages.h"
#include "data/components/ephemeral_messages.h"
#include "data/data_forum_topic.h"
#include "data/data_histories.h"
#include "data/data_peer.h"
#include "data/data_saved_sublist.h"
#include "data/data_session.h"
#include "data/data_thread.h"
#include "dialogs/dialogs_key.h"
#include "history/history.h"
#include "history/history_item.h"
#include "history/history_item_helpers.h"
#include "main/main_session.h"
#include "storage/localimageloader.h"
#include "tele/tele_options.h"
#include "ui/chat/attach/attach_prepare.h"
#include "ui/chat/attach/attach_send_files_way.h"
#include "window/window_session_controller.h"

namespace Tele {
namespace {

void SendConfirmed(
		not_null<Window::SessionController*> controller,
		not_null<Data::Thread*> thread,
		FullMsgId replyTo,
		std::shared_ptr<Ui::PreparedBundle> bundle,
		Api::SendOptions options) {
	if (!bundle) {
		return;
	}
	const auto payment = std::make_shared<SendPaymentHelper>();
	const auto weak = base::make_weak(thread);
	const auto withPaymentApproved = crl::guard(controller, [=](
			int approved) {
		payment->clear();
		if (const auto strong = weak.get()) {
			auto copy = options;
			copy.starsApproved = approved;
			SendConfirmed(controller, strong, replyTo, bundle, copy);
		}
	});
	const auto checked = payment->check(
		controller,
		thread->peer(),
		options,
		bundle->totalCount,
		withPaymentApproved);
	if (!checked) {
		return;
	}
	const auto type = bundle->way.sendImagesAsPhotos()
		? SendMediaType::Photo
		: SendMediaType::File;
	auto action = Api::SendAction(thread, options);
	action.clearDraft = false;
	action.replyTo = FullReplyTo{
		.messageId = replyTo,
		.topicRootId = thread->topicRootId(),
		.monoforumPeerId = thread->monoforumPeerId(),
	};
	auto &api = controller->session().api();
	for (auto &group : bundle->groups) {
		const auto album = (group.type != Ui::AlbumType::None)
			? std::make_shared<SendingAlbum>()
			: nullptr;
		api.sendFiles(std::move(group.list), type, album, action);
	}
}

} // namespace

[[nodiscard]] Data::Thread *SendThread(
		not_null<Window::SessionController*> controller,
		not_null<HistoryItem*> item) {
	const auto peer = item->history()->peer;
	if (const auto thread = controller->activeChatCurrent().thread()) {
		if (thread->peer() == peer) {
			return thread;
		}
	}
	if (const auto topic = item->topic()) {
		return topic;
	} else if (const auto sublist = item->savedSublist()) {
		return sublist;
	}
	return item->history();
}

void ShowSendFilesBox(
		not_null<Window::SessionController*> controller,
		not_null<Data::Thread*> thread,
		Ui::PreparedList &&list,
		Fn<void()> sent) {
	const auto weak = base::make_weak(thread);
	const auto peer = thread->peer();
	const auto show = controller->uiShow();
	show->show(Box<SendFilesBox>(SendFilesBoxDescriptor{
		.show = show,
		.list = std::move(list),
		.caption = TextWithTags(),
		.toPeer = peer,
		.limits = DefaultLimitsForPeer(peer),
		.check = DefaultCheckForPeer(show, peer),
		.sendType = Api::SendType::Normal,
		.confirmed = crl::guard(controller, [=](
				std::shared_ptr<Ui::PreparedBundle> bundle,
				Api::SendOptions options,
				FullReplyTo currentReplyTo) {
			if (const auto strong = weak.get()) {
				SendConfirmed(
					controller,
					strong,
					currentReplyTo.messageId,
					std::move(bundle),
					options);
				if (sent) {
					sent();
				}
			}
		}),
		.replyTo = FullReplyTo{
			.topicRootId = thread->topicRootId(),
			.monoforumPeerId = thread->monoforumPeerId(),
		},
	}));
}

Ui::SendFilesWay DefaultSendFilesWay() {
	auto result = Core::App().settings().sendFilesWay();
	if (HdPhotos()) {
		result.setSendLargePhotos(true);
	}
	return result;
}

void SendVenue(Api::SendAction action, MTPInputMedia venue) {
	const auto history = action.history;
	const auto peer = history->peer;
	const auto session = &history->session();
	const auto api = &session->api();
	action.clearDraft = false;
	action.generateLocal = false;

	const auto reply = session->data().message(action.replyTo.messageId);
	if (!action.options.scheduled
		&& !action.options.shortcutId
		&& reply
		&& reply->isEphemeral()) {
		api->sendAction(action);
		(void)session->ephemeralMessages().sendSimpleMedia(
			history,
			action.replyTo,
			venue);
		api->finishForwarding(action);
		return;
	}
	if (action.replyTo.messageId
		&& !IsServerMsgId(action.replyTo.messageId.msg)
		&& !reply) {
		action.replyTo = {
			.messageId = (action.replyTo.topicRootId
				? FullMsgId(peer->id, action.replyTo.topicRootId)
				: FullMsgId()),
			.topicRootId = action.replyTo.topicRootId,
			.monoforumPeerId = action.replyTo.monoforumPeerId,
		};
	}

	auto starsPaid = 0;
	auto flags = Api::PrepareSendMedia(session, action, starsPaid);
	if (action.options.invertCaption) {
		flags |= MTPmessages_SendMedia::Flag::f_invert_media;
	}
	const auto randomId = base::RandomValue<uint64>();
	const auto sendAs = action.options.sendAs;
	history->owner().histories().sendPreparedMessage(
		history,
		action.replyTo,
		randomId,
		Data::Histories::PrepareMessage<MTPmessages_SendMedia>(
			MTP_flags(flags),
			peer->input(),
			Data::Histories::ReplyToPlaceholder(),
			std::move(venue),
			MTPstring(),
			MTP_long(randomId),
			MTPReplyMarkup(),
			MTPvector<MTPMessageEntity>(),
			MTP_int(action.options.scheduled),
			MTP_int(action.options.scheduleRepeatPeriod),
			(sendAs ? sendAs->input() : MTP_inputPeerEmpty()),
			Data::ShortcutIdToMTP(session, action.options.shortcutId),
			MTP_long(action.options.effectId),
			MTP_long(starsPaid),
			Api::SuggestToMTP(action.options.suggest)
		), [](const MTPUpdates &, const MTP::Response &) {
		}, [=](const MTP::Error &error, const MTP::Response &) {
			api->sendMessageFail(error, peer, randomId);
		});
	api->finishForwarding(action);
}

int PhotoJpegQuality(int quality) {
	return PhotoQuality() ? 94 : quality;
}

} // namespace Tele
