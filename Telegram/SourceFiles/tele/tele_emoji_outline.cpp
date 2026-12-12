#include "tele/tele_emoji_outline.h"

#include "tele/tele_options.h"

namespace Tele {

int LargeEmojiOutline(int outline) {
	return NoEmojiOutline() ? 0 : outline;
}

} // namespace Tele
