#pragma once

namespace ChatHelpers {
class Show;
} // namespace ChatHelpers

namespace Tele::Mobile {

[[nodiscard]] bool MicrophoneRefused(
	std::shared_ptr<ChatHelpers::Show> show);

} // namespace Tele::Mobile
