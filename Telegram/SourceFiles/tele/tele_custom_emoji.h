#pragma once

class HistoryItem;
struct ClickContext;

namespace Tele {

[[nodiscard]] bool CustomEmojiClickable(QStringView data);
void OpenCustomEmoji(QStringView data, ClickContext context);
[[nodiscard]] ClickHandlerPtr MakeCustomEmojiLink(DocumentId id);
void ForEachRichPageCustomEmoji(
	not_null<HistoryItem*> item,
	Fn<void(DocumentId)> callback);

} // namespace Tele
