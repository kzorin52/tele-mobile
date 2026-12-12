#include "tele/tele_merge_messages.h"

#include "api/api_common.h"
#include "api/api_editing.h"
#include "apiwrap.h"
#include "base/unixtime.h"
#include "boxes/abstract_box.h"
#include "data/components/ephemeral_messages.h"
#include "data/data_channel.h"
#include "data/data_chat_participant_status.h"
#include "data/data_drafts.h"
#include "data/data_forum_topic.h"
#include "data/data_media_types.h"
#include "data/data_peer.h"
#include "data/data_premium_limits.h"
#include "data/data_session.h"
#include "data/data_user.h"
#include "history/history.h"
#include "history/history_item.h"
#include "history/history_item_components.h"
#include "lang/lang_keys.h"
#include "main/main_session.h"
#include "main/session/send_as_peers.h"
#include "menu/menu_send_details.h"
#include "storage/storage_account.h"
#include "tele/secret/secret_chats.h"
#include "tele/tele_changelog_chat.h"
#include "tele/tele_ghost.h"
#include "tele/tele_links.h"
#include "tele/tele_lowercase.h"
#include "tele/tele_options.h"
#include "tele/tele_recent_emoji.h"
#include "tele/tele_username_aliases.h"
#include "ui/boxes/single_choice_box.h"
#include "ui/item_text_options.h"
#include "ui/layers/generic_box.h"
#include "ui/layers/show.h"
#include "ui/text/text_entity.h"
#include "ui/text/text_utilities.h"
#include "ui/widgets/fields/input_field.h"
#include "ui/widgets/popup_menu.h"
#include "styles/style_layers.h"
#include "styles/style_menu_icons.h"
#include "styles/style_widgets.h"

namespace Tele {
namespace {

constexpr auto kMaxSeparator = 64;

struct Part {
	Api::MessageToSend message;
	TextWithEntities text;
	QString separator;
};

// A chat, or a topic / thread inside it.
using ThreadKey = std::pair<not_null<History*>, MsgId>;

// Sends in a thread while an edit of its last message is in flight.
struct Chain {
	FullMsgId itemId;
	std::vector<Part> sending; // Merged by the edit in flight.
	std::vector<Part> queued; // To merge once it's done.
	std::vector<Part> after; // To send as usual once it's settled.
	int length = 0;
};

int Resending = 0;

class State final {
public:
	explicit State(not_null<Main::Session*> session);
	~State();

	[[nodiscard]] static not_null<State*> For(
		not_null<Main::Session*> session);

	base::flat_map<FullMsgId, TimeId> lastPart;
	base::flat_map<ThreadKey, Chain> chains;

private:
	[[nodiscard]] static base::flat_map<
		not_null<Main::Session*>,
		not_null<State*>> &Registry();

