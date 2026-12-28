#pragma once

namespace Tele::Mobile {

[[nodiscard]] QString TouchText(QString text);
[[nodiscard]] QString ShowInFolderText();
[[nodiscard]] QString SelectTextText();
[[nodiscard]] rpl::producer<QString> FaceIdUnlock();
[[nodiscard]] rpl::producer<QString> FaceIdUnlockAbout();
[[nodiscard]] rpl::producer<QString> FaceIdAfterPasscode();

} // namespace Tele::Mobile
