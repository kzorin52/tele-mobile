#pragma once

namespace Tele::Mobile {

[[nodiscard]] QString PhoneText(const QString &text);
[[nodiscard]] QString TouchText(QString text);
[[nodiscard]] QString ShowInFolderText();
[[nodiscard]] rpl::producer<QString> ShowNotifications();
[[nodiscard]] QString SelectTextText();
[[nodiscard]] rpl::producer<QString> BiometricsUnlock();
[[nodiscard]] rpl::producer<QString> BiometricsUnlockAbout();
[[nodiscard]] rpl::producer<QString> BiometricsAfterPasscode();

[[nodiscard]] rpl::producer<QString> UseLocalTranslation();
[[nodiscard]] rpl::producer<QString> UseLocalTranslationAbout();

} // namespace Tele::Mobile
