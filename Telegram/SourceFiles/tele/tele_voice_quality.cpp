#include "tele/tele_voice_quality.h"

#include "tele/tele_options.h"

namespace Tele {
namespace {

constexpr auto kHighBitrate = 128000;

} // namespace

int VoiceBitrate(int bitrate) {
	return VoiceQuality() ? kHighBitrate : bitrate;
}

} // namespace Tele
