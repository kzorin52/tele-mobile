#pragma once

namespace Main {
class Session;
} // namespace Main

namespace Dialogs::TopBarSuggestions {
struct Spec;
} // namespace Dialogs::TopBarSuggestions

namespace Tele {

void SetupRateLimits(not_null<Main::Session*> session);
[[nodiscard]] rpl::producer<> RateLimitBarChanges(
	not_null<Main::Session*> session);
[[nodiscard]] Dialogs::TopBarSuggestions::Spec MakeRateLimitSpec();

} // namespace Tele
