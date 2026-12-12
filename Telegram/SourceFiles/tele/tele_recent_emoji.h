#pragma once

class History;
struct TextWithTags;

namespace Core {
struct RecentEmojiId;
} // namespace Core

namespace Ui {
struct PreparedList;
} // namespace Ui

namespace Tele {

class SentEmojiSkip final {
public:
	SentEmojiSkip();
	SentEmojiSkip(const SentEmojiSkip &) = delete;
	SentEmojiSkip &operator=(const SentEmojiSkip &) = delete;
	~SentEmojiSkip();
};

void RememberRecentEmoji(const Core::RecentEmojiId &id);
void CountSentEmoji(not_null<History*> history, const TextWithTags &text);
void CountSentEmoji(
	not_null<History*> history,
	const Ui::PreparedList &list);

} // namespace Tele