	const not_null<Main::Session*> _session;

};

State::State(not_null<Main::Session*> session)
: _session(session) {
	Registry().emplace(session, this);
}

State::~State() {
	Registry().remove(_session);
}

base::flat_map<
		not_null<Main::Session*>,
		not_null<State*>> &State::Registry() {
	static auto result = base::flat_map<
		not_null<Main::Session*>,
		not_null<State*>>();
	return result;
}

not_null<State*> State::For(not_null<Main::Session*> session) {
	const auto &registry = Registry();
	const auto i = registry.find(session);
	if (i != end(registry)) {
		return i->second;
	}
	return session->lifetime().make_state<State>(session);
}

[[nodiscard]] QString CurrentSeparator() {
	const auto separator = MergeSeparator();
	if (separator == u"newline"_q) {
		return u"\n"_q;
	} else if (separator == u"space"_q) {
		return u" "_q;
	} else if (separator == u"custom"_q) {
		return NormalizeMergeSeparator(MergeCustomSeparator());
	}
	return u"\n\n"_q;
}

[[nodiscard]] TimeId WindowSeconds() {
	return TimeId(MergeWindow().toInt());
}

[[nodiscard]] bool Ghosted(not_null<PeerData*> peer) {
	switch (ChatGhostOverride(peer)) {
	case GhostOverride::Always: return true;
	case GhostOverride::Never: return false;
	case GhostOverride::Default: break;
	}
	return Ghost();
}

[[nodiscard]] bool PeerAllowed(not_null<PeerData*> peer) {
	if (Secret::IsSecretPeer(peer)
		|| IsChangelogPeer(peer)
		|| peer->isMonoforum()
		|| peer->isServiceUser()
		|| peer->isRepliesChat()
		|| peer->isVerifyCodes()
		|| peer->starsPerMessageChecked()
		|| (GhostSchedule() && !peer->isSelf() && Ghosted(peer))) {
		return false;
	} else if (const auto user = peer->asUser()) {
		return !user->isBot();
	} else if (peer->isChat()) {
		return true;
	} else if (const auto channel = peer->asChannel()) {
		return channel->isMegagroup();
	}
	return false;
}

// Your sent text message that can still take more text.
[[nodiscard]] bool ItemAllowed(not_null<HistoryItem*> item) {
	const auto media = item->media();
	return item->out()
		&& item->isRegular()
		&& !item->isSending()
		&& !item->hasFailed()
		&& !item->isService()
		&& !item->isScheduled()
		&& item->allowsEdit(base::unixtime::now())
		&& (!media || media->webpage())
		&& !item->richPage()
		&& !item->Has<HistoryMessageForwarded>()
		&& !item->Has<HistoryMessageVia>()
		&& !item->inlineReplyMarkup()
		&& !item->originalText().text.isEmpty()
		&& (item->computeSuggestionActions() == SuggestionActions::None);
}

[[nodiscard]] Data::ForumTopic *ResolveTopic(
		not_null<History*> history,
		MsgId topicRootId) {
	return history->peer->forumTopicFor(topicRootId
		? topicRootId
		: Data::ForumTopic::kGeneralId);
}

// The last message of the chat or topic, if you can still add to it.
[[nodiscard]] HistoryItem *FindLast(
		not_null<History*> history,
		MsgId topicRootId) {
	const auto peer = history->peer;
	if (!PeerAllowed(peer)) {
		return nullptr;
	}
	auto last = (HistoryItem*)nullptr;
	if (peer->isForum()) {
		const auto topic = ResolveTopic(history, topicRootId);
		if (!topic
			|| !topic->lastMessageKnown()
			|| !Data::CanSendTexts(topic)) {
			return nullptr;
		}
		last = topic->lastMessage();
	} else {
		if (topicRootId
			|| !history->lastMessageKnown()
			|| !Data::CanSendTexts(peer)) {
			return nullptr;
		}
		last = history->lastMessage();
	}
	return (last && last->history() == history && ItemAllowed(last))
		? last
		: nullptr;
}

[[nodiscard]] bool WithinWindow(
		not_null<State*> state,
		not_null<HistoryItem*> item) {
	const auto i = state->lastPart.find(item->fullId());
	const auto from = (i != end(state->lastPart))
		? std::max(i->second, item->date())
		: item->date();
	return (base::unixtime::now() - from) <= WindowSeconds();
}

[[nodiscard]] bool MessageAllowed(const Api::MessageToSend &message) {
	const auto &action = message.action;
	const auto &options = action.options;
	const auto &replyTo = action.replyTo;
	const auto history = action.history;
	const auto peer = history->peer;
	if (!options.teleMerge
		|| options.teleNoMerge
		|| options.scheduled
		|| options.scheduleRepeatPeriod
		|| options.shortcutId
		|| options.effectId
		|| options.silent
		|| options.price
		|| options.starsApproved
		|| options.ttlSeconds
		|| options.welcomeTemplate
		|| options.invertCaption
		|| options.hideViaBot
		|| options.mediaSpoiler
		|| options.handleSupportSwitch
		|| options.stakeNanoTon
		|| !options.stakeSeedHash.isEmpty()
		|| options.suggest
		|| action.replaceMediaOf) {
		return false;
	}
	if (replyTo.topicRootId && !peer->isForum()) {
		return false;
	}
	const auto topicRoot = replyTo.topicRootId
		&& (replyTo.messageId == FullMsgId(peer->id, replyTo.topicRootId))
		&& !(replyTo.storyId && replyTo.storyId.peer);
	if ((replyTo.replying() && !topicRoot)
		|| replyTo.monoforumPeerId
		|| !replyTo.quote.empty()
		|| replyTo.todoItemId
		|| !replyTo.pollOption.isEmpty()
		|| replyTo.richQuote) {
		return false;
	}
	if (!message.webPage.url.isEmpty() && !message.webPage.removed) {
		return false;
	}
	const auto &text = message.textWithTags.text;
	if (text.trimmed().isEmpty() || text.trimmed().startsWith('/')) {
		return false;
	}
	const auto forward = history->resolveForwardDraft(
		history->forwardDraft(replyTo.topicRootId, replyTo.monoforumPeerId));
	if (!forward.items.empty()) {
		return false;
	}
	return !history->session().ephemeralMessages().wouldSend(message);
}

[[nodiscard]] TextWithEntities PrepareText(
		not_null<History*> history,
		const TextWithTags &textWithTags) {
	auto result = TextWithEntities{
		textWithTags.text,
		TextUtilities::ConvertTextTagsToEntities(textWithTags.tags),
	};
	const auto flags = Ui::ItemTextOptions(
		history,
		history->session().user()).flags;
	TextUtilities::PrepareForSending(result, flags);
	PrepareSentLinks(result);
	ReplaceUsernameAliases(history, result);
	TextUtilities::Trim(result);
	return result;
}

[[nodiscard]] int MessageLengthLimit(not_null<Main::Session*> session) {
	return Data::PremiumLimits(session).messageLengthCurrent();
}

[[nodiscard]] ThreadKey KeyFor(const Api::MessageToSend &message) {
	const auto history = message.action.history;
	const auto root = message.action.replyTo.topicRootId;
	return {
		history,
		(history->peer->isForum()
			? (root ? root : MsgId(Data::ForumTopic::kGeneralId))
			: root),
	};
}

[[nodiscard]] not_null<PeerData*> Author(const Api::MessageToSend &message) {
	const auto peer = message.action.history->peer;
	if (const auto sendAs = message.action.options.sendAs) {
		return not_null<PeerData*>(sendAs);
	}
	return peer->amAnonymous()
		? peer
		: not_null<PeerData*>(peer->session().user());
}

// Text that goes into the chat now, so it has to wait behind an edit.
[[nodiscard]] bool Defers(const Api::MessageToSend &message) {
	const auto &action = message.action;
	return !message.textWithTags.text.trimmed().isEmpty()
		&& !action.options.scheduled
		&& !action.options.shortcutId
		&& !action.options.welcomeTemplate
		&& !action.replaceMediaOf
		&& !action.history->session().ephemeralMessages().wouldSend(message);
}

// The message to add this one to, with everything checked but the length.
[[nodiscard]] HistoryItem *Target(
		not_null<State*> state,
		const Api::MessageToSend &message,
		const ThreadKey &key) {
	if (!MessageAllowed(message)) {
		return nullptr;
	}
	const auto item = FindLast(key.first, key.second);
	return (item
		&& (item->from() == Author(message))
		&& WithinWindow(state, item))
		? item
		: nullptr;
}

void SendNormally(std::vector<Part> parts) {
	++Resending;
	for (auto &part : parts) {
		auto message = std::move(part.message);
		message.action.options.teleNoMerge = true;
		message.action.clearDraft = false;
		message.action.history->session().api().sendMessage(
			std::move(message));
	}
	--Resending;
}

void StartEdit(
	not_null<Main::Session*> session,
	const ThreadKey &key,
	const TextWithEntities &text);

void EditDone(not_null<Main::Session*> session, const ThreadKey &key) {
	const auto state = State::For(session);
	const auto i = state->chains.find(key);
	if (i == end(state->chains)) {
		return;
	}
	auto &chain = i->second;
	for (const auto &part : base::take(chain.sending)) {
		const auto history = part.message.action.history;
		CountSentEmoji(history, part.message.textWithTags);
		session->local().saveRecentSentHashtags(
			part.message.textWithTags.text);
	}
	const auto item = chain.queued.empty()
		? nullptr
		: session->data().message(chain.itemId);
	if (item && (FindLast(key.first, key.second) == item)) {
		auto text = item->originalText();
		for (const auto &part : chain.queued) {
			text.append(part.separator);
			text.append(part.text);
		}
		if (text.text.size() <= MessageLengthLimit(session)) {
			chain.sending = base::take(chain.queued);
			chain.length = int(text.text.size());
			StartEdit(session, key, text);
			return;
		}
	}
	auto parts = base::take(chain.queued);
	for (auto &part : base::take(chain.after)) {
		parts.push_back(std::move(part));
	}
	state->chains.erase(i);
	SendNormally(std::move(parts));
}

void EditFailed(not_null<Main::Session*> session, const ThreadKey &key) {
	const auto state = State::For(session);
	const auto i = state->chains.find(key);
	if (i == end(state->chains)) {
		return;
	}
	auto &chain = i->second;
	auto parts = base::take(chain.sending);
	for (auto &part : base::take(chain.queued)) {
		parts.push_back(std::move(part));
	}
	for (auto &part : base::take(chain.after)) {
		parts.push_back(std::move(part));
	}
	state->chains.erase(i);
	SendNormally(std::move(parts));
}

void StartEdit(
		not_null<Main::Session*> session,
		const ThreadKey &key,
		const TextWithEntities &text) {
	const auto state = State::For(session);
	const auto i = state->chains.find(key);
	const auto item = (i != end(state->chains))
		? session->data().message(i->second.itemId)
		: nullptr;
	if (!item) {
		EditFailed(session, key);
		return;
	}
	const auto media = item->media();
	const auto webpage = (!media || !media->webpage())
		? Data::WebPageDraft{ .removed = true }
		: Data::WebPageDraft::FromItem(item);
	auto options = Api::SendOptions();
	options.invertCaption = item->invertMedia();
	const auto weak = base::make_weak(session);
	Api::EditTextMessage(
		item,
		text,
		webpage,
		options,
		[=](mtpRequestId) {
			if (const auto strong = weak.get()) {
				EditDone(strong, key);
			}
		},
		[=](const QString &, mtpRequestId) {
			if (const auto strong = weak.get()) {
				EditFailed(strong, key);
			}
		},
		false);
}

void ClearDraft(const Api::MessageToSend &message) {
	const auto &action = message.action;
	if (action.clearDraft) {
		action.history->clearCloudDraft(
			action.replyTo.topicRootId,
			action.replyTo.monoforumPeerId);
	}
}

void AfterMerge(const Api::MessageToSend &message) {
	ClearDraft(message);
	message.action.history->session().api().sendAction(message.action);
}

void CustomSeparatorBox(not_null<Ui::GenericBox*> box) {
	box->setTitle(rpl::single(Lower(u"Custom separator"_q)));
	const auto field = box->addRow(object_ptr<Ui::InputField>(
		box,
		st::defaultInputField,
		Ui::InputField::Mode::MultiLine,
		rpl::single(Lower(u"Separator"_q)),
		MergeCustomSeparator()));
	field->setMaxLength(kMaxSeparator);
	const auto save = [=] {
		SetMergeCustomSeparator(
			NormalizeMergeSeparator(field->getLastText()));
		SetMergeSeparator(u"custom"_q);
		box->closeBox();
	};
	field->submits(
	) | rpl::on_next([=](Qt::KeyboardModifiers) {
		save();
	}, field->lifetime());
	box->setFocusCallback([=] {
		field->setFocusFast();
		field->selectAll();
	});
	box->addButton(tr::lng_settings_save(), save);
	box->addButton(tr::lng_cancel(), [=] {
		box->closeBox();
	});
}

} // namespace

bool MergeResending() {
	return (Resending > 0);
}

bool WouldMerge(const Api::MessageToSend &message) {
	if (!MergeMessages()) {
		return false;
	}
	const auto history = message.action.history;
	const auto state = State::For(&history->session());
	const auto key = KeyFor(message);
	if (state->chains.contains(key)) {
		return Defers(message);
	}
	const auto item = Target(state, message, key);
	if (!item) {
		return false;
	}
	const auto text = PrepareText(history, message.textWithTags);
	const auto length = item->originalText().text.size()
		+ CurrentSeparator().size()
		+ text.text.size();
	return !text.text.isEmpty()
		&& (length <= MessageLengthLimit(&history->session()));
}

bool MergeIntoLastMessage(const Api::MessageToSend &message) {
	if (!MergeMessages()) {
		return false;
	}
	const auto history = message.action.history;
	const auto session = &history->session();
	const auto state = State::For(session);
	const auto key = KeyFor(message);
	const auto limit = MessageLengthLimit(session);
	const auto separator = CurrentSeparator();
	const auto i = state->chains.find(key);
	if (i != end(state->chains)) {
		// An edit in this thread is in flight: everything waits behind it.
		if (!Defers(message)) {
			return false;
		}
		auto &chain = i->second;
		const auto item = chain.after.empty()
			? Target(state, message, key)
			: nullptr;
		auto text = item
			? PrepareText(history, message.textWithTags)
			: TextWithEntities();
		const auto length = chain.length
			+ int(separator.size())
			+ int(text.text.size());
		if (item
			&& (item->fullId() == chain.itemId)
			&& !text.text.isEmpty()
			&& (length <= limit)) {
			chain.length = length;
			chain.queued.push_back(Part{
				.message = message,
				.text = std::move(text),
				.separator = separator,
			});
			state->lastPart[chain.itemId] = base::unixtime::now();
			AfterMerge(message);
		} else {
			chain.after.push_back(Part{ .message = message });
			ClearDraft(message);
		}
		return true;
	}
	const auto item = Target(state, message, key);
	if (!item) {
		return false;
	}
	auto text = PrepareText(history, message.textWithTags);
	auto combined = item->originalText();
	combined.append(separator);
	combined.append(text);
	if (text.text.isEmpty() || combined.text.size() > limit) {
		return false;
	}
	const auto itemId = item->fullId();
	auto chain = Chain{
		.itemId = itemId,
		.length = int(combined.text.size()),
	};
	chain.sending.push_back(Part{
		.message = message,
		.text = std::move(text),
		.separator = separator,
	});
	state->chains.emplace(key, std::move(chain));
	state->lastPart[itemId] = base::unixtime::now();
	AfterMerge(message);
	StartEdit(session, key, combined);
	return true;
}

void MergeMenu(
		History *history,
		MsgId topicRootId,
		SendMenu::Details &details) {
	using Type = SendMenu::Type;
	if (!history
		|| !MergeMessages()
		|| ((details.type != Type::Scheduled)
			&& (details.type != Type::ScheduledToUser)
			&& (details.type != Type::Reminder))) {
		return;
	}
	const auto peer = history->peer;
	const auto root = peer->isForum()
		? (topicRootId ? topicRootId : MsgId(Data::ForumTopic::kGeneralId))
		: topicRootId;
	const auto item = FindLast(history, root);
	const auto author = history->session().sendAsPeers().resolveChosen(peer);
	details.teleNoMerge = item
		&& (item->from() == author)
		&& WithinWindow(State::For(&history->session()), item);
}

void AddSendAsNewMessage(
		not_null<Ui::PopupMenu*> menu,
		const SendMenu::Details &details,
		Fn<void(Api::SendOptions)> send) {
	if (!details.teleNoMerge || !MergeMessages()) {
		return;
	}
	menu->addAction(Lower(u"Send as new message"_q), [=] {
		auto options = Api::SendOptions();
		options.teleNoMerge = true;
		send(options);
	}, &st::menuIconAsMessages);
}

QString NormalizeMergeSeparator(const QString &value) {
	return value.left(kMaxSeparator);
}

QString MergeSeparatorLabel(const QString &separator, const QString &custom) {
	if (separator == u"newline"_q) {
		return Lower(u"New line"_q);
	} else if (separator == u"space"_q) {
		return Lower(u"Space"_q);
	} else if (separator == u"custom"_q) {
		auto shown = NormalizeMergeSeparator(custom);
		shown.replace('\n', ' ');
		return shown.trimmed().isEmpty()
			? Lower(u"Custom"_q)
			: (QChar(0x201C) + shown + QChar(0x201D));
	}
	return Lower(u"Blank line"_q);
}

void MergeSeparatorBox(not_null<Ui::GenericBox*> box) {
	static const auto values = std::vector<QString>{
		u"blank"_q,
		u"newline"_q,
		u"space"_q,
		u"custom"_q,
	};
	const auto options = std::vector<QString>{
		Lower(u"Blank line"_q),
		Lower(u"New line"_q),
		Lower(u"Space"_q),
		Lower(u"Custom"_q),
	};
	const auto current = ranges::find(values, MergeSeparator());
	const auto show = box->uiShow();
	const auto custom = [=] {
		crl::on_main([=] {
			show->showBox(Box(CustomSeparatorBox));
		});
	};
	SingleChoiceBox(box, {
		.title = rpl::single(Lower(u"Separator"_q)),
		.options = options,
		.initialSelection = (current != end(values))
			? int(current - begin(values))
			: 0,
		.callback = [=](int index) {
			if (values[index] == u"custom"_q) {
				custom();
			} else {
				SetMergeSeparator(values[index]);
			}
		},
	});
	if (MergeSeparator() == u"custom"_q) {
		// Choosing the selected radio again does nothing.
		box->addLeftButton(rpl::single(Lower(u"Change"_q)), [=] {
			custom();
			box->closeBox();
		});
	}
}

} // namespace Tele
