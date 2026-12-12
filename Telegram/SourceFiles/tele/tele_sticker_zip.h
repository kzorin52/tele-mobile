#pragma once

#include "ui/controls/download_bar.h"

class DocumentData;

namespace Main {
class SessionShow;
} // namespace Main

namespace ChatHelpers {
class Show;
} // namespace ChatHelpers

namespace Ui {
class PopupMenu;
} // namespace Ui

namespace Window {
class SessionController;
} // namespace Window

namespace Tele {

struct StickerZipItem {
	not_null<DocumentData*> document;
	QStringList emoji;
};

struct StickerZipSet {
	QString title;
	QString shortName;
	std::vector<StickerZipItem> items;
};

[[nodiscard]] rpl::producer<Ui::DownloadBarContent> WithStickerZipBarContent(
	rpl::producer<Ui::DownloadBarContent> upstream);
[[nodiscard]] rpl::producer<Ui::DownloadBarProgress> WithStickerZipBarProgress(
	rpl::producer<Ui::DownloadBarProgress> upstream);
[[nodiscard]] bool StickerZipBarClicked(
	not_null<Window::SessionController*> controller);
[[nodiscard]] QString NormalizeStickerZipSettings(const QString &value);

void AddStickerZipAction(
	not_null<Ui::PopupMenu*> menu,
	std::shared_ptr<ChatHelpers::Show> show,
	Fn<StickerZipSet()> collect);
bool AddStickerSaveActions(
	not_null<Ui::PopupMenu*> menu,
	std::shared_ptr<Main::SessionShow> show,
	DocumentData *document);

} // namespace Tele
