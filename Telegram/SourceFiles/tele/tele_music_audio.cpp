#include "tele/tele_music_audio.h"

#include "media/audio/media_audio_ffmpeg_loader.h"
#include "tele/tele_volumes.h"

#include <alext.h>

namespace Tele {

void MusicAudio::Prepare(Media::AudioPlayerLoader *loader, const AudioMsgId &id) {
	if (id.type() == AudioMsgId::Type::Song
		&& HighQualityMusicEnabled()
		&& alIsExtensionPresent("AL_EXT_FLOAT32")) {
		static_cast<Media::AbstractAudioFFMpegLoader*>(loader)->_floatMusic = true;
	}
}

void MusicAudio::Configure(Media::AbstractAudioFFMpegLoader &loader) {
	if (loader._floatMusic) {
		loader._swrDstSampleFormat = AV_SAMPLE_FMT_FLT;
		loader._outputSampleSize = loader._outputChannels * sizeof(float);
		loader._outputFormat = (loader._outputChannels == 1)
			? AL_FORMAT_MONO_FLOAT32
			: AL_FORMAT_STEREO_FLOAT32;
	}
}

int MusicAudio::Init(SwrContext *context, bool music) {
	if (music) {
		av_opt_set_double(context, "rematrix_maxval", 1., 0);
		av_opt_set_int(context, "filter_size", 96, 0);
		av_opt_set_double(context, "cutoff", 0.985, 0);
	}
	return swr_init(context);
}

auto MusicAudio::Drain(Media::AbstractAudioFFMpegLoader &loader)
-> std::optional<Media::AudioPlayerLoader::ReadResult> {
	using Error = Media::AudioPlayerLoader::ReadError;
	if (!loader._floatMusic || !loader._swrContext
		|| loader._swrSrcRate == loader._swrDstRate
		|| loader._framesQueuedIndex >= 0) {
		return std::nullopt;
	}
	if (!loader.ensureResampleSpaceAvailable(1)) {
		return Error::Other;
	}
	const auto frame = loader._resampledFrame.get();
	const auto count = swr_convert(loader._swrContext,
		frame->extended_data, loader._resampledFrameCapacity, nullptr, 0);
	if (count < 0) {
		return Error::Other;
	} else if (count) {
		return loader.readOrBufferForFilter(frame, count);
	}
	return std::nullopt;
}

} // namespace Tele
