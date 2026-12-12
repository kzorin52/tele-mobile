#pragma once

#include "mtproto/core_types.h"
#include "tele/scripting/tele_script_engine.h"

#include <rpl/producer.h>

#include <memory>
#include <string_view>

class PeerData;

namespace Main {
class Session;
} // namespace Main

namespace Ui {
class TranslateProvider;
} // namespace Ui

namespace Tele::Scripting {

enum class AiCapability : uchar {
	Translate,
	Summarize,
	Rewrite,
	Transcribe,
};

[[nodiscard]] bool AiProvides(
	not_null<Main::Session*> session,
	AiCapability capability);
[[nodiscard]] bool AiPremium(
	not_null<Main::Session*> session,
	AiCapability capability);
[[nodiscard]] rpl::producer<bool> AiPremiumValue(
	not_null<Main::Session*> session,
	AiCapability capability);
[[nodiscard]] bool AiPremium(
	not_null<PeerData*> peer,
	AiCapability capability);
[[nodiscard]] rpl::producer<bool> AiPremiumValue(
	not_null<PeerData*> peer,
	AiCapability capability);
[[nodiscard]] std::unique_ptr<Ui::TranslateProvider> AiTranslateProvider(
	not_null<Main::Session*> session);

[[nodiscard]] bool AiAnswerRequest(
	not_null<Main::Session*> session,
	std::string_view method,
	std::string_view bytes,
	Fn<void(mtpBuffer)> deliver);

void AddAiNatives(JSContext *ctx, JSValueConst natives);
[[nodiscard]] std::string_view AiTypings();

} // namespace Tele::Scripting
