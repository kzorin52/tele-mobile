#pragma once

namespace Main {
class Session;
} // namespace Main

namespace Ui {
class Show;
} // namespace Ui

namespace Tele::Scripting {

void ShowScriptApproval(
	std::shared_ptr<Ui::Show> show,
	not_null<Main::Session*> session,
	const QString &id);
[[nodiscard]] QString DescribeGrant(const QString &grant);

} // namespace Tele::Scripting
