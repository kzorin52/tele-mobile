#pragma once

#include "media/audio/media_audio_loader.h"

namespace Media {
class AbstractAudioFFMpegLoader;
} // namespace Media

class AudioMsgId;
struct SwrContext;

namespace Tele {

struct MusicAudio {
	static void Prepare(Media::AudioPlayerLoader *loader, const AudioMsgId &id);
	static void Configure(Media::AbstractAudioFFMpegLoader &loader);
	[[nodiscard]] static int Init(SwrContext *context, bool music);
	[[nodiscard]] static auto Drain(Media::AbstractAudioFFMpegLoader &loader)
		-> std::optional<Media::AudioPlayerLoader::ReadResult>;
};

} // namespace Tele
