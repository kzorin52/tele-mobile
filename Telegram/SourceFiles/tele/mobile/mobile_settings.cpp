#include "tele/mobile/mobile_settings.h"

#include "base/flat_set.h"
#include "base/platform/base_platform_info.h"
#include "tele/tele_options.h"

namespace Tele::Mobile {

bool SettingShown(const QString &id) {
	if (!::Platform::IsMobile()) {
		return true;
	}
	static const auto hidden = base::flat_set<QString>{
		u"tele-check-updates"_q,
		u"tele-download-folder"_q,
		u"tele-open-folder"_q,
		QString::fromLatin1(kOptionAllowScreenCapture),
		QString::fromLatin1(kOptionAppLinks),
		QString::fromLatin1(kOptionAttachMenuClick),
		QString::fromLatin1(kOptionAutoUpdate),
		QString::fromLatin1(kOptionButtonPayloads),
		QString::fromLatin1(kOptionClassicUpdateButton),
		QString::fromLatin1(kOptionComposerIndentation),
		QString::fromLatin1(kOptionCopyFilePath),
		QString::fromLatin1(kOptionCycleCodeFormatting),
		QString::fromLatin1(kOptionDownloadsMaxAge),
		QString::fromLatin1(kOptionDownloadsMaxSize),
		QString::fromLatin1(kOptionDownloadsPerChat),
		QString::fromLatin1(kOptionEmojiPanelClick),
		QString::fromLatin1(kOptionFoldersPlaceholder),
		QString::fromLatin1(kOptionIndentSelectedLines),
		QString::fromLatin1(kOptionRoundedWindowCorners),
		QString::fromLatin1(kOptionScreenshotSecretMedia),
		QString::fromLatin1(kOptionScrollStats),
		QString::fromLatin1(kOptionScrollZoom),
		QString::fromLatin1(kOptionSelectChats),
		QString::fromLatin1(kOptionSmallWindow),
		QString::fromLatin1(kOptionSmoothScroll),
		QString::fromLatin1(kOptionTitleTemplate),
		QString::fromLatin1(kOptionTrayIcon),
		QString::fromLatin1(kOptionViewerMouseBack),
		QString::fromLatin1(kOptionWindowTitleTemplate),
	};
	return !hidden.contains(id);
}

} // namespace Tele::Mobile
