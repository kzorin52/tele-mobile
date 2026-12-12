#pragma once

#include "tele/tele_gift_grid_cell.h"

namespace Tele::GiftGrid {

struct ExportItem {
	int index = 0;
	Cell cell;
	Resolved resolved;
	QByteArray sticker;
};

struct ExportOptions {
	int scale = 1;
	bool transparent = false;
	bool frame = false;
};

struct Scene;

[[nodiscard]] QSize ExportSize(
	not_null<Library*> library,
	int count,
	const ExportOptions &options);
[[nodiscard]] std::shared_ptr<const Scene> PrepareScene(
	not_null<Library*> library,
	const std::vector<ExportItem> &items,
	int count,
	const ExportOptions &options);
[[nodiscard]] bool SceneAnimated(const std::shared_ptr<const Scene> &scene);
[[nodiscard]] QSize SceneSize(const std::shared_ptr<const Scene> &scene);

[[nodiscard]] QImage RenderStill(const std::shared_ptr<const Scene> &scene);
[[nodiscard]] QByteArray EncodeSceneGif(
	const std::shared_ptr<const Scene> &scene,
	Fn<void(int, int)> progress,
	Fn<bool()> alive);
[[nodiscard]] QByteArray EncodeSceneMp4(
	const std::shared_ptr<const Scene> &scene,
	Fn<void(int, int)> progress,
	Fn<bool()> alive);
[[nodiscard]] QSize SceneMp4Size(const std::shared_ptr<const Scene> &scene);

} // namespace Tele::GiftGrid
