#include "tele/tele_editor_brush.h"

#include "tele/tele_options.h"

namespace Tele {
namespace {

// the smallest ratio the photo editor still saves (it drops 0)
constexpr auto kThinBrushRatio = 1.5 / 100000;

} // namespace

float64 MinBrushRatio(float64 ratio) {
	return ThinBrush() ? kThinBrushRatio : ratio;
}

} // namespace Tele
