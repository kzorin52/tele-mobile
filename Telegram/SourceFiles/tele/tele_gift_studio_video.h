#pragma once

namespace Tele::GiftStudio {

enum class VideoFormat {
	Mp4,
	Webm,
};

struct VideoJob {
	VideoFormat format = VideoFormat::Mp4;
	QSize size;
	float64 fps = 30.;
	int frames = 0;
	Fn<QImage(int index)> frame;
	int64 bitrate = 0;
	int crf = 30;
};

[[nodiscard]] bool VideoFormatAvailable(VideoFormat format);
[[nodiscard]] QByteArray EncodeVideo(const VideoJob &job, Fn<bool()> alive);
[[nodiscard]] QByteArray EncodeWebmSticker(
	VideoJob job,
	int64 maxBytes,
	Fn<bool()> alive);

} // namespace Tele::GiftStudio
