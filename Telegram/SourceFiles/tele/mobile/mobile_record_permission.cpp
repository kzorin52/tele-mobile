#include "tele/mobile/mobile_record_permission.h"

#include "base/platform/base_platform_info.h"
#include "chat_helpers/compose/compose_show.h"
#include "lang/lang_keys.h"
#include "platform/platform_specific.h"
#include "tele/tele_lowercase.h"
#include "ui/boxes/confirm_box.h"

namespace Tele::Mobile {
namespace {

void ShowDenied(const std::shared_ptr<ChatHelpers::Show> &show) {
	show->showBox(Ui::MakeConfirmBox({
		.text = Lower(u"Allow microphone access in Settings."_q),
		.confirmed = [](Fn<void()> close) {
			Platform::OpenSystemSettingsForPermission(
				Platform::PermissionType::Microphone);
			close();
		},
		.confirmText = tr::lng_menu_settings(),
	}));
}

} // namespace

bool MicrophoneRefused(std::shared_ptr<ChatHelpers::Show> show) {
	if (!Platform::IsIOS()) {
		return false;
	}
	using Status = Platform::PermissionStatus;
	const auto type = Platform::PermissionType::Microphone;
	const auto status = Platform::GetPermissionStatus(type);
	if (status == Status::CanRequest) {
		Platform::RequestPermission(type, [=](Status status) {
			if (status == Status::Denied) {
				ShowDenied(show);
			}
		});
	} else if (status == Status::Denied) {
		ShowDenied(show);
	}
	return (status != Status::Granted);
}

} // namespace Tele::Mobile
