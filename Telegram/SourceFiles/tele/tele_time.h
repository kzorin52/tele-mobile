#pragma once

#include "ui/text/text_entity.h"

class HistoryItem;

namespace Tele {

[[nodiscard]] QString FormatMessageTime(const QTime &time);
[[nodiscard]] QString FormatMessageSavedFromDate(const QDateTime &dateTime);
[[nodiscard]] QString FormatForwardOriginalDate(TimeId date);
[[nodiscard]] TextWithEntities WithServiceTime(
	not_null<const HistoryItem*> item,
	const TextWithEntities &text);

} // namespace Tele
