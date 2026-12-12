#pragma once

namespace Ui {
struct WhoReadContent;
} // namespace Ui

namespace Tele {

[[nodiscard]] QString SeenReactedText(const Ui::WhoReadContent &content);
[[nodiscard]] QString SeenReactedMaxText(const Ui::WhoReadContent &content);

} // namespace Tele
