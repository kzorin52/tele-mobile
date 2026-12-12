#pragma once

class AudioMsgId;

namespace Tele {

[[nodiscard]] bool MixerDroppedAudio(const AudioMsgId &audio);

} // namespace Tele
