/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "platform/mobile/notification_settings_mobile.h"

#include "platform/platform_mobile_notifications.h"
#include "platform/platform_mobile_push.h"
#include "settings/settings_common.h"
#include "tele/tele_lowercase.h"
#include "ui/vertical_list.h"
#include "ui/widgets/buttons.h"
#include "ui/wrap/slide_wrap.h"
#include "ui/wrap/vertical_layout.h"
#include "styles/style_menu_icons.h"
#include "styles/style_settings.h"

namespace Platform {
namespace {

using MobileNotifications::Permission;
using MobilePush::State;

[[nodiscard]] QString PushText(State state) {
	return (state == State::Ready)
		? Tele::Lower(u"Notifications arrive even when tele is closed. "
			"Their text goes through your phone's push service unless you "
			"turn off the message preview below."_q)
		: (state == State::Unavailable)
		? Tele::Lower(u"This copy of tele is signed without push "
			"notifications, so new messages show up only while tele is "
			"running or shortly after you leave it."_q)
		: QString();
}

} // namespace

void AddNotificationAccess(not_null<Ui::VerticalLayout*> container) {
	const auto wrap = container->add(
		object_ptr<Ui::SlideWrap<Ui::VerticalLayout>>(
			container,
			object_ptr<Ui::VerticalLayout>(container)));
	const auto inner = wrap->entity();
	const auto button = Settings::AddButtonWithIcon(
		inner,
		rpl::single(Tele::Lower(u"Allow notifications"_q)),
		st::settingsButton,
		{ &st::menuIconNotifications });
	const auto denied = button->lifetime().make_state<bool>(false);
	button->setClickedCallback([=] {
		if (*denied) {
			MobileNotifications::OpenSettings();
		} else {
			MobileNotifications::RequestPermission();
		}
	});
	Ui::AddSkip(inner);
	Ui::AddDividerText(inner, rpl::single(Tele::Lower(
		u"Your phone doesn't let tele show notifications yet."_q)));
	Ui::AddSkip(inner);
	wrap->toggle(false, anim::type::instant);

	const auto about = container->add(
		object_ptr<Ui::SlideWrap<Ui::VerticalLayout>>(
			container,
			object_ptr<Ui::VerticalLayout>(container)));
	Ui::AddDividerText(
		about->entity(),
		MobilePush::StateValue() | rpl::map(PushText));
	Ui::AddSkip(about->entity());
	about->toggle(false, anim::type::instant);

	rpl::combine(
		MobileNotifications::PermissionValue(),
		MobilePush::StateValue()
	) | rpl::on_next([=](Permission permission, State state) {
		*denied = (permission == Permission::Denied);
		wrap->toggle(
			permission != Permission::Allowed,
			anim::type::instant);
		about->toggle(
			(permission == Permission::Allowed) && (state != State::Unknown),
			anim::type::instant);
	}, container->lifetime());
}

} // namespace Platform
