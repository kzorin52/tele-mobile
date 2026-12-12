#pragma once

#include "tele/scripting/tele_script_engine.h"

class DocumentData;

namespace Main {
class Session;
} // namespace Main

namespace Data {
class StickersSet;
} // namespace Data

namespace InlineBots {
class Result;
} // namespace InlineBots

namespace ChatHelpers {
class Show;
} // namespace ChatHelpers

namespace Tele::Scripting {

void AddPanelsNatives(JSContext *ctx, JSValueConst natives);
[[nodiscard]] std::string_view PanelsTypings();

[[nodiscard]] rpl::producer<> PanelSetsChanged();
[[nodiscard]] std::vector<not_null<Data::StickersSet*>> PanelStickerSets(
	not_null<Main::Session*> session);
[[nodiscard]] std::vector<not_null<Data::StickersSet*>> PanelEmojiSets(
	not_null<Main::Session*> session);
[[nodiscard]] bool IsPanelSet(uint64 setId);
[[nodiscard]] bool PanelStickerChosen(
	std::shared_ptr<ChatHelpers::Show> show,
	uint64 setId,
	not_null<DocumentData*> document,
	Fn<void(not_null<DocumentData*>)> send);

void SearchPanelGifs(not_null<Main::Session*> session, const QString &query);
[[nodiscard]] rpl::producer<QString> PanelGifsUpdated(
	not_null<Main::Session*> session);
[[nodiscard]] std::vector<std::shared_ptr<InlineBots::Result>> PanelGifResults(
	not_null<Main::Session*> session,
	const QString &query);
[[nodiscard]] bool IsPanelGif(const InlineBots::Result *result);
[[nodiscard]] bool PanelGifChosen(
	std::shared_ptr<ChatHelpers::Show> show,
	const InlineBots::Result *result,
	Fn<void(not_null<DocumentData*>)> send);

} // namespace Tele::Scripting
