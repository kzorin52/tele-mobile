#include "tele/scripting/tele_script_ai.h"

#include "api/api_text_entities.h"
#include "base/call_delayed.h"
#include "data/data_ai_compose_tones.h"
#include "data/data_document.h"
#include "data/data_document_media.h"
#include "data/data_file_origin.h"
#include "data/data_media_types.h"
#include "data/data_peer_values.h"
#include "data/data_session.h"
#include "data/data_peer.h"
#include "history/history.h"
#include "history/history_item.h"
#include "lang/translate_mtproto_provider.h"
#include "lang/translate_provider.h"
#include "main/main_session.h"
#include "tele/scripting/tele_script_instance.h"
#include "tele/scripting/tele_script_native.h"
#include "tele/scripting/tele_script_tl.h"
#include "tele/secret/secret_chats.h"
#include "tele/tele_options.h"
#include "window/window_session_controller.h"

#include <cstring>

namespace Tele::Scripting {
namespace {

constexpr auto kAnswerTimeout = crl::time(30000);
constexpr auto kDownloadTimeout = crl::time(60000);
constexpr auto kMaxAudioBytes = 64 * 1024 * 1024;
constexpr auto kChannelShift = std::int64_t(1000000000000);

int RoutingTranslate = 0;
int CreatingFallback = 0;

struct Provider {
	Instance *owner = nullptr;
	base::weak_ptr<Instance> instance;
	Main::Session *session = nullptr;
	int function = 0;
	int capabilities = 0;
};

struct Waiting {
	Instance *owner = nullptr;
	int provider = 0;
	Fn<void(JSContext*, JSValueConst)> answer;
	Fn<void()> fail;
};

struct Load {
	Instance *owner = nullptr;
	std::shared_ptr<Data::DocumentMedia> media;
	Fn<void(QByteArray)> done;
	rpl::lifetime lifetime;
};

struct Registry {
	base::flat_map<int, Provider> providers;
	base::flat_map<int, Waiting> waiting;
	base::flat_map<int, Load> loads;
	base::flat_set<Instance*> tracked;
	rpl::event_stream<not_null<Main::Session*>> changes;
	int nextProvider = 0;
	int nextCall = 0;
	int nextLoad = 0;
};

struct AiText {
	QString text;
	MTPVector<MTPMessageEntity> entities;
};

[[nodiscard]] Registry &State() {
	static auto result = Registry();
	return result;
}

[[nodiscard]] int Bit(AiCapability capability) {
	return 1 << int(capability);
}

[[nodiscard]] const char *KindName(AiCapability capability) {
	switch (capability) {
	case AiCapability::Translate: return "translate";
	case AiCapability::Summarize: return "summarize";
	case AiCapability::Rewrite: return "rewrite";
	case AiCapability::Transcribe: return "transcribe";
	}
	return "translate";
}

[[nodiscard]] std::int64_t MarkedId(PeerId id) {
	return peerIsUser(id)
		? std::int64_t(peerToUser(id).bare)
		: peerIsChat(id)
		? -std::int64_t(peerToChat(id).bare)
		: (-kChannelShift - std::int64_t(peerToChannel(id).bare));
}

[[nodiscard]] int FindProvider(
		not_null<Main::Session*> session,
		AiCapability capability) {
	if (NoAi()) {
		return 0;
	}
	auto result = 0;
	for (const auto &[id, provider] : State().providers) {
		if (provider.session == session
			&& (provider.capabilities & Bit(capability))
			&& provider.instance.get()) {
			result = id;
		}
	}
	return result;
}

void Changed(not_null<Main::Session*> session, int capabilities) {
	crl::on_main(session, [=] {
		State().changes.fire_copy(session);
		if (capabilities & Bit(AiCapability::Transcribe)) {
			session->data().requestVoiceMessagesResize();
		}
	});
}

[[nodiscard]] std::optional<Waiting> Take(int callId) {
	auto &waiting = State().waiting;
	const auto i = waiting.find(callId);
	if (i == end(waiting)) {
		return std::nullopt;
	}
	auto result = std::move(i->second);
	waiting.erase(i);
	return result;
}

void SendCancel(int providerId, int callId) {
	const auto &providers = State().providers;
	const auto i = providers.find(providerId);
	if (i == end(providers)) {
		return;
	}
	const auto instance = i->second.instance;
	const auto function = i->second.function;
	CallKept(instance, function, [=](JSContext *ctx) {
		auto payload = JS_NewObject(ctx);
		JS_SetPropertyStr(ctx, payload, "kind", JS_NewString(ctx, "cancel"));
		JS_SetPropertyStr(ctx, payload, "callId", JS_NewInt32(ctx, callId));
		return payload;
	}, u"tg.ai.registerProvider"_q);
}

void Ask(
		int providerId,
		AiCapability capability,
		Fn<JSValue(JSContext*)> input,
		Fn<void(JSContext*, JSValueConst)> answer,
		Fn<void()> fail) {
	auto &data = State();
	const auto i = data.providers.find(providerId);
	if (i == end(data.providers) || !i->second.instance.get()) {
		fail();
		return;
	}
	const auto callId = ++data.nextCall;
	data.waiting.emplace(callId, Waiting{
		.owner = i->second.owner,
		.provider = providerId,
		.answer = std::move(answer),
		.fail = std::move(fail),
	});
	base::call_delayed(kAnswerTimeout, [=] {
		if (const auto waiting = Take(callId)) {
			SendCancel(waiting->provider, callId);
			waiting->fail();
		}
	});
	const auto kind = KindName(capability);
	const auto instance = i->second.instance;
	const auto function = i->second.function;
	CallKept(instance, function, [=](JSContext *ctx) {
		auto payload = JS_NewObject(ctx);
		JS_SetPropertyStr(ctx, payload, "kind", JS_NewString(ctx, kind));
		JS_SetPropertyStr(ctx, payload, "callId", JS_NewInt32(ctx, callId));
		JS_SetPropertyStr(ctx, payload, "input", input(ctx));
		return payload;
	}, u"tg.ai.registerProvider"_q);
}

[[nodiscard]] std::optional<AiText> ReadAnswer(
		JSContext *ctx,
		JSValueConst value) {
	if (!JS_IsObject(value) || BoolProperty(ctx, value, "error")) {
		return std::nullopt;
	}
	auto result = AiText{
		.text = StringProperty(ctx, value, "text"),
		.entities = MTP_vector<MTPMessageEntity>(),
	};
	auto list = JS_GetPropertyStr(ctx, value, "entities");
	if (JS_IsArray(list)) {
		const auto encoded = EncodeTl(ctx, list, "Vector<MessageEntity>");
		auto entities = MTPVector<MTPMessageEntity>();
		auto from = reinterpret_cast<const mtpPrime*>(encoded.bytes.data());
		const auto till = from + (encoded.bytes.size() / sizeof(mtpPrime));
		if (encoded.error.empty() && entities.read(from, till)) {
			result.entities = std::move(entities);
		}
	}
	JS_FreeValue(ctx, list);
	if (result.text.trimmed().isEmpty()) {
		return std::nullopt;
	}
	return result;
}

[[nodiscard]] JSValue EntitiesValue(
		JSContext *ctx,
		const MTPVector<MTPMessageEntity> &entities) {
	auto buffer = mtpBuffer();
	entities.write(buffer);
	auto decoded = DecodeTl(
		ctx,
		std::string_view(
			reinterpret_cast<const char*>(buffer.constData()),
			std::size_t(buffer.size()) * sizeof(mtpPrime)),
		"Vector<MessageEntity>");
	return decoded.error.empty() ? decoded.value : JS_NewArray(ctx);
}

[[nodiscard]] JSValue TextInput(
		JSContext *ctx,
		const QString &text,
		const MTPVector<MTPMessageEntity> &entities) {
	auto result = JS_NewObject(ctx);
	JS_SetPropertyStr(ctx, result, "text", NewString(ctx, text));
	JS_SetPropertyStr(ctx, result, "entities", EntitiesValue(ctx, entities));
	return result;
}

void SetOptionalString(
		JSContext *ctx,
		JSValueConst object,
		const char *name,
		const QString &value) {
	JS_SetPropertyStr(
		ctx,
		object,
		name,
		value.isEmpty() ? JS_NULL : NewString(ctx, value));
}

void SetSource(
		JSContext *ctx,
		JSValueConst object,
		PeerId peer,
		MsgId msgId) {
	JS_SetPropertyStr(
		ctx,
		object,
		"chatId",
		peer ? JS_NewBigInt64(ctx, MarkedId(peer)) : JS_NULL);
	JS_SetPropertyStr(
		ctx,
		object,
		"messageId",
		msgId ? JS_NewInt64(ctx, msgId.bare) : JS_NULL);
}

template <typename Value>
[[nodiscard]] mtpBuffer BufferOf(const Value &value) {
	auto result = mtpBuffer();
	value.write(result);
	return result;
}

[[nodiscard]] mtpBuffer ErrorBuffer(std::string_view type) {
	const auto bytes = EncodeRpcError(400, type);
	auto result = mtpBuffer(int(bytes.size() / sizeof(mtpPrime)));
	memcpy(result.data(), bytes.data(), result.size() * sizeof(mtpPrime));
	return result;
}

[[nodiscard]] MTPTextWithEntities Serialize(const AiText &text) {
	return MTP_textWithEntities(MTP_string(text.text), text.entities);
}

[[nodiscard]] PeerId PeerFromInput(
		not_null<Main::Session*> session,
		const MTPInputPeer &peer) {
	return peer.match([&](const MTPDinputPeerSelf &) {
		return session->userPeerId();
	}, [](const MTPDinputPeerUser &data) {
		return peerFromUser(data.vuser_id());
	}, [](const MTPDinputPeerChat &data) {
		return peerFromChat(ChatId(data.vchat_id().v));
	}, [](const MTPDinputPeerChannel &data) {
		return peerFromChannel(data.vchannel_id());
	}, [](const MTPDinputPeerUserFromMessage &data) {
		return peerFromUser(data.vuser_id());
	}, [](const MTPDinputPeerChannelFromMessage &data) {
		return peerFromChannel(data.vchannel_id());
	}, [](const MTPDinputPeerEmpty &) {
		return PeerId();
	});
}

struct ItemText {
	QString text;
	MTPVector<MTPMessageEntity> entities;
};

[[nodiscard]] QString Masked(const QString &text) {
	return FromStd(MaskLoginCodes(text.toStdString()));
}

[[nodiscard]] bool ProviderUnfiltered(int providerId) {
	const auto &providers = State().providers;
	const auto i = providers.find(providerId);
	const auto instance = (i != end(providers))
		? i->second.instance.get()
		: nullptr;
	return instance
		&& instance->permissions().any(Capability::DisableApiFiltering);
}

[[nodiscard]] std::optional<ItemText> TextOfItem(
		not_null<Main::Session*> session,
		PeerId peer,
		MsgId msgId,
		bool unfiltered) {
	const auto item = session->data().message(peer, msgId);
	if (!item || Secret::IsSecretPeer(item->history()->peer)) {
		return std::nullopt;
	}
	const auto &original = item->originalText();
	const auto service = PeerData::kServiceNotificationsId;
	const auto fromService = (item->history()->peer->id == service)
		|| (item->from()->id == service);
	return ItemText{
		.text = (fromService && !unfiltered)
			? Masked(original.text)
			: original.text,
		.entities = Api::EntitiesToMTP(
			session,
			original.entities,
			Api::ConvertOption::SkipLocal),
	};
}

struct RequestReader {
	const mtpPrime *from = nullptr;
	const mtpPrime *till = nullptr;

