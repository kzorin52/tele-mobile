#pragma once

namespace Tele::GiftStudio {

void LoadEmojiSticker(
	uint64 documentId,
	Fn<void(QByteArray)> done,
	Fn<void()> fail);

} // namespace Tele::GiftStudio
