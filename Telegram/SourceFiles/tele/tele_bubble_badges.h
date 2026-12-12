#pragma once

class PeerData;

namespace Ui::Text {
class String;
struct MarkedContext;
} // namespace Ui::Text

namespace style {
struct TextStyle;
} // namespace style

namespace Tele {

[[nodiscard]] uint64 BubbleBadgesKey(not_null<PeerData*> peer);
[[nodiscard]] int BubbleCheckWidth(uint64 badges);
void PaintBubbleCheck(QPainter &p, int left, int top, const QColor &color);
void SetBubbleName(
	Ui::Text::String &name,
	not_null<PeerData*> peer,
	uint64 badges,
	Fn<void()> repaint);

// Forwarded and reply headers: the verify icon before the name and the
// checkmark after it, as text objects of the header itself.
[[nodiscard]] TextWithEntities BadgedHeaderName(
	PeerData *peer,
	TextWithEntities name);
[[nodiscard]] Ui::Text::MarkedContext WithBadgeObjects(
	Ui::Text::MarkedContext context,
	const style::TextStyle &st);

} // namespace Tele
