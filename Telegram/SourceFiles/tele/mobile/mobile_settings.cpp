#include "tele/mobile/mobile_settings.h"

#include "base/flat_set.h"
#include "base/platform/base_platform_info.h"
#include "tele/tele_options.h"

namespace Tele::Mobile {

bool SettingShown(const QString &id) {
	if (!::Platform::IsIOS()) {
		return true;
	}
	static const auto hidden = base::flat_set<QString>{
		u"tele-check-updates"_q,
		u"tele-download-folder"_q,
		u"tele-mtp-console"_q,
		u"tele-mtp-inspector"_q,
		u"tele-open-folder"_q,
		u"tele-scripts"_q,
		u"tele-support"_q,
		QString::fromLatin1(kOptionAllowScreenCapture),
		QString::fromLatin1(kOptionAppIcon),
		QString::fromLatin1(kOptionAppLinks),
		QString::fromLatin1(kOptionAutoUpdate),
		QString::fromLatin1(kOptionCallButton),
		QString::fromLatin1(kOptionClassicUpdateButton),
		QString::fromLatin1(kOptionCopyFilePath),
		QString::fromLatin1(kOptionDownloadsMaxAge),
		QString::fromLatin1(kOptionDownloadsMaxSize),
		QString::fromLatin1(kOptionDownloadsPerChat),
		QString::fromLatin1(kOptionForceWallet),
		QString::fromLatin1(kOptionGroupCallButton),
		QString::fromLatin1(kOptionHideStakingOffer),
		QString::fromLatin1(kOptionIncomingTransfersBadge),
		QString::fromLatin1(kOptionIncomingTransfersNotify),
		QString::fromLatin1(kOptionMoneyHideBalances),
		QString::fromLatin1(kOptionNoMoney),
		QString::fromLatin1(kOptionNoWidgets),
		QString::fromLatin1(kOptionNoticesScripts),
		QString::fromLatin1(kOptionScreenshotSecretMedia),
		QString::fromLatin1(kOptionScrollStats),
		QString::fromLatin1(kOptionScrollZoom),
		QString::fromLatin1(kOptionSmallWindow),
		QString::fromLatin1(kOptionSmoothScroll),
		QString::fromLatin1(kOptionTitleTemplate),
		QString::fromLatin1(kOptionTonSitesInBrowser),
		QString::fromLatin1(kOptionTrayIcon),
		QString::fromLatin1(kOptionTrustedAppLinks),
		QString::fromLatin1(kOptionViewerMouseBack),
		QString::fromLatin1(kOptionWalletCopyWords),
		QString::fromLatin1(kOptionWalletKeepOld),
		QString::fromLatin1(kOptionWalletPrivateKeys),
		QString::fromLatin1(kOptionWalletRotate),
		QString::fromLatin1(kOptionWebAppsNoFullscreen),
		QString::fromLatin1(kOptionWindowTitleTemplate),
	};
	return !hidden.contains(id);
}

} // namespace Tele::Mobile
