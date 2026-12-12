#include "tele/tele_streaming_audio.h"

#include "data/data_audio_msg_id.h"
#include "media/audio/media_audio.h"

namespace Tele {

bool MixerDroppedAudio(const AudioMsgId &audio) {
	const auto mixer = Media::Player::mixer();
	return !mixer || (mixer->currentState(audio.type()).id != audio);
}

} // namespace Tele
