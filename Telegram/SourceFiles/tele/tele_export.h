#pragma once

namespace Export {
struct MediaSettings;
} // namespace Export

namespace Ui {
class VerticalLayout;
class Checkbox;
} // namespace Ui

namespace Tele {

[[nodiscard]] int ExportMessagesInFile(int count);
[[nodiscard]] int ExportFileChunkSize(int size);

// True when the file must be skipped by the total media limit,
// otherwise the file is counted in downloaded.
[[nodiscard]] bool ExportOverTotalLimit(
	const Export::MediaSettings &media,
	int64 &downloaded,
	int64 size);

void AddExportTotalLimit(
	not_null<Ui::VerticalLayout*> container,
	bool enabled,
	int64 limit,
	Fn<void(bool enabled, int64 limit)> changed);

void AddExportStoriesFollow(
	not_null<Ui::VerticalLayout*> container,
	not_null<Ui::Checkbox*> stories,
	bool checked,
	Fn<void(bool)> changed);

} // namespace Tele
