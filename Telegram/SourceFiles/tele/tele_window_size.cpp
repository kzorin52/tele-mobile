#include "tele/tele_window_size.h"

#include "tele/tele_options.h"
#include "ui/style/style_core_scale.h"

namespace Tele {
namespace {

constexpr auto kSmallSide = 256;

} // namespace

int WindowMinWidth(int width) {
	return SmallWindow()
		? std::min(width, style::ConvertScale(kSmallSide))
		: width;
}

int WindowMinHeight(int height) {
	return SmallWindow()
		? std::min(height, style::ConvertScale(kSmallSide))
		: height;
}

} // namespace Tele
