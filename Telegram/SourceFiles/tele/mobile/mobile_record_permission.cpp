#include "tele/mobile/mobile_record_permission.h"

#include "base/platform/base_platform_info.h"
#include "lang/lang_keys.h"
#include "platform/platform_specific.h"
#include "tele/tele_lowercase.h"
#include "ui/boxes/confirm_box.h"
#include "ui/layers/show.h"

namespace Tele::Mobile {
namespace {

using Type = Platform::PermissionType;
using Status = Platform::PermissionStatus;

void Request(
		std::shared_ptr<Ui::Show> show,
		Type type,
		Fn<void()> granted) {
	const auto status = Platform::GetPermissionStatus(type);
	if (status == Status::Granted) {
		if (granted) {
			granted();
		}
	} else if (status == Status::Denied) {
		ShowPermissionDenied(show, type);
	} else {
		Platform::RequestPermission(type, [=](Status status) {
			if (status == Status::Denied) {
				ShowPermissionDenied(show, type);
			} else if (status == Status::Granted && granted) {
				granted();
			}
		});
	}
}

[[nodiscard]] bool Allowed(Type type) {
	return !Platform::IsMobile()
		|| (Platform::GetPermissionStatus(type) == Status::Granted);
}

} // namespace

void ShowPermissionDenied(std::shared_ptr<Ui::Show> show, Type type) {
	show->showBox(Ui::MakeConfirmBox({
		.text = (type == Type::Microphone)
			? Lower(u"Allow microphone access in Settings."_q)
			: Lower(u"Allow camera access in Settings."_q),
		.confirmed = [=](Fn<void()> close) {
			Platform::OpenSystemSettingsForPermission(type);
			close();
		},
		.confirmText = tr::lng_menu_settings(),
	}));
}

bool RecordRefused(std::shared_ptr<Ui::Show> show, bool video) {
	if (!Allowed(Type::Microphone)) {
		Request(show, Type::Microphone, video
			? Fn<void()>([=] { Request(show, Type::Camera, nullptr); })
			: nullptr);
		return true;
	}
	if (!video || Allowed(Type::Camera)) {
		return false;
	}
	Request(show, Type::Camera, nullptr);
	return true;
}

} // namespace Tele::Mobile
