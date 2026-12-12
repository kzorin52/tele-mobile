#pragma once

#include "ui/image/image_prepare.h"

class DocumentData;

namespace Data {
class Session;
class Reactions;
struct ReactionId;
} // namespace Data

namespace Ui {
class ChatStyle;
struct BubblePattern;
enum class CachedCornerRadius;
} // namespace Ui

namespace Ui::Text {
class CustomEmoji;
struct QuotePaintCache;
struct IsolatedEmoji;
} // namespace Ui::Text

namespace style {
struct QuoteStyle;
} // namespace style

namespace Tele {

class ShotSharpScope final {
public:
	ShotSharpScope(int ratio, not_null<const Ui::ChatStyle*> st);
	~ShotSharpScope();

private:
	int _was = 0;

};

[[nodiscard]] int ShotSharpRatio();
[[nodiscard]] int ShotPixelRatio();

class ShotEmojiScope final {
public:
	ShotEmojiScope();
	~ShotEmojiScope();

};

[[nodiscard]] std::array<QImage, 4> ShotCornersMask(int radius, int ratio);
[[nodiscard]] const std::array<QImage, 4> &ShotRadiusMask(
	int radius,
	int ratio);
[[nodiscard]] const std::array<QImage, 4> &ShotCachedCornersMasks(
	Ui::CachedCornerRadius radius);
[[nodiscard]] QImage ShotRound(
	QImage &&image,
	ImageRoundRadius radius,
	RectParts corners = RectPart::AllCorners);
[[nodiscard]] QImage ShotRound(QImage &&image, Images::Options options);
[[nodiscard]] QImage ShotPrepare(
	QImage image,
	int w,
	int h,
	const Images::PrepareArgs &args);
[[nodiscard]] inline QImage ShotPrepare(
		QImage image,
		QSize size,
		const Images::PrepareArgs &args) {
	return ShotPrepare(std::move(image), size.width(), size.height(), args);
}
[[nodiscard]] std::unique_ptr<Ui::BubblePattern> ShotBubblePattern(
	const Ui::BubblePattern &original,
	not_null<const Ui::ChatStyle*> st,
	int ratio);
void ValidateShotQuotePaintCache(
	Ui::Text::QuotePaintCache &cache,
	const style::QuoteStyle &st);
void ValidateShotTextQuotes(not_null<const Ui::ChatStyle*> st);
[[nodiscard]] bool PaintShotReaction(
	QPainter &p,
	not_null<Data::Reactions*> reactions,
	const Data::ReactionId &id,
	QRect rect);
[[nodiscard]] bool PaintShotLargeEmoji(
	QPainter &p,
	const Ui::Text::IsolatedEmoji &emoji,
	QPoint position,
	QSize size,
	int skip);
[[nodiscard]] bool PaintShotSticker(
	QPainter &p,
	not_null<DocumentData*> document,
	QRect rect,
	QSize size,
	QColor colored,
	bool mirror);
[[nodiscard]] std::unique_ptr<Ui::Text::CustomEmoji> WrapShotEmoji(
	std::unique_ptr<Ui::Text::CustomEmoji> emoji,
	not_null<Data::Session*> owner,
	uint64 documentId,
	int frameSize);

} // namespace Tele
