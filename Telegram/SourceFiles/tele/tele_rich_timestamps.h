#pragma once

class HistoryItem;

namespace Tele {

[[nodiscard]] DocumentId RichTimestampDocumentId(const HistoryItem *item);

} // namespace Tele