	template <typename Value>
	[[nodiscard]] bool read(Value &value) {
		return value.read(from, till);
	}
};

[[nodiscard]] RequestReader ReaderOf(std::string_view bytes) {
	const auto from = reinterpret_cast<const mtpPrime*>(bytes.data());
	const auto till = from + (bytes.size() / sizeof(mtpPrime));
	return { .from = (from != till) ? (from + 1) : from, .till = till };
}

void TranslateTexts(
		int providerId,
		std::vector<ItemText> texts,
		QString to,
		QString tone,
		PeerId peer,
		std::vector<MsgId> ids,
		Fn<void(mtpBuffer)> finish) {
	struct Collected {
		std::vector<std::optional<AiText>> results;
		int remaining = 0;
		bool failed = false;
	};
	const auto collected = std::make_shared<Collected>();
	collected->results.resize(texts.size());
	collected->remaining = int(texts.size());
	if (!collected->remaining) {
		finish(BufferOf(MTP_messages_translateResult(
			MTP_vector<MTPTextWithEntities>())));
		return;
	}
	const auto done = [=] {
		if (--collected->remaining > 0) {
			return;
		} else if (collected->failed) {
			finish(ErrorBuffer("AI_PROVIDER_FAILED"));
			return;
		}
		auto list = QVector<MTPTextWithEntities>();
		list.reserve(collected->results.size());
		for (const auto &result : collected->results) {
			list.push_back(Serialize(*result));
		}
		finish(BufferOf(MTP_messages_translateResult(
			MTP_vector<MTPTextWithEntities>(std::move(list)))));
	};
	for (auto index = 0; index != int(texts.size()); ++index) {
		const auto text = texts[index];
		const auto msgId = (index < int(ids.size())) ? ids[index] : MsgId();
		Ask(providerId, AiCapability::Translate, [=](JSContext *ctx) {
			auto input = TextInput(ctx, text.text, text.entities);
			JS_SetPropertyStr(ctx, input, "to", NewString(ctx, to));
			SetOptionalString(ctx, input, "tone", tone);
			SetSource(ctx, input, msgId ? peer : PeerId(), msgId);
			return input;
		}, [=](JSContext *ctx, JSValueConst value) {
			collected->results[index] = ReadAnswer(ctx, value);
			if (!collected->results[index]) {
				collected->failed = true;
			}
			done();
		}, [=] {
			collected->failed = true;
			done();
		});
	}
}

[[nodiscard]] bool Translate(
		not_null<Main::Session*> session,
		int providerId,
		std::string_view bytes,
		Fn<void(mtpBuffer)> finish) {
	auto reader = ReaderOf(bytes);
	auto flags = MTPint();
	auto peer = MTPInputPeer();
	auto ids = MTPVector<MTPint>();
	auto texts = MTPVector<MTPTextWithEntities>();
	auto to = MTPstring();
	auto tone = MTPstring();
	const auto bits = [&](int bit) {
		return (flags.v & (1 << bit)) != 0;
	};
	if (!reader.read(flags)
		|| (bits(0) && (!reader.read(peer) || !reader.read(ids)))
		|| (bits(1) && !reader.read(texts))
		|| !reader.read(to)
		|| (bits(2) && !reader.read(tone))) {
		return false;
	}
	auto list = std::vector<ItemText>();
	auto messages = std::vector<MsgId>();
	auto peerId = PeerId();
	const auto unfiltered = ProviderUnfiltered(providerId);
	if (bits(0)) {
		peerId = PeerFromInput(session, peer);
		for (const auto &id : ids.v) {
			const auto text = TextOfItem(
				session,
				peerId,
				MsgId(id.v),
				unfiltered);
			if (!text) {
				return false;
			}
			list.push_back(*text);
			messages.push_back(MsgId(id.v));
		}
	} else {
		for (const auto &text : texts.v) {
			const auto &data = text.data();
			list.push_back({
				.text = (unfiltered
					? qs(data.vtext())
					: Masked(qs(data.vtext()))),
				.entities = data.ventities(),
			});
		}
	}
	TranslateTexts(
		providerId,
		std::move(list),
		qs(to),
		bits(2) ? qs(tone) : QString(),
		peerId,
		std::move(messages),
		std::move(finish));
	return true;
}

[[nodiscard]] bool Summarize(
		not_null<Main::Session*> session,
		int providerId,
		std::string_view bytes,
		Fn<void(mtpBuffer)> finish) {
	auto reader = ReaderOf(bytes);
	auto flags = MTPint();
	auto peer = MTPInputPeer();
	auto id = MTPint();
	auto to = MTPstring();
	auto tone = MTPstring();
	if (!reader.read(flags)
		|| !reader.read(peer)
		|| !reader.read(id)
		|| ((flags.v & (1 << 0)) && !reader.read(to))
		|| ((flags.v & (1 << 2)) && !reader.read(tone))) {
		return false;
	}
	const auto peerId = PeerFromInput(session, peer);
	const auto msgId = MsgId(id.v);
	const auto text = TextOfItem(
		session,
		peerId,
		msgId,
		ProviderUnfiltered(providerId));
	if (!text) {
		return false;
	}
	const auto language = (flags.v & (1 << 0)) ? qs(to) : QString();
	const auto style = (flags.v & (1 << 2)) ? qs(tone) : QString();
	Ask(providerId, AiCapability::Summarize, [=](JSContext *ctx) {
		auto input = TextInput(ctx, text->text, text->entities);
		SetOptionalString(ctx, input, "to", language);
		SetOptionalString(ctx, input, "tone", style);
		SetSource(ctx, input, peerId, msgId);
		return input;
	}, [=](JSContext *ctx, JSValueConst value) {
		const auto answer = ReadAnswer(ctx, value);
		finish(answer
			? BufferOf(Serialize(*answer))
			: ErrorBuffer("AI_PROVIDER_FAILED"));
	}, [=] {
		finish(ErrorBuffer("AI_PROVIDER_FAILED"));
	});
	return true;
}

struct ToneInfo {
	QString tone;
	QString title;
	QString prompt;
};

[[nodiscard]] ToneInfo ToneOf(
		not_null<Main::Session*> session,
		const MTPInputAiComposeTone &tone) {
	const auto &list = session->data().aiComposeTones().list();
	const auto info = [](const Data::AiComposeTone &found) {
		return ToneInfo{
			.tone = found.isDefault ? found.defaultType : found.slug,
			.title = found.title,
			.prompt = found.prompt,
		};
	};
	return tone.match([&](const MTPDinputAiComposeToneDefault &data) {
		const auto type = qs(data.vtone());
		for (const auto &found : list) {
			if (found.isDefault && found.defaultType == type) {
				return info(found);
			}
		}
		return ToneInfo{ .tone = type };
	}, [&](const MTPDinputAiComposeToneID &data) {
		for (const auto &found : list) {
			if (!found.isDefault && found.id == data.vid().v) {
				return info(found);
			}
		}
		return ToneInfo();
	}, [&](const MTPDinputAiComposeToneSlug &data) {
		const auto slug = qs(data.vslug());
		for (const auto &found : list) {
			if (!found.isDefault && found.slug == slug) {
				return info(found);
			}
		}
		return ToneInfo{ .tone = slug };
	}, [](const MTPDinputAiComposeToneSingleUse &data) {
		return ToneInfo{ .prompt = qs(data.vcustom_prompt()) };
	});
}

[[nodiscard]] bool Rewrite(
		not_null<Main::Session*> session,
		int providerId,
		std::string_view bytes,
		Fn<void(mtpBuffer)> finish) {
	auto reader = ReaderOf(bytes);
	auto flags = MTPint();
	auto text = MTPTextWithEntities();
	auto translate = MTPstring();
	auto tone = MTPInputAiComposeTone();
	if (!reader.read(flags)
		|| !reader.read(text)
		|| ((flags.v & (1 << 1)) && !reader.read(translate))
		|| ((flags.v & (1 << 2)) && !reader.read(tone))) {
		return false;
	}
	const auto proofread = (flags.v & (1 << 0)) != 0;
	const auto emojify = (flags.v & (1 << 3)) != 0;
	const auto language = (flags.v & (1 << 1)) ? qs(translate) : QString();
	const auto style = (flags.v & (1 << 2)) ? ToneOf(session, tone) : ToneInfo();
	const auto &data = text.data();
	const auto body = qs(data.vtext());
	const auto entities = data.ventities();
	Ask(providerId, AiCapability::Rewrite, [=](JSContext *ctx) {
		auto input = TextInput(ctx, body, entities);
		auto value = JS_NewObject(ctx);
		SetOptionalString(ctx, value, "tone", style.tone);
		SetOptionalString(ctx, value, "title", style.title);
		SetOptionalString(ctx, value, "prompt", style.prompt);
		JS_SetPropertyStr(ctx, value, "proofread", JS_NewBool(ctx, proofread));
		JS_SetPropertyStr(ctx, value, "emojify", JS_NewBool(ctx, emojify));
		SetOptionalString(ctx, value, "translateTo", language);
		JS_SetPropertyStr(ctx, input, "style", value);
		return input;
	}, [=](JSContext *ctx, JSValueConst value) {
		const auto answer = ReadAnswer(ctx, value);
		finish(answer
			? BufferOf(MTP_messages_composedMessageWithAI(
				MTP_flags(0),
				Serialize(*answer),
				MTPTextWithEntities()))
			: ErrorBuffer("AI_PROVIDER_FAILED"));
	}, [=] {
		finish(ErrorBuffer("AI_PROVIDER_FAILED"));
	});
	return true;
}

void FinishLoad(int key, QByteArray bytes) {
	crl::on_main([=] {
		auto &loads = State().loads;
		const auto i = loads.find(key);
		if (i == end(loads)) {
			return;
		}
		const auto done = std::move(i->second.done);
		loads.erase(i);
		done(bytes);
	});
}

void LoadAudio(
		Instance *owner,
		not_null<DocumentData*> document,
		Data::FileOrigin origin,
		Fn<void(QByteArray)> done) {
	auto &data = State();
	const auto key = ++data.nextLoad;
	auto &load = data.loads[key];
	load.owner = owner;
	load.done = std::move(done);
	const auto media = document->createMediaView();
	load.media = media;
	const auto read = [=] {
		auto bytes = media->bytes();
		if (bytes.isEmpty()) {
			auto file = QFile(document->filepath(true));
			if (file.size() <= kMaxAudioBytes
				&& file.open(QIODevice::ReadOnly)) {
				bytes = file.readAll();
			}
		}
		return bytes;
	};
	if (!media->loaded(true)) {
		document->save(origin, QString());
	}
	if (media->loaded(true)) {
		FinishLoad(key, read());
		return;
	} else if (!document->loading()) {
		FinishLoad(key, QByteArray());
		return;
	}
	document->session().downloaderTaskFinished(
	) | rpl::filter([=] {
		return media->loaded(true) || !document->loading();
	}) | rpl::take(1) | rpl::on_next([=] {
		FinishLoad(key, media->loaded(true) ? read() : QByteArray());
	}, load.lifetime);
	base::call_delayed(kDownloadTimeout, [=] {
		FinishLoad(key, QByteArray());
	});
}

[[nodiscard]] bool Transcribe(
		not_null<Main::Session*> session,
		int providerId,
		std::string_view bytes,
		Fn<void(mtpBuffer)> finish) {
	auto reader = ReaderOf(bytes);
	auto peer = MTPInputPeer();
	auto id = MTPint();
	if (!reader.read(peer) || !reader.read(id)) {
		return false;
	}
	const auto peerId = PeerFromInput(session, peer);
	const auto msgId = MsgId(id.v);
	const auto item = session->data().message(peerId, msgId);
	const auto media = item ? item->media() : nullptr;
	const auto document = media ? media->document() : nullptr;
	if (!document
		|| Secret::IsSecretPeer(item->history()->peer)
		|| (!document->isVoiceMessage() && !document->isVideoMessage())
		|| document->size > kMaxAudioBytes) {
		return false;
	}
	const auto &providers = State().providers;
	const auto i = providers.find(providerId);
	if (i == end(providers)) {
		return false;
	}
	const auto owner = i->second.owner;
	const auto round = document->isVideoMessage();
	const auto mime = document->mimeString();
	const auto duration = document->duration() / 1000.;
	const auto fail = [=] {
		finish(ErrorBuffer("AI_PROVIDER_FAILED"));
	};
	LoadAudio(owner, document, Data::FileOriginMessage(item->fullId()), [=](
			QByteArray audio) {
		if (audio.isEmpty()) {
			fail();
			return;
		}
		Ask(providerId, AiCapability::Transcribe, [=](JSContext *ctx) {
			auto input = JS_NewObject(ctx);
			JS_SetPropertyStr(ctx, input, "audio", NewBytes(ctx, audio));
			JS_SetPropertyStr(ctx, input, "mimeType", NewString(ctx, mime));
			JS_SetPropertyStr(
				ctx,
				input,
				"duration",
				JS_NewFloat64(ctx, duration));
			JS_SetPropertyStr(
				ctx,
				input,
				"kind",
				JS_NewString(ctx, round ? "round" : "voice"));
			SetSource(ctx, input, peerId, msgId);
			return input;
		}, [=](JSContext *ctx, JSValueConst value) {
			const auto answer = ReadAnswer(ctx, value);
			if (!answer) {
				fail();
				return;
			}
			finish(BufferOf(MTP_messages_transcribedAudio(
				MTP_flags(0),
				MTP_long(0),
				MTP_string(answer->text),
				MTPint(),
				MTPint())));
		}, fail);
	});
	return true;
}

[[nodiscard]] bool SecretRequest(
		not_null<Main::Session*> session,
		std::string_view bytes,
		bool flagged) {
	auto reader = ReaderOf(bytes);
	auto flags = MTPint();
	auto peer = MTPInputPeer();
	if ((flagged && !reader.read(flags)) || !reader.read(peer)) {
		return false;
	}
	return Secret::IsSecretPeerId(PeerFromInput(session, peer));
}

[[nodiscard]] bool SecretChatOpen(not_null<Main::Session*> session) {
	return ranges::any_of(session->windows(), [](
			not_null<Window::SessionController*> window) {
		return Secret::IsSecretPeer(window->activeChatCurrent().peer());
	});
}

class ScriptTranslateProvider final : public Ui::TranslateProvider {
public:
	ScriptTranslateProvider(
		not_null<Main::Session*> session,
		std::unique_ptr<Ui::TranslateProvider> fallback)
	: _session(session)
	, _script(Ui::CreateMTProtoTranslateProvider(session))
	, _fallback(std::move(fallback)) {
	}

