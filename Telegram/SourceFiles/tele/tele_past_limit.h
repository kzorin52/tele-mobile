#pragma once

#include "data/stickers/data_stickers_set.h"

namespace Main {
class Session;
} // namespace Main

namespace Tele {

void SetupMediaPastLimit(not_null<Main::Session*> session);

[[nodiscard]] const Data::SavedGifs &SavedGifsPastLimit(
	not_null<Main::Session*> session,
	const Data::SavedGifs &saved);
[[nodiscard]] Data::StickersSet *FavedSetPastLimit(
	not_null<Main::Session*> session,
	const Data::StickersSets &sets);
[[nodiscard]] bool IsSavedGifPastLimit(not_null<const DocumentData*> document);
[[nodiscard]] bool IsFavedPastLimit(not_null<const DocumentData*> document);
bool ForgetPastLimit(not_null<DocumentData*> document);

} // namespace Tele
