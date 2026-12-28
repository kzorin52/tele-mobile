#pragma once

namespace Tele::Mobile {

enum class MediaSource {
	Ask,
	Library,
	Files,
	Camera,
};

struct MediaMenu {
	QString library;
	bool camera = false;
	Fn<void(MediaSource)> chosen;
	Fn<void()> cancelled;
};

void PreferMediaSource(MediaSource source);
[[nodiscard]] MediaSource TakePreferredMediaSource();

void ShowMediaMenu(QPointer<QWidget> parent, MediaMenu &&args);
[[nodiscard]] Fn<void()> ShowPreparingBox(
	Fn<float64()> progress,
	Fn<void()> cancel);
void ShowCameraDenied();
void ShowMediaFailed();

} // namespace Tele::Mobile