	[[nodiscard]] bool supportsMessageId() const override {
		return true;
	}

	void request(
			Ui::TranslateProviderRequest request,
			LanguageId to,
			Fn<void(Ui::TranslateProviderResult)> done) override {
		if (routes({ &request, 1 }, false)) {
			++RoutingTranslate;
			_script->request(std::move(request), to, std::move(done));
			--RoutingTranslate;
		} else {
			_fallback->request(
				forFallback(std::move(request)),
				to,
				std::move(done));
		}
	}

	void requestBatch(
			std::vector<Ui::TranslateProviderRequest> requests,
			const LanguageId &to,
			Fn<void(int, Ui::TranslateProviderResult)> doneOne,
			Fn<void()> doneAll) override {
		if (routes(requests, true)) {
			++RoutingTranslate;
			_script->requestBatch(
				std::move(requests),
				to,
				std::move(doneOne),
				std::move(doneAll));
			--RoutingTranslate;
		} else {
			for (auto &request : requests) {
				request = forFallback(std::move(request));
			}
			_fallback->requestBatch(
				std::move(requests),
				to,
				std::move(doneOne),
				std::move(doneAll));
		}
	}

private:
	[[nodiscard]] bool routes(
			std::span<const Ui::TranslateProviderRequest> requests,
			bool automatic) const {
		if (!AiProvides(_session, AiCapability::Translate)) {
			return false;
		}
		return ranges::none_of(requests, [&](
				const Ui::TranslateProviderRequest &request) {
			const auto id = PeerId(request.peerId);
			const auto peer = _session->data().peerLoaded(id);
			return !id
				|| Secret::IsSecretPeerId(id)
				|| (automatic && peer && peer->autoTranslation());
		});
	}

