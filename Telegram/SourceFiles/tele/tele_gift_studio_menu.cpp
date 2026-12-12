#include "tele/tele_gift_studio_menu.h"

#include "chat_helpers/compose/compose_show.h"
#include "data/data_star_gift.h"
#include "main/main_session.h"
#include "settings/sections/settings_information.h"
#include "settings/settings_common.h"
#include "tele/tele_ghost.h"
#include "tele/tele_gift_studio.h"
#include "tele/tele_launch_flags.h"
#include "tele/tele_lowercase.h"
#include "tele/tele_menu_layout.h"
#include "tele/tele_notices.h"
#include "tele/tele_notices_section.h"
#include "tele/tele_options.h"
#include "tele/tele_side_menu.h"
#include "tele/tele_streamer_mode.h"
#include "ui/widgets/buttons.h"
#include "ui/widgets/shadow.h"
#include "ui/widgets/popup_menu.h"
#include "ui/wrap/vertical_layout.h"
#include "window/window_session_controller.h"
#include "styles/style_menu_icons.h"
#include "styles/style_window.h"
#include "styles/style_window_main_menu.h"

namespace Tele {

void AddGiftStudioAction(
		not_null<Ui::PopupMenu*> menu,
		std::shared_ptr<ChatHelpers::Show> show,
		const std::shared_ptr<Data::UniqueGift> &unique) {
	if (!GiftStudioMenu()
		|| OfflineForLaunch()
		|| !unique
		|| unique->slug.isEmpty()) {
		return;
	}
	const auto slug = unique->slug;
	menu->addAction(Lower(u"Open in gift studio"_q), [=] {
		if (const auto window = show->resolveWindow()) {
			ShowGiftStudio(window, slug);
		}
	}, &st::menuIconPalette);
}

void AddMainMenuItems(
		not_null<Ui::VerticalLayout*> menu,
		not_null<Window::SessionController*> controller) {
	const auto custom = MenuLayoutCustom(MenuKind::Side)
		&& !controller->session().supportMode();
	const auto ghost = custom || GhostInMenu();
	const auto streamer = custom || StreamerModeInMenu();
	const auto studio = (custom || GiftStudioMainMenu())
		&& !OfflineForLaunch();
	const auto notices = NoticesCentre();
	if (!ghost && !streamer && !studio && !notices) {
		return;
	}
	menu->add(
		object_ptr<Ui::PlainShadow>(menu),
		{ 0, st::mainMenuSkip, 0, st::mainMenuSkip });
	MarkSideMenuItem(menu, u"notifications"_q);
	if (notices) {
		const auto button = Settings::AddButtonWithIcon(
			menu,
			rpl::single(Lower(u"Notifications"_q)),
			st::mainMenuButton,
			{ &st::menuIconNotifications });
		button->setClickedCallback([=] {
			ShowNotices(controller);
		});
		Settings::Badge::AddUnread(
			button,
			NoticesUnreadValue(
				&controller->session()
			) | rpl::map([](int count) {
				return Settings::Badge::UnreadBadge{ .count = count };
			}));
	}
	MarkSideMenuItem(menu, u"ghost"_q);
	if (ghost) {
		AddGhostMenuToggle(menu);
	}
	MarkSideMenuItem(menu, u"streamer"_q);
	if (streamer) {
		AddStreamerMenuToggle(menu);
	}
	MarkSideMenuItem(menu, u"gift_studio"_q);
	if (studio) {
		Settings::AddButtonWithIcon(
			menu,
			rpl::single(Lower(u"Gift studio"_q)),
			st::mainMenuButton,
			{ &st::menuIconPalette }
		)->setClickedCallback([=] {
			ShowGiftStudio(controller);
		});
	}
}

} // namespace Tele
