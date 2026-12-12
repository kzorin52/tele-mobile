#pragma once

struct TextWithEntities;

namespace Iv {
struct RichPageBlocksSlice;
} // namespace Iv

namespace Tele {

[[nodiscard]] bool SkipLinkOnCopy(
	const TextWithEntities &text,
	int offset,
	int length);
void CleanCopiedLinks(Iv::RichPageBlocksSlice &slice);

} // namespace Tele
