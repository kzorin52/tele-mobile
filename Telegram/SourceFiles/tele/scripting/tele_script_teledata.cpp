#include "tele/scripting/tele_script_teledata.h"

#include "api/api_text_entities.h"
#include "apiwrap.h"
#include "base/call_delayed.h"
#include "data/data_chat_filters.h"
#include "data/data_peer.h"
#include "data/data_session.h"
#include "history/history.h"
#include "history/history_item.h"
#include "main/main_session.h"
#include "tele/scripting/tele_script_instance.h"
#include "tele/scripting/tele_script_messages.h"
#include "tele/scripting/tele_script_native.h"
#include "tele/scripting/tele_script_tl.h"
#include "tele/tele_bookmarks.h"
#include "tele/tele_deleted.h"
#include "tele/tele_edit_history.h"
#include "tele/tele_hidden_words.h"
#include "tele/tele_local_folders.h"
#include "tele/tele_local_pins.h"
#include "tele/tele_options.h"
#include "tele/tele_unsorted_folder.h"

#include <crl/crl_on_main.h>

#include <array>
#include <cmath>
#include <map>
#include <set>
#include <utility>

namespace Tele::Scripting {
namespace {

constexpr auto kChannelShift = std::int64_t(1000000000000);
constexpr auto kVerdictTimeout = crl::time(2000);

enum Magic {
	kBookmarksList,
	kBookmarksAdd,
	kBookmarksRemove,
	kBookmarksOnChange,
	kOff,
	kPinsList,
	kPinsSet,
	kFoldersList,
	kFoldersSave,
	kFoldersDelete,
	kFoldersReorder,
	kHiddenWordsList,
	kHiddenWordsChange,
	kEditHistory,
	kDeletedList,
	kDeletedOnKept,
	kDeletedIntercept,
	kDeletedAnswer,
};

using Flag = Data::ChatFilter::Flag;

const auto kFolderFlags = std::array<std::pair<const char*, Flag>, 8>{ {
	{ "contacts", Flag::Contacts },
	{ "nonContacts", Flag::NonContacts },
	{ "groups", Flag::Groups },
	{ "channels", Flag::Channels },
	{ "bots", Flag::Bots },
	{ "excludeMuted", Flag::NoMuted },
	{ "excludeRead", Flag::NoRead },
	{ "excludeArchived", Flag::NoArchived },
} };

enum class ListenerKind {
	Bookmarks,
	Kept,
	Intercept,
};

struct Listener {
	const Instance *owner = nullptr;
	base::weak_ptr<Instance> instance;
	Main::Session *session = nullptr;
	ListenerKind kind = ListenerKind::Bookmarks;
	rpl::lifetime lifetime;
};

struct Verdict {
	const Instance *owner = nullptr;
	base::weak_ptr<Main::Session> session;
	FullMsgId id;
};

struct Registry {
	std::map<int, Listener> listeners;
	std::set<const Instance*> hooked;
	std::map<int, Verdict> verdicts;
	int verdictId = 0;
	bool subscribed = false;
	rpl::lifetime lifetime;
};

[[nodiscard]] Registry &Get() {
	static auto result = Registry();
	return result;
}

[[nodiscard]] std::int64_t MarkedOf(PeerId id) {
	return peerIsUser(id)
		? std::int64_t(peerToUser(id).bare)
		: peerIsChat(id)
		? -std::int64_t(peerToChat(id).bare)
		: (-kChannelShift - std::int64_t(peerToChannel(id).bare));
}

[[nodiscard]] std::optional<PeerId> PeerOf(
		JSContext *ctx,
		JSValueConst value) {
	auto id = std::int64_t();
	if (JS_IsBigInt(value)) {
		if (JS_ToBigInt64(ctx, &id, value) < 0) {
			JS_FreeValue(ctx, JS_GetException(ctx));
			return std::nullopt;
		}
	} else if (JS_IsNumber(value)) {
		auto number = 0.;
		JS_ToFloat64(ctx, &number, value);
		if (number != std::floor(number)) {
			return std::nullopt;
		}
		id = std::int64_t(number);
	} else {
		return std::nullopt;
	}
	if (id > 0) {
		return peerFromUser(UserId(std::uint64_t(id)));
	} else if (id <= -kChannelShift) {
		return peerFromChannel(ChannelId(std::uint64_t(-id - kChannelShift)));
	} else if (id < 0) {
		return peerFromChat(ChatId(std::uint64_t(-id)));
	}
	return std::nullopt;
}

[[nodiscard]] std::optional<PeerId> PeerAt(
		JSContext *ctx,
		int argc,
		JSValueConst *argv,
		int index) {
	return (argc > index) ? PeerOf(ctx, argv[index]) : std::nullopt;
}

[[nodiscard]] std::optional<MsgId> MsgIdAt(
		JSContext *ctx,
		int argc,
		JSValueConst *argv,
		int index) {
	auto number = 0.;
	if (argc <= index
		|| !JS_IsNumber(argv[index])
		|| JS_ToFloat64(ctx, &number, argv[index]) < 0
		|| number != std::floor(number)
		|| number <= 0.) {
		return std::nullopt;
	}
	return MsgId(std::int64_t(number));
}

[[nodiscard]] std::optional<FilterId> FolderAt(
		JSContext *ctx,
		int argc,
		JSValueConst *argv,
		int index) {
	if (argc <= index
		|| JS_IsUndefined(argv[index])
		|| JS_IsNull(argv[index])) {
		return FilterId();
	}
	auto number = 0.;
	if (!JS_IsNumber(argv[index])
		|| JS_ToFloat64(ctx, &number, argv[index]) < 0
		|| number != std::floor(number)
		|| number < 0.
		|| number > 2147483647.) {
		return std::nullopt;
	}
	return FilterId(std::int32_t(number));
}

[[nodiscard]] bool FolderExists(
		not_null<Main::Session*> session,
		FilterId id) {
	return ranges::contains(
		session->data().chatsFilters().list(),
		id,
		&Data::ChatFilter::id);
}

[[nodiscard]] DecodeFilter FilterFor(not_null<Instance*> instance) {
	const auto &permissions = instance->permissions();
	const auto unfiltered = permissions.any(Capability::DisableApiFiltering);
	return {
		.sensitive = !unfiltered,
		.drafts = !unfiltered
			&& !permissions.allows(Capability::AccountRead, "draft"),
	};
}

[[nodiscard]] std::string Serialized(const MTPMessage &message) {
	auto buffer = mtpBuffer();
	message.write(buffer);
	return std::string(
		reinterpret_cast<const char*>(buffer.constData()),
		buffer.size() * sizeof(mtpPrime));
}

[[nodiscard]] std::string Synthesized(
		not_null<HistoryItem*> item,
		const TextWithEntities &text,
		TimeId editDate) {
	using MessageFlag = MTPDmessage::Flag;
	const auto session = &item->history()->session();
	const auto entities = Api::EntitiesToMTP(
		session,
		text.entities,
		Api::ConvertOption::SkipLocal);
	const auto flags = MessageFlag::f_from_id
		| (item->out() ? MessageFlag::f_out : MessageFlag())
		| (item->isPost() ? MessageFlag::f_post : MessageFlag())
		| (entities.v.isEmpty() ? MessageFlag() : MessageFlag::f_entities)
		| (editDate ? MessageFlag::f_edit_date : MessageFlag());
	return Serialized(MTP_message(
		MTP_flags(flags),
		MTP_int(int(item->id.bare)),
		peerToMTP(item->from()->id),
		MTPint(),
		MTPstring(),
		peerToMTP(item->history()->peer->id),
		MTPPeer(),
		MTPMessageFwdHeader(),
		MTPlong(),
		MTPlong(),
		MTPPeer(),
		MTPMessageReplyHeader(),
		MTP_int(item->date()),
		MTP_string(text.text),
		MTPMessageMedia(),
		MTPReplyMarkup(),
		entities,
		MTPint(),
		MTPint(),
		MTPMessageReplies(),
		MTP_int(editDate),
		MTPstring(),
		MTPlong(),
		MTPMessageReactions(),
		MTPVector<MTPRestrictionReason>(),
		MTPint(),
		MTPint(),
		MTPlong(),
		MTPFactCheck(),
		MTPint(),
		MTPlong(),
		MTPSuggestedPost(),
		MTPint(),
		MTPstring(),
		MTPRichMessage()));
}

[[nodiscard]] JSValue DecodeMessage(
		JSContext *ctx,
		not_null<Instance*> instance,
		std::string_view bytes) {
	auto decoded = DecodeTl(ctx, bytes, "Message", FilterFor(instance));
	if (!decoded.error.empty()) {
		JS_FreeValue(ctx, decoded.value);
		return JS_NULL;
	}
	return decoded.value;
}

[[nodiscard]] JSValue KeptRaw(
		JSContext *ctx,
		not_null<Instance*> instance,
		not_null<HistoryItem*> item) {
	const auto session = &item->history()->session();
	const auto cached = CachedMessage(
		session,
		item->history()->peer->id,
		item->id);
	if (cached) {
		auto result = DecodeMessage(ctx, instance, *cached);
		if (!JS_IsNull(result)) {
			return result;
		}
	}
	return DecodeMessage(
		ctx,
		instance,
		Synthesized(item, item->originalText(), TimeId()));
}

[[nodiscard]] const char *RefusalCode(const QString &type) {
	return (type.contains(u"TOO_MUCH"_q) || type.startsWith(u"FLOOD"_q))
		? "quota-exceeded"
		: "forbidden";
}

void ForgetInstance(const Instance *owner) {
	auto &registry = Get();
	registry.hooked.erase(owner);
	for (auto i = begin(registry.listeners); i != end(registry.listeners);) {
		if (i->second.owner == owner) {
			i = registry.listeners.erase(i);
		} else {
			++i;
		}
	}
	for (auto i = begin(registry.verdicts); i != end(registry.verdicts);) {
		if (i->second.owner == owner) {
			i = registry.verdicts.erase(i);
		} else {
			++i;
		}
	}
}

void Discard(not_null<Main::Session*> session, FullMsgId id) {
	const auto item = session->data().message(id);
	if (!item || !IsKeptDeleted(item)) {
		return;
	}
	const auto history = item->history();
	const auto wasLast = (history->lastMessage() == item);
	const auto wasInChats = (history->chatListMessage() == item);
	UnkeepDeleted(item);
	session->data().notifyItemsAboutToBeDestroyed({ item });
	item->destroy();
	if (wasLast || wasInChats) {
		history->requestChatListMessage();
	}
}

void DispatchKept(
		not_null<Main::Session*> session,
		const std::vector<FullMsgId> &ids,
		bool own) {
	struct Target {
		base::weak_ptr<Instance> instance;
		const Instance *owner = nullptr;
		int kept = 0;
		bool intercept = false;
	};
	auto targets = std::vector<Target>();
	for (const auto &[kept, listener] : Get().listeners) {
		if (listener.session == session.get()
			&& listener.kind != ListenerKind::Bookmarks) {
			targets.push_back({
				.instance = listener.instance,
				.owner = listener.owner,
				.kept = kept,
				.intercept = (listener.kind == ListenerKind::Intercept),
			});
		}
	}
	const auto weakSession = base::make_weak(session.get());
	for (const auto &id : ids) {
		for (const auto &target : targets) {
			const auto item = session->data().message(id);
			if (!item || !IsKeptDeleted(item)) {
				break;
			} else if (!target.instance.get()) {
				continue;
			}
			auto callId = 0;
			if (target.intercept) {
				auto &registry = Get();
				callId = ++registry.verdictId;
				registry.verdicts.emplace(callId, Verdict{
					.owner = target.owner,
					.session = weakSession,
					.id = id,
				});
				base::call_delayed(kVerdictTimeout, [=] {
					Get().verdicts.erase(callId);
				});
			}
			const auto weak = target.instance;
			CallKept(weak, target.kept, [=](JSContext *ctx) {
				const auto strong = weak.get();
				const auto alive = weakSession.get();
				const auto found = alive ? alive->data().message(id) : nullptr;
				auto payload = JS_NewObject(ctx);
				JS_SetPropertyStr(
					ctx,
					payload,
					"chatId",
					JS_NewBigInt64(ctx, MarkedOf(id.peer)));
				JS_SetPropertyStr(ctx, payload, "own", JS_NewBool(ctx, own));
				JS_SetPropertyStr(
					ctx,
					payload,
					"callId",
					JS_NewInt32(ctx, callId));
				JS_SetPropertyStr(
					ctx,
					payload,
					"raw",
					(strong && found) ? KeptRaw(ctx, strong, found) : JS_NULL);
				return payload;
			}, target.intercept
				? u"tg.tele.deleted.interceptKeep"_q
				: u"tg.tele.deleted.onKept"_q);
		}
	}
}

void EnsureKeptSubscription() {
	auto &registry = Get();
	if (registry.subscribed) {
		return;
	}
	registry.subscribed = true;
	KeptDeletedAdded(
	) | rpl::on_next([](const KeptDeletedEvent &event) {
		const auto &listeners = Get().listeners;
		const auto wanted = ranges::any_of(listeners, [](const auto &pair) {
			return pair.second.kind != ListenerKind::Bookmarks;
		});
		if (!wanted || event.items.empty()) {
			return;
		}
		const auto session = not_null<Main::Session*>(
			&event.items.front()->history()->session());
		auto ids = std::vector<FullMsgId>();
		ids.reserve(event.items.size());
		for (const auto &item : event.items) {
			ids.push_back(item->fullId());
		}
		const auto own = event.own;
		crl::on_main(session.get(), [=] {
			DispatchKept(session, ids, own);
		});
	}, registry.lifetime);
}

[[nodiscard]] JSValue AddListener(
		JSContext *ctx,
		not_null<Instance*> instance,
		int argc,
		JSValueConst *argv,
		ListenerKind kind,
		const char *what) {
	if (argc < 1 || !JS_IsFunction(ctx, argv[0])) {
		return JS_ThrowTypeError(ctx, "%s(callback)", what);
	}
	const auto id = KeepFunction(instance, argv[0]);
	if (!id) {
		return JS_ThrowInternalError(ctx, "the script was stopped");
	}
	auto &registry = Get();
	const auto raw = instance.get();
	if (!registry.hooked.contains(raw)) {
		registry.hooked.insert(raw);
		ScriptLifetime(instance).add([=] {
			ForgetInstance(raw);
		});
	}
	auto &listener = registry.listeners[id];
	listener.owner = raw;
	listener.instance = base::make_weak(raw);
	listener.session = instance->session();
	listener.kind = kind;
	if (kind == ListenerKind::Bookmarks) {
		const auto weak = listener.instance;
		BookmarksChanges(
		) | rpl::on_next([=] {
			crl::on_main(weak, [=] {
				CallKept(weak, id, [](JSContext*) {
					return JS_UNDEFINED;
				}, u"tg.tele.bookmarks.onChange"_q);
			});
		}, listener.lifetime);
	} else {
		EnsureKeptSubscription();
	}
	return JS_NewInt32(ctx, id);
}

JSValue RemoveListener(
		JSContext *ctx,
		not_null<Instance*> instance,
		int argc,
		JSValueConst *argv) {
	auto id = std::int32_t();
	if (argc < 1 || JS_ToInt32(ctx, &id, argv[0]) < 0) {
		return JS_ThrowTypeError(ctx, "needs a listener id");
	}
	auto &listeners = Get().listeners;
	const auto i = listeners.find(id);
	if (i != end(listeners) && i->second.owner == instance.get()) {
		listeners.erase(i);
		ForgetKept(base::make_weak(instance.get()), id);
	}
	return JS_UNDEFINED;
}

[[nodiscard]] JSValue ChatsArray(
		JSContext *ctx,
		const std::vector<PeerId> &ids) {
	auto result = JS_NewArray(ctx);
	auto index = uint32_t();
	for (const auto id : ids) {
		JS_SetPropertyUint32(
			ctx,
			result,
			index++,
			JS_NewBigInt64(ctx, MarkedOf(id)));
	}
	return result;
}

JSValue BookmarksList(JSContext *ctx) {
	const auto instance = Permitted(
		ctx,
		Capability::AccountRead,
		"messages",
		"tg.tele.bookmarks.list");
	if (!instance) {
		return JS_EXCEPTION;
	}
	auto result = JS_NewArray(ctx);
	auto index = uint32_t();
	for (const auto &bookmark : AllBookmarks(instance->session())) {
		auto item = JS_NewObject(ctx);
		JS_SetPropertyStr(
			ctx,
			item,
			"chatId",
			JS_NewBigInt64(ctx, MarkedOf(bookmark.id.peer)));
		JS_SetPropertyStr(
			ctx,
			item,
			"messageId",
			JS_NewInt64(ctx, bookmark.id.msg.bare));
		JS_SetPropertyStr(
			ctx,
			item,
			"topicId",
			(bookmark.topicRootId.bare
				? JS_NewInt64(ctx, bookmark.topicRootId.bare)
				: JS_NULL));
		JS_SetPropertyStr(ctx, item, "name", NewString(ctx, bookmark.name));
		JS_SetPropertyStr(
			ctx,
			item,
			"preview",
			NewString(ctx, bookmark.preview));
		JS_SetPropertyStr(ctx, item, "date", JS_NewInt64(ctx, bookmark.date));
		JS_SetPropertyUint32(ctx, result, index++, item);
	}
	return result;
}

JSValue BookmarksAdd(JSContext *ctx, int argc, JSValueConst *argv) {
	const auto instance = Permitted(
		ctx,
		Capability::Options,
		{},
		"tg.tele.bookmarks.add");
	if (!instance) {
		return JS_EXCEPTION;
	}
	const auto session = instance->session();
	const auto peerId = PeerAt(ctx, argc, argv, 0);
	const auto msgId = MsgIdAt(ctx, argc, argv, 1);
	const auto peer = peerId ? session->data().peerLoaded(*peerId) : nullptr;
	if (!peer || !msgId) {
		return JS_ThrowTypeError(
			ctx,
			"tg.tele.bookmarks.add needs a chat in tele's cache and a "
			"message id");
	} else if (!MessageBookmarks()) {
		return ThrowTeleError(
			ctx,
			"unsupported",
			u"tg.tele.bookmarks.add: bookmarks are off in tele's settings"_q);
	}
	const auto name = (argc > 2 && JS_IsString(argv[2]))
		? FromStd(ToStd(ctx, argv[2]))
		: QString();
	auto created = NewPending(ctx);
	if (JS_IsException(created.second)) {
		return created.second;
	}
	const auto pending = created.first;
	const auto id = FullMsgId(peer->id, *msgId);
	const auto add = [=] {
		const auto item = session->data().message(id);
		if (!item) {
			Reject(
				pending,
				"not-found",
				u"tg.tele.bookmarks.add: no message %1 in that chat"_q.arg(
					id.msg.bare));
		} else if (!AddBookmark(item, name)) {
			Reject(
				pending,
				"unsupported",
				u"tg.tele.bookmarks.add: this message can't be bookmarked"_q);
		} else {
			Resolve(pending, [](JSContext*) {
				return JS_UNDEFINED;
			});
		}
	};
	if (session->data().message(id)) {
		add();
	} else {
		session->api().requestMessageData(
			peer,
			id.msg,
			crl::guard(session.get(), add));
	}
	return created.second;
}

JSValue BookmarksRemove(JSContext *ctx, int argc, JSValueConst *argv) {
	const auto instance = Permitted(
		ctx,
		Capability::Options,
		{},
		"tg.tele.bookmarks.remove");
	if (!instance) {
		return JS_EXCEPTION;
	}
	const auto peerId = PeerAt(ctx, argc, argv, 0);
	const auto msgId = MsgIdAt(ctx, argc, argv, 1);
	if (!peerId || !msgId) {
		return JS_ThrowTypeError(
			ctx,
			"tg.tele.bookmarks.remove needs a chat and a message id");
	}
	const auto session = instance->session();
	const auto id = FullMsgId(*peerId, *msgId);
	const auto had = ranges::contains(
		AllBookmarks(session),
		id,
		&Bookmark::id);
	if (had) {
		RemoveBookmark(session, id);
	}
	return JS_NewBool(ctx, had);
}

JSValue PinsList(JSContext *ctx, int argc, JSValueConst *argv) {
	const auto instance = Permitted(
		ctx,
		Capability::AccountRead,
		"dialogs",
		"tg.tele.pins.list");
	if (!instance) {
		return JS_EXCEPTION;
	}
	const auto session = instance->session();
	const auto folder = FolderAt(ctx, argc, argv, 0);
	if (!folder || (*folder && !FolderExists(session, *folder))) {
		return JS_ThrowTypeError(
			ctx,
			"tg.tele.pins.list: folder is a folder id from "
			"tg.tele.folders.list() or 0");
	}
	return ChatsArray(ctx, LocalPinnedChats(session, *folder));
}

JSValue PinsSet(JSContext *ctx, int argc, JSValueConst *argv) {
	const auto pinned = (argc > 2) && JS_ToBool(ctx, argv[2]) > 0;
	const auto what = pinned ? "tg.tele.pins.pin" : "tg.tele.pins.unpin";
	const auto instance = Permitted(ctx, Capability::Options, {}, what);
	if (!instance) {
		return JS_EXCEPTION;
	}
	const auto session = instance->session();
	const auto peerId = PeerAt(ctx, argc, argv, 0);
	const auto peer = peerId ? session->data().peerLoaded(*peerId) : nullptr;
	const auto folder = FolderAt(ctx, argc, argv, 1);
	if (!peer) {
		return JS_ThrowTypeError(ctx, "%s needs a chat in tele's cache", what);
	} else if (!folder || (*folder && !FolderExists(session, *folder))) {
		return JS_ThrowTypeError(
			ctx,
			"%s: folder is a folder id from tg.tele.folders.list() or 0",
			what);
	} else if (!LocalPins()) {
		return ThrowTeleError(
			ctx,
			"unsupported",
			u"%1: local pins are off in tele's settings"_q.arg(
				QString::fromLatin1(what)));
	}
	const auto history = session->data().history(peer);
	if (!SetLocalPin(history, *folder, pinned)) {
		return ThrowTeleError(
			ctx,
			"unsupported",
			u"%1: tele can't pin this chat in that list"_q.arg(
				QString::fromLatin1(what)));
	}
	return JS_UNDEFINED;
}

JSValue FoldersList(JSContext *ctx) {
	const auto instance = Instance::From(ctx);
	if (!instance) {
		return JS_ThrowInternalError(ctx, "the script was stopped");
	}
	const auto chats = instance->permissions().allows(
		Capability::AccountRead,
		"dialogs");
	auto result = JS_NewArray(ctx);
	auto index = uint32_t();
	const auto marked = [&](const auto &histories, const auto &skip) {
		auto ids = std::vector<PeerId>();
		for (const auto &history : histories) {
			if (!ranges::contains(skip, history)) {
				ids.push_back(history->peer->id);
			}
		}
		return ChatsArray(ctx, ids);
	};
	const auto none = std::vector<not_null<History*>>();
	for (const auto &filter : instance->session()->data().chatsFilters().list()) {
		const auto id = filter.id();
		if (!id) {
			continue;
		}
		auto item = JS_NewObject(ctx);
		JS_SetPropertyStr(ctx, item, "id", JS_NewInt32(ctx, id));
		JS_SetPropertyStr(
			ctx,
			item,
			"title",
			NewString(ctx, filter.titleText().text));
		JS_SetPropertyStr(
			ctx,
			item,
			"emoji",
			NewString(ctx, filter.iconEmoji()));
		const auto color = filter.colorIndex();
		JS_SetPropertyStr(
			ctx,
			item,
			"color",
			color ? JS_NewInt32(ctx, *color) : JS_NULL);
		auto flags = JS_NewObject(ctx);
		for (const auto &[name, flag] : kFolderFlags) {
			JS_SetPropertyStr(
				ctx,
				flags,
				name,
				JS_NewBool(ctx, bool(filter.flags() & flag)));
		}
		JS_SetPropertyStr(ctx, item, "flags", flags);
		JS_SetPropertyStr(
			ctx,
			item,
			"shared",
			JS_NewBool(ctx, filter.chatlist()));
		JS_SetPropertyStr(
			ctx,
			item,
			"local",
			JS_NewBool(ctx, IsLocalFolder(id)));
		if (chats) {
			JS_SetPropertyStr(
				ctx,
				item,
				"include",
				marked(filter.always(), filter.pinned()));
			JS_SetPropertyStr(
				ctx,
				item,
				"exclude",
				marked(filter.never(), none));
			JS_SetPropertyStr(
				ctx,
				item,
				"pinned",
				marked(filter.pinned(), none));
		}
		JS_SetPropertyUint32(ctx, result, index++, item);
	}
	return result;
}

enum class Parsed {
	Missing,
	Done,
	Bad,
};

[[nodiscard]] Parsed HistoriesProperty(
		JSContext *ctx,
		JSValueConst object,
		const char *name,
		not_null<Data::Session*> owner,
		std::vector<not_null<History*>> &result) {
	auto value = JS_GetPropertyStr(ctx, object, name);
	if (JS_IsUndefined(value)) {
		return Parsed::Missing;
	}
	auto length = std::int64_t();
	if (!JS_IsArray(value) || JS_GetLength(ctx, value, &length) < 0) {
		JS_FreeValue(ctx, value);
		return Parsed::Bad;
	}
	result.clear();
	for (auto i = std::int64_t(); i != length; ++i) {
		auto entry = JS_GetPropertyUint32(ctx, value, uint32_t(i));
		const auto id = PeerOf(ctx, entry);
		JS_FreeValue(ctx, entry);
		const auto peer = id ? owner->peerLoaded(*id) : nullptr;
		if (!peer) {
			JS_FreeValue(ctx, value);
			return Parsed::Bad;
		}
		const auto history = owner->history(peer);
		if (!ranges::contains(result, history)) {
			result.push_back(history);
		}
	}
	JS_FreeValue(ctx, value);
	return Parsed::Done;
}

[[nodiscard]] FilterId NextFolderId(not_null<Main::Session*> session) {
	if (const auto local = NewFolderId(session)) {
		return local;
	}
	const auto &list = session->data().chatsFilters().list();
	auto id = FilterId(2);
	while (ranges::contains(list, id, &Data::ChatFilter::id)) {
		++id;
	}
	return id;
}

JSValue FoldersSave(JSContext *ctx, int argc, JSValueConst *argv) {
	auto id = std::int32_t();
	if (argc > 0) {
		JS_ToInt32(ctx, &id, argv[0]);
	}
	const auto creating = (id == 0);
	const auto what = creating
		? "tg.tele.folders.create"
		: "tg.tele.folders.edit";
	const auto instance = Permitted(ctx, Capability::Options, {}, what);
	if (!instance) {
		return JS_EXCEPTION;
	} else if (argc < 2 || !JS_IsObject(argv[1]) || id < 0) {
		return JS_ThrowTypeError(ctx, "%s needs a folder object", what);
	}
	const auto spec = argv[1];
	const auto session = instance->session();
	const auto owner = &session->data();
	const auto &list = owner->chatsFilters().list();
	const auto i = ranges::find(list, FilterId(id), &Data::ChatFilter::id);
	if (!creating && i == end(list)) {
		return ThrowTeleError(
			ctx,
			"not-found",
			u"%1: no folder %2"_q.arg(QString::fromLatin1(what)).arg(id));
	} else if (!creating && IsUnsortedFolder(id)) {
		return ThrowTeleError(
			ctx,
			"unsupported",
			u"%1: tele's unsorted folder can't be edited"_q.arg(
				QString::fromLatin1(what)));
	}
	const auto was = creating ? Data::ChatFilter() : *i;
	auto error = QString();
	auto title = creating ? Data::ChatFilterTitle() : was.title();
	auto value = JS_GetPropertyStr(ctx, spec, "title");
	if (JS_IsString(value)) {
		const auto text = FromStd(ToStd(ctx, value)).trimmed();
		if (text.isEmpty()) {
			error = u"title can't be empty"_q;
		} else if (text != title.text.text) {
			title = Data::ChatFilterTitle{
				.text = TextWithEntities{ .text = text },
				.isStatic = title.isStatic,
			};
		}
	} else if (!JS_IsUndefined(value)) {
		error = u"title is a string"_q;
	} else if (creating) {
		error = u"a new folder needs a title"_q;
	}
	JS_FreeValue(ctx, value);
	auto emoji = was.iconEmoji();
	value = JS_GetPropertyStr(ctx, spec, "emoji");
	if (JS_IsString(value)) {
		emoji = FromStd(ToStd(ctx, value));
	} else if (!JS_IsUndefined(value)) {
		error = u"emoji is a string"_q;
	}
	JS_FreeValue(ctx, value);
	auto color = was.colorIndex();
	value = JS_GetPropertyStr(ctx, spec, "color");
	if (JS_IsNull(value)) {
		color = std::nullopt;
	} else if (JS_IsNumber(value)) {
		auto number = 0.;
		JS_ToFloat64(ctx, &number, value);
		if (number != std::floor(number) || number < 0. || number > 255.) {
			error = u"color is a color index (0 to 255) or null"_q;
		} else {
			color = uint8(number);
		}
	} else if (!JS_IsUndefined(value)) {
		error = u"color is a color index (0 to 255) or null"_q;
	}
	JS_FreeValue(ctx, value);
	auto flags = was.flags();
	value = JS_GetPropertyStr(ctx, spec, "flags");
	if (JS_IsObject(value)) {
		for (const auto &[name, flag] : kFolderFlags) {
			auto one = JS_GetPropertyStr(ctx, value, name);
			if (JS_IsBool(one)) {
				if (JS_ToBool(ctx, one) > 0) {
					flags |= flag;
				} else {
					flags &= ~flag;
				}
			} else if (!JS_IsUndefined(one)) {
				error = u"flags.%1 is a boolean"_q.arg(
					QString::fromLatin1(name));
			}
			JS_FreeValue(ctx, one);
		}
	} else if (!JS_IsUndefined(value)) {
		error = u"flags is an object of booleans"_q;
	}
	JS_FreeValue(ctx, value);
	auto include = std::vector<not_null<History*>>();
	for (const auto &history : was.always()) {
		if (!ranges::contains(was.pinned(), history)) {
			include.push_back(history);
		}
	}
	auto pinned = was.pinned();
	auto exclude = std::vector<not_null<History*>>(
		was.never().begin(),
		was.never().end());
	const auto lists = std::array<
		std::pair<const char*, std::vector<not_null<History*>>*>,
		3>{ {
		{ "include", &include },
		{ "exclude", &exclude },
		{ "pinned", &pinned },
	} };
	for (const auto &[name, target] : lists) {
		const auto parsed = HistoriesProperty(ctx, spec, name, owner, *target);
		if (parsed == Parsed::Bad) {
			error = u"%1 is an array of chats in tele's cache"_q.arg(
				QString::fromLatin1(name));
		}
	}
	if (!error.isEmpty()) {
		return JS_ThrowTypeError(
			ctx,
			"%s: %s",
			what,
			error.toUtf8().constData());
	}
	auto always = base::flat_set<not_null<History*>>(
		include.begin(),
		include.end());
	for (const auto &history : pinned) {
		always.emplace(history);
	}
	const auto never = base::flat_set<not_null<History*>>(
		exclude.begin(),
		exclude.end());
	const auto folderId = creating ? NextFolderId(session) : FilterId(id);
	const auto filter = Data::ChatFilter(
		folderId,
		title,
		emoji,
		color,
		flags,
		std::move(always),
		std::move(pinned),
		never);
	auto created = NewPending(ctx);
	if (JS_IsException(created.second)) {
		return created.second;
	}
	const auto pending = created.first;
	const auto done = [=] {
		Resolve(pending, [=](JSContext *context) {
			return JS_NewInt32(context, folderId);
		});
	};
	if (SaveLocalFolder(session, filter)) {
		done();
		return created.second;
	}
	const auto tl = filter.tl();
	owner->chatsFilters().apply(MTP_updateDialogFilter(
		MTP_flags(MTPDupdateDialogFilter::Flag::f_filter),
		MTP_int(folderId),
		tl));
	const auto name = QString::fromLatin1(what);
	session->api().request(MTPmessages_UpdateDialogFilter(
		MTP_flags(MTPmessages_UpdateDialogFilter::Flag::f_filter),
		MTP_int(folderId),
		tl
	)).done(done).fail([=](const MTP::Error &failure) {
		if (creating) {
			owner->chatsFilters().remove(folderId);
		} else {
			owner->chatsFilters().set(was);
		}
		Reject(
			pending,
			RefusalCode(failure.type()),
			u"%1: the server refused: %2"_q.arg(name, failure.type()));
	}).send();
	return created.second;
}

JSValue FoldersDelete(JSContext *ctx, int argc, JSValueConst *argv) {
	const auto instance = Permitted(
		ctx,
		Capability::Options,
		{},
		"tg.tele.folders.delete");
	if (!instance) {
		return JS_EXCEPTION;
	}
	auto id = std::int32_t();
	if (argc < 1 || !JS_IsNumber(argv[0]) || JS_ToInt32(ctx, &id, argv[0])) {
		return JS_ThrowTypeError(ctx, "tg.tele.folders.delete(id)");
	}
	const auto session = instance->session();
	const auto owner = &session->data();
	const auto &list = owner->chatsFilters().list();
	const auto i = ranges::find(list, FilterId(id), &Data::ChatFilter::id);
	if (!id || i == end(list)) {
		return ThrowTeleError(
			ctx,
			"not-found",
			u"tg.tele.folders.delete: no folder %1"_q.arg(id));
	} else if (IsUnsortedFolder(id)) {
		return ThrowTeleError(
			ctx,
			"unsupported",
			u"tg.tele.folders.delete: tele's unsorted folder is a setting"_q);
	}
	const auto was = *i;
	auto created = NewPending(ctx);
	if (JS_IsException(created.second)) {
		return created.second;
	}
	const auto pending = created.first;
	const auto done = [=] {
		Resolve(pending, [](JSContext*) {
			return JS_UNDEFINED;
		});
	};
	owner->chatsFilters().apply(MTP_updateDialogFilter(
		MTP_flags(MTPDupdateDialogFilter::Flag(0)),
		MTP_int(id),
		MTPDialogFilter()));
	if (IsLocalFolder(id)) {
		done();
		return created.second;
	}
	session->api().request(MTPmessages_UpdateDialogFilter(
		MTP_flags(MTPmessages_UpdateDialogFilter::Flag(0)),
		MTP_int(id),
		MTPDialogFilter()
	)).done(done).fail([=](const MTP::Error &failure) {
		owner->chatsFilters().set(was);
		Reject(
			pending,
			RefusalCode(failure.type()),
			u"tg.tele.folders.delete: the server refused: %1"_q.arg(
				failure.type()));
	}).send();
	return created.second;
}

JSValue FoldersReorder(JSContext *ctx, int argc, JSValueConst *argv) {
	const auto instance = Permitted(
		ctx,
		Capability::Options,
		{},
		"tg.tele.folders.reorder");
	if (!instance) {
		return JS_EXCEPTION;
	}
	auto order = std::vector<FilterId>();
	auto length = std::int64_t();
	auto bad = (argc < 1)
		|| !JS_IsArray(argv[0])
		|| (JS_GetLength(ctx, argv[0], &length) < 0);
	for (auto i = std::int64_t(); !bad && i != length; ++i) {
		auto entry = JS_GetPropertyUint32(ctx, argv[0], uint32_t(i));
		auto id = std::int32_t();
		bad = !JS_IsNumber(entry) || JS_ToInt32(ctx, &id, entry) < 0;
		JS_FreeValue(ctx, entry);
		order.push_back(FilterId(id));
	}
	const auto filters = &instance->session()->data().chatsFilters();
	const auto &list = filters->list();
	auto existing = std::vector<FilterId>();
	for (const auto &filter : list) {
		if (filter.id()) {
			existing.push_back(filter.id());
		}
	}
	auto given = order;
	given.erase(ranges::remove(given, FilterId()), end(given));
	if (bad || !ranges::is_permutation(given, existing)) {
		return JS_ThrowTypeError(
			ctx,
			"tg.tele.folders.reorder needs every folder id from "
			"tg.tele.folders.list() exactly once");
	}
	if (!ranges::contains(order, FilterId())) {
		auto position = 0;
		for (const auto &filter : list) {
			const auto id = filter.id();
			if (!id) {
				break;
			} else if (const auto i = ranges::find(order, id)
				; i != end(order)) {
				position = int(i - begin(order)) + 1;
			}
		}
		order.insert(begin(order) + position, FilterId());
	}
	filters->saveOrder(order);
	return JS_UNDEFINED;
}

[[nodiscard]] QStringList RuleLines(const QString &value) {
	auto result = QStringList();
	for (const auto &line : value.split(QChar('\n'))) {
		if (!line.isEmpty()) {
			result.push_back(line);
		}
	}
	return result;
}

JSValue HiddenWordsList(JSContext *ctx, int argc, JSValueConst *argv) {
	const auto instance = Instance::From(ctx);
	if (!instance) {
		return JS_ThrowInternalError(ctx, "the script was stopped");
	}
	auto value = NormalizeHiddenWords(HiddenWords());
	if (argc > 0 && !JS_IsNull(argv[0]) && !JS_IsUndefined(argv[0])) {
		const auto id = PeerOf(ctx, argv[0]);
		const auto peer = id
			? instance->session()->data().peerLoaded(*id)
			: nullptr;
		if (!peer) {
			return JS_ThrowTypeError(
				ctx,
				"tg.tele.hiddenWords.list needs a chat in tele's cache");
		}
		value = ChatHiddenWords(peer);
	}
	auto result = JS_NewArray(ctx);
	auto index = uint32_t();
	for (const auto &line : RuleLines(value)) {
		JS_SetPropertyUint32(ctx, result, index++, NewString(ctx, line));
	}
	return result;
}

JSValue HiddenWordsChange(JSContext *ctx, int argc, JSValueConst *argv) {
	const auto add = (argc > 2) && JS_ToBool(ctx, argv[2]) > 0;
	const auto what = add
		? "tg.tele.hiddenWords.add"
		: "tg.tele.hiddenWords.remove";
	const auto instance = Permitted(ctx, Capability::Options, {}, what);
	if (!instance) {
		return JS_EXCEPTION;
	} else if (argc < 2 || !JS_IsString(argv[1])) {
		return JS_ThrowTypeError(ctx, "%s(rule, chat?): rule is a string", what);
	}
	const auto rule = FromStd(ToStd(ctx, argv[1])).trimmed();
	if (rule.isEmpty()
		|| rule.contains(QChar('\n'))
		|| NormalizeHiddenWords(rule) != rule) {
		return JS_ThrowTypeError(
			ctx,
			"%s: a rule is one line of text or a valid /regex/",
			what);
	}
	auto peer = (PeerData*)nullptr;
	if (!JS_IsNull(argv[0]) && !JS_IsUndefined(argv[0])) {
		const auto id = PeerOf(ctx, argv[0]);
		peer = id ? instance->session()->data().peerLoaded(*id) : nullptr;
		if (!peer) {
			return JS_ThrowTypeError(ctx, "%s needs a chat in tele's cache", what);
		}
	}
	auto lines = RuleLines(peer
		? ChatHiddenWords(peer)
		: NormalizeHiddenWords(HiddenWords()));
	if (add) {
		if (lines.contains(rule)) {
			return JS_FALSE;
		}
		lines.push_back(rule);
	} else if (!lines.removeOne(rule)) {
		return JS_FALSE;
	}
	const auto value = lines.join(QChar('\n'));
	if (peer) {
		SetChatHiddenWords(peer, value);
	} else {
		SetHiddenWords(value);
	}
	return JS_TRUE;
}

JSValue EditHistoryOf(JSContext *ctx, int argc, JSValueConst *argv) {
	const auto instance = Permitted(
		ctx,
		Capability::AccountRead,
		"messages",
		"tg.tele.editHistory");
	if (!instance) {
		return JS_EXCEPTION;
	}
	const auto peerId = PeerAt(ctx, argc, argv, 0);
	const auto msgId = MsgIdAt(ctx, argc, argv, 1);
	if (!peerId || !msgId) {
		return JS_ThrowTypeError(
			ctx,
			"tg.tele.editHistory needs a chat and a message id");
	}
	auto result = JS_NewArray(ctx);
	const auto item = instance->session()->data().message(
		FullMsgId(*peerId, *msgId));
	if (!item) {
		return result;
	}
	auto index = uint32_t();
	for (const auto &version : EditVersions(item)) {
		auto raw = DecodeMessage(
			ctx,
			instance,
			Synthesized(
				item,
				version.item->originalText(),
				version.original ? TimeId() : version.date));
		if (JS_IsNull(raw)) {
			continue;
		}
		auto entry = JS_NewObject(ctx);
		JS_SetPropertyStr(ctx, entry, "date", JS_NewInt64(ctx, version.date));
		JS_SetPropertyStr(
			ctx,
			entry,
			"original",
			JS_NewBool(ctx, version.original));
		JS_SetPropertyStr(
			ctx,
			entry,
			"current",
			JS_NewBool(ctx, version.current));
		JS_SetPropertyStr(ctx, entry, "raw", raw);
		JS_SetPropertyUint32(ctx, result, index++, entry);
	}
	return result;
}

JSValue DeletedList(JSContext *ctx, int argc, JSValueConst *argv) {
	const auto instance = Permitted(
		ctx,
		Capability::AccountRead,
		"messages",
		"tg.tele.deleted.list");
	if (!instance) {
		return JS_EXCEPTION;
	}
	const auto session = instance->session();
	const auto peerId = PeerAt(ctx, argc, argv, 0);
	const auto peer = peerId ? session->data().peerLoaded(*peerId) : nullptr;
	if (!peer) {
		return JS_ThrowTypeError(
			ctx,
			"tg.tele.deleted.list needs a chat in tele's cache");
	}
	auto result = JS_NewArray(ctx);
	auto index = uint32_t();
	const auto history = session->data().history(peer);
	for (const auto &item : KeptDeletedItems(history)) {
		auto raw = KeptRaw(ctx, instance, item);
		if (!JS_IsNull(raw)) {
			JS_SetPropertyUint32(ctx, result, index++, raw);
		}
	}
	return result;
}

JSValue DeletedAnswer(
		JSContext *ctx,
		not_null<Instance*> instance,
		int argc,
		JSValueConst *argv) {
	auto callId = std::int32_t();
	if (argc < 2 || JS_ToInt32(ctx, &callId, argv[0]) < 0) {
		return JS_ThrowTypeError(ctx, "needs a call id and a verdict");
	}
	auto &verdicts = Get().verdicts;
	const auto i = verdicts.find(callId);
	if (i == end(verdicts) || i->second.owner != instance.get()) {
		return JS_FALSE;
	}
	const auto verdict = i->second;
	verdicts.erase(i);
	if (ToStd(ctx, argv[1]) == "discard") {
		if (const auto session = verdict.session.get()) {
			const auto id = verdict.id;
			crl::on_main(session, [=] {
				Discard(session, id);
			});
		}
	}
	return JS_TRUE;
}

JSValue NativeTeledata(
		JSContext *ctx,
		JSValueConst self,
		int argc,
		JSValueConst *argv,
		int magic) {
	switch (magic) {
	case kBookmarksList: return BookmarksList(ctx);
	case kBookmarksAdd: return BookmarksAdd(ctx, argc, argv);
	case kBookmarksRemove: return BookmarksRemove(ctx, argc, argv);
	case kPinsList: return PinsList(ctx, argc, argv);
	case kPinsSet: return PinsSet(ctx, argc, argv);
	case kFoldersList: return FoldersList(ctx);
	case kFoldersSave: return FoldersSave(ctx, argc, argv);
	case kFoldersDelete: return FoldersDelete(ctx, argc, argv);
	case kFoldersReorder: return FoldersReorder(ctx, argc, argv);
	case kHiddenWordsList: return HiddenWordsList(ctx, argc, argv);
	case kHiddenWordsChange: return HiddenWordsChange(ctx, argc, argv);
	case kEditHistory: return EditHistoryOf(ctx, argc, argv);
	case kDeletedList: return DeletedList(ctx, argc, argv);
	}
	const auto listening = (magic == kDeletedOnKept)
		|| (magic == kDeletedIntercept);
	const auto instance = listening
		? Permitted(
			ctx,
			Capability::AccountRead,
			"messages",
			((magic == kDeletedOnKept)
				? "tg.tele.deleted.onKept"
				: "tg.tele.deleted.interceptKeep"))
		: Instance::From(ctx);
	if (!instance) {
		return listening
			? JS_EXCEPTION
			: JS_ThrowInternalError(ctx, "the script was stopped");
	}
	switch (magic) {
	case kBookmarksOnChange:
		return AddListener(
			ctx,
			instance,
			argc,
			argv,
			ListenerKind::Bookmarks,
			"tg.tele.bookmarks.onChange");
	case kOff:
		return RemoveListener(ctx, instance, argc, argv);
	case kDeletedOnKept:
		return AddListener(
			ctx,
			instance,
			argc,
			argv,
			ListenerKind::Kept,
			"tg.tele.deleted.onKept");
	case kDeletedIntercept:
		if (!Permitted(
				ctx,
				Capability::Options,
				{},
				"tg.tele.deleted.interceptKeep")) {
			return JS_EXCEPTION;
		}
		return AddListener(
			ctx,
			instance,
			argc,
			argv,
			ListenerKind::Intercept,
			"tg.tele.deleted.interceptKeep");
	case kDeletedAnswer:
		return DeletedAnswer(ctx, instance, argc, argv);
	}
	return JS_UNDEFINED;
}

} // namespace

void AddTeledataNatives(JSContext *ctx, JSValueConst natives) {
	AddNatives(ctx, natives, {
		{ "teledataBookmarks", NativeTeledata, 0, kBookmarksList },
		{ "teledataBookmarkAdd", NativeTeledata, 3, kBookmarksAdd },
		{ "teledataBookmarkRemove", NativeTeledata, 2, kBookmarksRemove },
		{
			"teledataBookmarksOnChange",
			NativeTeledata,
			1,
			kBookmarksOnChange,
		},
		{ "teledataOff", NativeTeledata, 1, kOff },
		{ "teledataPins", NativeTeledata, 1, kPinsList },
		{ "teledataPinSet", NativeTeledata, 3, kPinsSet },
		{ "teledataFolders", NativeTeledata, 0, kFoldersList },
		{ "teledataFolderSave", NativeTeledata, 2, kFoldersSave },
		{ "teledataFolderDelete", NativeTeledata, 1, kFoldersDelete },
		{ "teledataFoldersReorder", NativeTeledata, 1, kFoldersReorder },
		{ "teledataHiddenWords", NativeTeledata, 1, kHiddenWordsList },
		{
			"teledataHiddenWordChange",
			NativeTeledata,
			3,
			kHiddenWordsChange,
		},
		{ "teledataEditHistory", NativeTeledata, 2, kEditHistory },
		{ "teledataDeleted", NativeTeledata, 1, kDeletedList },
		{ "teledataDeletedOnKept", NativeTeledata, 1, kDeletedOnKept },
		{
			"teledataDeletedIntercept",
			NativeTeledata,
			1,
			kDeletedIntercept,
		},
		{ "teledataDeletedAnswer", NativeTeledata, 2, kDeletedAnswer },
	});
}

std::string_view TeledataTypings() {
	return R"TYPINGS(
declare module 'tele' {
  export interface TeleBookmark {
    chatId: bigint
    messageId: number
    topicId: number | null
    name: string
    preview: string
    date: number
  }

  export interface TeleFolderFlags {
    contacts: boolean
    nonContacts: boolean
    groups: boolean
    channels: boolean
    bots: boolean
    excludeMuted: boolean
    excludeRead: boolean
    excludeArchived: boolean
  }

  export interface TeleFolder {
    id: number
    title: string
    emoji: string
    color: number | null
    flags: TeleFolderFlags
    shared: boolean
    local: boolean
    include?: bigint[]
    exclude?: bigint[]
    pinned?: bigint[]
  }

  export interface TeleFolderChanges {
    title?: string
    emoji?: string
    color?: number | null
    flags?: Partial<TeleFolderFlags>
    include?: InputPeerLike[]
    exclude?: InputPeerLike[]
    pinned?: InputPeerLike[]
  }

  export interface TeleEditVersion {
    date: number
    original: boolean
    current: boolean
    message: Message
  }

  export interface TeleKeptMessage {
    chatId: bigint
    own: boolean
    message: Message
  }

  export type TeleKeepVerdict = 'keep' | 'discard'

  export interface TeleFeatures {
    readonly bookmarks: {
      list(): TeleBookmark[]
      add(message: Message, name?: string): Promise<void>
      add(chat: InputPeerLike, messageId: number, name?: string): Promise<void>
      remove(message: Message): Promise<boolean>
      remove(chat: InputPeerLike, messageId: number): Promise<boolean>
      onChange(callback: () => unknown): Disposer
    }
    readonly pins: {
      list(folder?: number): bigint[]
      pin(chat: InputPeerLike, folder?: number): Promise<void>
      unpin(chat: InputPeerLike, folder?: number): Promise<void>
    }
    readonly folders: {
      list(): TeleFolder[]
      create(folder: TeleFolderChanges & { title: string }): Promise<number>
      edit(id: number, changes: TeleFolderChanges): Promise<void>
      delete(id: number): Promise<void>
      reorder(ids: number[]): Promise<void>
    }
    readonly hiddenWords: {
      list(chat?: InputPeerLike): Promise<string[]>
      add(rule: string, chat?: InputPeerLike): Promise<boolean>
      remove(rule: string, chat?: InputPeerLike): Promise<boolean>
    }
    editHistory(message: Message): Promise<TeleEditVersion[]>
    editHistory(chat: InputPeerLike, messageId: number): Promise<TeleEditVersion[]>
    readonly deleted: {
      list(chat: InputPeerLike): Promise<Message[]>
      onKept(callback: (kept: TeleKeptMessage) => unknown): Disposer
      interceptKeep(
        interceptor: (
          kept: TeleKeptMessage,
        ) => TeleKeepVerdict | void | Promise<TeleKeepVerdict | void>,
      ): Disposer
    }
  }
}
)TYPINGS";
}

} // namespace Tele::Scripting
