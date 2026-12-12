#include "tele/tele_bubble_padding.h"

#include "tele/tele_options.h"
#include "ui/style/style_core_scale.h"
#include "styles/style_chat.h"

namespace Tele {

void ApplyBubblePadding() {
	if (!BubblePadding()) {
		return;
	}
	// the style object behind st::msgPadding is mutable, only the reference is const
	const_cast<style::margins&>(st::msgPadding) = style::margins(
		style::ConvertScale(13),
		style::ConvertScale(7),
		style::ConvertScale(13),
		style::ConvertScale(8));
}

} // namespace Tele
