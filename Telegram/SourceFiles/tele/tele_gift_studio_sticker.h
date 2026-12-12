#pragma once

namespace ChatHelpers {
class Show;
} // namespace ChatHelpers

namespace Tele::GiftStudio {

enum class StickerKind {
	Tgs,
	Webm,
};

inline constexpr auto kTgsStickerLimit = 64 * 1024;
inline constexpr auto kWebmStickerLimit = 256 * 1024;

void ShowAddToStickerSet(
	std::shared_ptr<ChatHelpers::Show> show,
	QByteArray bytes,
	StickerKind kind,
	crl::time duration,
	QString emoji);

} // namespace Tele::GiftStudio
