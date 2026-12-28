#pragma once

namespace Main {
class Session;
} // namespace Main

namespace Ui {
class TranslateProvider;
} // namespace Ui

namespace Tele::Mobile {

[[nodiscard]] std::unique_ptr<Ui::TranslateProvider> WithServerTranslation(
	not_null<Main::Session*> session,
	std::unique_ptr<Ui::TranslateProvider> local);

} // namespace Tele::Mobile