	[[nodiscard]] Ui::TranslateProviderRequest forFallback(
			Ui::TranslateProviderRequest request) const {
		if (_fallback->supportsMessageId() || !request.msgId) {
			return request;
		}
		const auto peer = PeerId(request.peerId);
		if (const auto item = _session->data().message(
				peer,
				MsgId(request.msgId))) {
			request.text = item->originalText();
		}
		request.msgId = 0;
		return request;
	}

	const not_null<Main::Session*> _session;
	const std::unique_ptr<Ui::TranslateProvider> _script;
	const std::unique_ptr<Ui::TranslateProvider> _fallback;

};

void RemoveOwner(Instance *owner) {
	auto &data = State();
	data.tracked.remove(owner);
	auto sessions = base::flat_map<not_null<Main::Session*>, int>();
	for (auto i = begin(data.providers); i != end(data.providers);) {
		if (i->second.owner != owner) {
			++i;
			continue;
		}
		if (const auto session = i->second.session) {
			sessions[session] |= i->second.capabilities;
		}
		i = data.providers.erase(i);
	}
	auto loads = std::vector<Fn<void(QByteArray)>>();
	for (auto i = begin(data.loads); i != end(data.loads);) {
		if (i->second.owner == owner) {
			loads.push_back(std::move(i->second.done));
			i = data.loads.erase(i);
		} else {
			++i;
		}
	}
	for (auto &done : loads) {
		crl::on_main([done = std::move(done)] {
			done(QByteArray());
		});
	}
	auto fails = std::vector<Fn<void()>>();
	for (auto i = begin(data.waiting); i != end(data.waiting);) {
		if (i->second.owner == owner) {
			fails.push_back(std::move(i->second.fail));
			i = data.waiting.erase(i);
		} else {
			++i;
		}
	}
	for (auto &fail : fails) {
		crl::on_main([fail = std::move(fail)] {
			fail();
		});
	}
	for (const auto &[session, capabilities] : sessions) {
		Changed(session, capabilities);
	}
}

void Track(not_null<Instance*> instance) {
	auto &data = State();
	const auto raw = instance.get();
	if (data.tracked.contains(raw)) {
		return;
	}
	data.tracked.emplace(raw);
	ScriptLifetime(instance).add([=] {
		RemoveOwner(raw);
	});
}

[[nodiscard]] JSValue Register(JSContext *ctx, int argc, JSValueConst *argv) {
	const auto instance = Permitted(
		ctx,
		Capability::AiProvide,
		std::string_view(),
		"tg.ai.registerProvider");
	if (!instance) {
		return JS_EXCEPTION;
	}
	auto mask = 0;
	if (argc < 2
		|| JS_ToInt32(ctx, &mask, argv[0]) < 0
		|| !JS_IsFunction(ctx, argv[1])
		|| !(mask & 0x0F)) {
		return JS_ThrowTypeError(
			ctx,
			"tg.ai.registerProvider({ translate?, summarize?, rewrite?, "
			"transcribe? })");
	}
	Track(instance);
	const auto session = ScriptSession(instance);
	auto &data = State();
	const auto id = ++data.nextProvider;
	data.providers.emplace(id, Provider{
		.owner = instance,
		.instance = base::make_weak(instance),
		.session = session.get(),
		.function = KeepFunction(instance, argv[1]),
		.capabilities = (mask & 0x0F),
	});
	Changed(session, mask);
	return JS_NewInt32(ctx, id);
}

void Remove(not_null<Instance*> instance, int id) {
	auto &data = State();
	const auto i = data.providers.find(id);
	if (i == end(data.providers) || i->second.owner != instance.get()) {
		return;
	}
	const auto weak = i->second.instance;
	const auto function = i->second.function;
	const auto session = i->second.session;
	const auto capabilities = i->second.capabilities;
	data.providers.erase(i);
	ForgetKept(weak, function);
	if (session) {
		Changed(session, capabilities);
	}
}

[[nodiscard]] JSValue TakeAnswer(
		JSContext *ctx,
		int argc,
		JSValueConst *argv) {
	const auto instance = Instance::From(ctx);
	auto callId = 0;
	if (!instance || argc < 1 || JS_ToInt32(ctx, &callId, argv[0]) < 0) {
		return JS_UNDEFINED;
	}
	const auto &waiting = State().waiting;
	const auto i = waiting.find(callId);
	if (i == end(waiting) || i->second.owner != instance) {
		return JS_UNDEFINED;
	}
	if (const auto taken = Take(callId)) {
		taken->answer(ctx, (argc > 1) ? argv[1] : JS_UNDEFINED);
	}
	return JS_UNDEFINED;
}

JSValue NativeAi(
		JSContext *ctx,
		JSValueConst thisValue,
		int argc,
		JSValueConst *argv,
		int magic) {
	switch (magic) {
	case 0: return Register(ctx, argc, argv);
	case 1: {
		const auto instance = Instance::From(ctx);
		auto id = 0;
		if (instance
			&& argc > 0
			&& JS_IsNumber(argv[0])
			&& !JS_ToInt32(ctx, &id, argv[0])) {
			Remove(instance, id);
		}
		return JS_UNDEFINED;
	}
	case 2: return TakeAnswer(ctx, argc, argv);
	}
	return JS_UNDEFINED;
}

constexpr auto kTypings = std::string_view(R"TS(
declare module 'tele' {
  export interface Tg {
    readonly ai: Ai
  }

  export interface AiSource {
    chatId: bigint | null
    messageId: number | null
  }

  export interface AiTranslateInput extends AiSource {
    text: string
    entities: tl.TypeMessageEntity[]
    to: string
    tone: string | null
  }

  export interface AiSummarizeInput extends AiSource {
    text: string
    entities: tl.TypeMessageEntity[]
    to: string | null
    tone: string | null
  }

  export interface AiRewriteStyle {
    tone: string | null
    title: string | null
    prompt: string | null
    proofread: boolean
    emojify: boolean
    translateTo: string | null
  }

  export interface AiRewriteInput {
    text: string
    entities: tl.TypeMessageEntity[]
    style: AiRewriteStyle
  }

  export interface AiTranscribeInput extends AiSource {
    audio: Uint8Array
    mimeType: string
    duration: number
    kind: 'voice' | 'round'
  }

  export interface AiContext {
    signal: AbortSignal
  }

  export type AiResult = InputText | Promise<InputText>

  export interface AiProvider {
    translate?(input: AiTranslateInput, context: AiContext): AiResult
    summarize?(input: AiSummarizeInput, context: AiContext): AiResult
    rewrite?(input: AiRewriteInput, context: AiContext): AiResult
    transcribe?(
      input: AiTranscribeInput,
      context: AiContext,
    ): string | Promise<string>
  }

  export interface Ai {
    registerProvider(provider: AiProvider): Disposer
  }
}
)TS");

} // namespace

bool AiProvides(
		not_null<Main::Session*> session,
		AiCapability capability) {
	return FindProvider(session, capability) != 0;
}

bool AiPremium(
		not_null<Main::Session*> session,
		AiCapability capability) {
	return session->premium() || AiProvides(session, capability);
}

bool AiPremium(not_null<PeerData*> peer, AiCapability capability) {
	return Secret::IsSecretPeer(peer)
		? peer->session().premium()
		: AiPremium(&peer->session(), capability);
}

rpl::producer<bool> AiPremiumValue(
		not_null<PeerData*> peer,
		AiCapability capability) {
	return Secret::IsSecretPeer(peer)
		? Data::AmPremiumValue(&peer->session())
		: AiPremiumValue(&peer->session(), capability);
}

std::unique_ptr<Ui::TranslateProvider> AiTranslateProvider(
		not_null<Main::Session*> session) {
	if (CreatingFallback || !AiProvides(session, AiCapability::Translate)) {
		return nullptr;
	}
	++CreatingFallback;
	auto fallback = Ui::CreateTranslateProvider(session);
	--CreatingFallback;
	return std::make_unique<ScriptTranslateProvider>(
		session,
		std::move(fallback));
}

rpl::producer<bool> AiPremiumValue(
		not_null<Main::Session*> session,
		AiCapability capability) {
	auto provides = rpl::single(rpl::empty) | rpl::then(rpl::merge(
		State().changes.events(
		) | rpl::filter([=](not_null<Main::Session*> changed) {
			return (changed == session);
		}) | rpl::to_empty,
		NoAiChanges()
	)) | rpl::map([=] {
		return AiProvides(session, capability);
	});
	return rpl::combine(
		Data::AmPremiumValue(session),
		std::move(provides)
	) | rpl::map([](bool premium, bool provides) {
		return premium || provides;
	}) | rpl::distinct_until_changed();
}

bool AiAnswerRequest(
		not_null<Main::Session*> session,
		std::string_view method,
		std::string_view bytes,
		Fn<void(mtpBuffer)> deliver) {
	using Handler = bool(*)(
		not_null<Main::Session*>,
		int,
		std::string_view,
		Fn<void(mtpBuffer)>);
	auto capability = AiCapability::Translate;
	auto handler = Handler(nullptr);
	if (method == "messages.translateText") {
		if (!RoutingTranslate) {
			return false;
		}
		handler = Translate;
	} else if (method == "messages.summarizeText") {
		if (SecretRequest(session, bytes, true)) {
			return false;
		}
		capability = AiCapability::Summarize;
		handler = Summarize;
	} else if (method == "messages.composeMessageWithAI") {
		if (SecretChatOpen(session)) {
			return false;
		}
		capability = AiCapability::Rewrite;
		handler = Rewrite;
	} else if (method == "messages.transcribeAudio") {
		if (SecretRequest(session, bytes, false)) {
			return false;
		}
		capability = AiCapability::Transcribe;
		handler = Transcribe;
	} else {
		return false;
	}
	const auto providerId = FindProvider(session, capability);
	if (!providerId) {
		return false;
	}
	const auto finish = [=](mtpBuffer buffer) {
		crl::on_main(session, [=] {
			deliver(buffer);
		});
	};
	crl::on_main(session, [=, request = std::string(bytes)] {
		if (!handler(session, providerId, request, finish)) {
			finish(ErrorBuffer("AI_PROVIDER_FAILED"));
		}
	});
	return true;
}

void AddAiNatives(JSContext *ctx, JSValueConst natives) {
	AddNatives(ctx, natives, {
		{ "aiRegister", NativeAi, 2, 0 },
		{ "aiRemove", NativeAi, 1, 1 },
		{ "aiAnswer", NativeAi, 2, 2 },
	});
}

std::string_view AiTypings() {
	return kTypings;
}

} // namespace Tele::Scripting
