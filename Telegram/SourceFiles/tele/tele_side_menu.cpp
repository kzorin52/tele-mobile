#include "tele/tele_side_menu.h"

#include "api/api_news_feed.h"
#include "base/binary_guard.h"
#include "base/event_filter.h"
#include "base/options.h"
#include "base/timer.h"
#include "boxes/language_box.h"
#include "core/application.h"
#include "core/click_handler_types.h"
#include "core/core_settings.h"
#include "data/data_user.h"
#include "inline_bots/bot_attach_web_view.h"
#include "base/platform/base_platform_info.h"
#include "lang/lang_keys.h"
#include "main/main_app_config.h"
#include "main/main_session.h"
#include "main/main_session_settings.h"
#include "mainwindow.h"
#include "settings/sections/settings_active_sessions.h"
#include "settings/sections/settings_advanced.h"
#include "settings/sections/settings_blocked_peers.h"
#include "settings/sections/settings_business.h"
#include "settings/sections/settings_calls.h"
#include "settings/sections/settings_chat.h"
#include "settings/sections/settings_credits.h"
#include "settings/sections/settings_folders.h"
#include "settings/sections/settings_information.h"
#include "settings/sections/settings_notifications.h"
#include "settings/sections/settings_premium.h"
#include "settings/sections/settings_privacy_security.h"
#include "settings/sections/settings_shortcuts.h"
#include "settings/settings_common.h"
#include "settings/settings_power_saving.h"
#include "settings/settings_tele.h"
#include "tele/scripting/tele_script_icons.h"
#include "tele/scripting/tele_script_menus.h"
#include "tele/tele_lowercase.h"
#include "tele/tele_menu_editor.h"
#include "tele/tele_menu_icon.h"
#include "tele/tele_menu_registry.h"
#include "tele/tele_options.h"
#include "tele/tele_settings_io.h"
#include "tele/tele_side_menu_boxes.h"
#include "ui/basic_click_handlers.h"
#include "ui/new_badges.h"
#include "ui/boxes/confirm_box.h"
#include "ui/controls/button_context_menu.h"
#include "ui/layers/generic_box.h"
#include "ui/painter.h"
#include "ui/power_saving.h"
#include "ui/widgets/buttons.h"
#include "ui/widgets/labels.h"
#include "ui/widgets/popup_menu.h"
#include "ui/widgets/shadow.h"
#include "ui/wrap/padding_wrap.h"
#include "ui/wrap/slide_wrap.h"
#include "ui/wrap/vertical_layout.h"
#include "window/notifications_manager.h"
#include "window/themes/window_theme.h"
#include "window/window_controller.h"
#include "window/window_session_controller.h"
#include "styles/style_chat.h"
#include "styles/style_layers.h"
#include "styles/style_menu_icons.h"
#include "styles/style_settings.h"
#include "styles/style_window.h"
#include "styles/style_window_main_menu.h"

#include <QtCore/QJsonValue>
#include <QtCore/QRegularExpression>

namespace Tele {
namespace {

using Opener = Fn<void(not_null<Window::SessionController*>)>;
using Widgets = std::vector<not_null<Ui::RpWidget*>>;
using ChangeType = Window::Notifications::ChangeType;

class Marks final : public QObject {
public:
	using QObject::QObject;

	std::vector<std::pair<QString, int>> list;
	bool arranged = false;

};

struct Page {
	QString id;
	Fn<QString()> title;
	const style::icon *icon = nullptr;
	Opener open;
};

struct Switch {
	QString id;
	Fn<QString()> title;
	const style::icon *icon = nullptr;
	Fn<bool()> current;
	Fn<rpl::producer<>()> changes;
	Fn<void(bool)> set;
};

struct Slot {
	Ui::SlideWrap<Ui::RpWidget> *separator = nullptr;
	bool thick = false;
	Widgets widgets;
};

[[nodiscard]] Marks *FindMarks(not_null<Ui::VerticalLayout*> menu) {
	for (const auto child : menu->children()) {
		if (const auto marks = dynamic_cast<Marks*>(child)) {
			return marks;
		}
	}
	return nullptr;
}

[[nodiscard]] QString Suffix(const QString &key) {
	const auto dot = key.indexOf('.');
	return (dot >= 0) ? key.mid(dot + 1) : QString();
}

[[nodiscard]] const std::vector<Page> &Pages() {
	static const auto result = [] {
		auto list = std::vector<Page>();
		const auto section = [&](
				QString id,
				Fn<QString()> title,
				const style::icon &icon,
				::Settings::Type (*type)()) {
			list.push_back({
				.id = std::move(id),
				.title = std::move(title),
				.icon = &icon,
				.open = [=](not_null<Window::SessionController*> window) {
					window->showSettings(type());
				},
			});
		};
		section(
			u"information"_q,
			[] { return tr::lng_settings_information(tr::now); },
			st::menuIconEdit,
			::Settings::InformationId);
		section(
			u"notifications"_q,
			[] { return tr::lng_settings_section_notify(tr::now); },
			st::menuIconNotifications,
			::Settings::NotificationsId);
		section(
			u"privacy"_q,
			[] { return tr::lng_settings_section_privacy(tr::now); },
			st::menuIconLock,
			::Settings::PrivacySecurityId);
		section(
			u"chat"_q,
			[] { return tr::lng_settings_section_chat_settings(tr::now); },
			st::menuIconChatBubble,
			::Settings::ChatId);
		section(
			u"folders"_q,
			[] { return tr::lng_settings_section_filters(tr::now); },
			st::menuIconShowInFolder,
			::Settings::FoldersId);
		section(
			u"advanced"_q,
			[] { return tr::lng_settings_advanced(tr::now); },
			st::menuIconManage,
			::Settings::AdvancedId);
		section(
			u"calls"_q,
			[] {
				return ::Platform::IsMobile()
					? tr::lng_settings_section_call_settings(tr::now)
					: tr::lng_settings_section_devices(tr::now);
			},
			st::menuIconUnmute,
			::Settings::CallsId);
		section(
			u"sessions"_q,
			[] { return tr::lng_settings_sessions_title(tr::now); },
			st::menuIconDevices,
			::Settings::SessionsId);
		section(
			u"blocked"_q,
			[] { return tr::lng_settings_blocked_users(tr::now); },
			st::menuIconBlock,
			::Settings::BlockedPeersId);
		section(
			u"shortcuts"_q,
			[] { return tr::lng_settings_shortcuts(tr::now); },
			st::menuIconShortcut,
			::Settings::ShortcutsId);
		section(
			u"premium"_q,
			[] { return tr::lng_premium_summary_title(tr::now); },
			st::menuIconPremium,
			::Settings::PremiumId);
		section(
			u"stars"_q,
			[] { return tr::lng_settings_credits(tr::now); },
			st::menuIconStar,
			::Settings::CreditsId);
		section(
			u"business"_q,
			[] { return tr::lng_business_title(tr::now); },
			st::menuIconShop,
			::Settings::BusinessId);
		list.push_back({
			.id = u"power"_q,
			.title = [] { return tr::lng_settings_power_menu(tr::now); },
			.icon = &st::menuIconPowerUsage,
			.open = [](not_null<Window::SessionController*> window) {
				window->show(Box(
					::Settings::PowerSavingBox,
					PowerSaving::Flags()));
			},
		});
		list.push_back({
			.id = u"language"_q,
			.title = [] { return tr::lng_settings_language(tr::now); },
			.icon = &st::menuIconTranslate,
			.open = [](not_null<Window::SessionController*> window) {
				static auto guard = base::binary_guard();
				guard = LanguageBox::Show(window);
			},
		});
		for (const auto &page : ::Settings::TeleSettingsPages()) {
			const auto root = !page.path.contains('/');
			const auto title = page.title;
			const auto type = page.id;
			list.push_back({
				.id = QString(page.path).replace('/', '.'),
				.title = [=] { return root ? title : Lower(title); },
				.icon = page.icon,
				.open = [=](not_null<Window::SessionController*> window) {
					window->showSettings(type);
				},
			});
		}
		return list;
	}();
	return result;
}

[[nodiscard]] const Page *FindPage(const QString &id) {
	const auto &pages = Pages();
	const auto i = ranges::find(pages, id, &Page::id);
	return (i != end(pages)) ? &*i : nullptr;
}

[[nodiscard]] rpl::producer<> NotifyChanges(ChangeType type) {
	return Core::App().notifications().settingsChanged(
	) | rpl::filter([=](ChangeType change) {
		return (change == type);
	}) | rpl::to_empty;
}

void SetNotify(ChangeType type, void (Core::Settings::*set)(bool), bool on) {
	(Core::App().settings().*set)(on);
	Core::App().saveSettingsDelayed();
	Core::App().notifications().notifySettingsChanged(type);
}

[[nodiscard]] const std::vector<Switch> &Switches() {
	static const auto result = std::vector<Switch>{
		{
			.id = u"notifications"_q,
			.title = [] { return tr::lng_settings_desktop_notify(tr::now); },
			.icon = &st::menuIconNotifications,
			.current = [] { return Core::App().settings().desktopNotify(); },
			.changes = [] {
				return NotifyChanges(ChangeType::DesktopEnabled);
			},
			.set = [](bool on) {
				SetNotify(
					ChangeType::DesktopEnabled,
					&Core::Settings::setDesktopNotify,
					on);
			},
		},
		{
			.id = u"sound"_q,
			.title = [] { return Lower(u"Notification sound"_q); },
			.icon = &st::menuIconSoundOn,
			.current = [] { return Core::App().settings().soundNotify(); },
			.changes = [] { return NotifyChanges(ChangeType::SoundEnabled); },
			.set = [](bool on) {
				SetNotify(
					ChangeType::SoundEnabled,
					&Core::Settings::setSoundNotify,
					on);
			},
		},
		{
			.id = u"large_emoji"_q,
			.title = [] { return tr::lng_settings_large_emoji(tr::now); },
			.icon = &st::menuIconEmoji,
			.current = [] { return Core::App().settings().largeEmoji(); },
			.changes = [] {
				return Core::App().settings().largeEmojiChanges(
				) | rpl::to_empty;
			},
			.set = [](bool on) {
				Core::App().settings().setLargeEmoji(on);
				Core::App().saveSettingsDelayed();
			},
		},
	};
	return result;
}

[[nodiscard]] rpl::producer<bool> SwitchValue(const Switch &item) {
	const auto current = item.current;
	return rpl::single(
		rpl::empty
	) | rpl::then(
		item.changes()
	) | rpl::map([=] {
		return current();
	});
}

[[nodiscard]] const Switch *FindSwitch(const QString &id) {
	const auto &switches = Switches();
	const auto i = ranges::find(switches, id, &Switch::id);
	return (i != end(switches)) ? &*i : nullptr;
}

[[nodiscard]] bool OptionValid(const QString &id) {
	const auto info = FindSetting(id);
	return info && (info->kind == u"toggle"_q);
}

[[nodiscard]] base::options::option<bool> &Option(const QString &id) {
	const auto latin = id.toLatin1();
	return base::options::lookup<bool>(latin.constData());
}

[[nodiscard]] rpl::producer<bool> OptionValue(const QString &id) {
	auto &option = Option(id);
	return rpl::single(
		rpl::empty
	) | rpl::then(
		option.changes()
	) | rpl::map([&option] {
		return option.value();
	});
}

[[nodiscard]] const std::vector<std::pair<QString, const style::color*>> &
BadgePresetColors() {
	static const auto result = std::vector<
		std::pair<QString, const style::color*>>{
		{ u"accent"_q, &st::windowBgActive },
		{ u"red"_q, &st::attentionButtonFg },
		{ u"orange"_q, &st::historyPeer8UserpicBg },
		{ u"green"_q, &st::boxTextFgGood },
		{ u"violet"_q, &st::historyPeer5UserpicBg },
		{ u"pink"_q, &st::historyPeer6UserpicBg },
		{ u"gray"_q, &st::windowSubTextFg },
	};
	return result;
}

[[nodiscard]] QColor BadgeTextColor(const QColor &background) {
	return (background.lightnessF() > 0.75)
		? QColor(0, 0, 0)
		: st::windowFgActive->c;
}

[[nodiscard]] const style::icon *DefaultIcon(const MenuEntry &entry) {
	const auto id = Suffix(entry.key);
	switch (SideMenuExtraOf(entry.key)) {
	case SideMenuExtra::Option: return &st::menuIconCustomize;
	case SideMenuExtra::Page:
		if (const auto page = FindPage(id)) {
			return page->icon;
		}
		return nullptr;
	case SideMenuExtra::Switch:
		if (const auto found = FindSwitch(id)) {
			return found->icon;
		}
		return nullptr;
	case SideMenuExtra::Link: return &st::menuIconLink;
	case SideMenuExtra::None:
		if (const auto item = LookupMenuItem(MenuKind::Side, entry.key)) {
			return MenuItemIcon(*item);
		}
		return nullptr;
	}
	return nullptr;
}

[[nodiscard]] bool HasToggle(const QString &key) {
	const auto extra = SideMenuExtraOf(key);
	return (extra == SideMenuExtra::Option)
		|| (extra == SideMenuExtra::Switch)
		|| (key == u"night_mode"_q)
		|| (key == u"ghost"_q)
		|| (key == u"streamer"_q);
}

not_null<Ui::SettingsButton*> AddRow(
		not_null<Ui::VerticalLayout*> container,
		const QString &title,
		const style::icon *icon,
		std::shared_ptr<const MenuIcon> custom) {
	const auto button = ::Settings::AddButtonWithIcon(
		container,
		rpl::single(title),
		st::mainMenuButton,
		{ .icon = custom ? nullptr : icon });
	if (custom) {
		AddMenuIconToButton(button, st::mainMenuButton.iconLeft, custom);
	}
	return button;
}

[[nodiscard]] Fn<void()> Restarter(
		not_null<Ui::SettingsButton*> button,
		not_null<Window::SessionController*> controller) {
	const auto timer = button->lifetime().make_state<base::Timer>([=] {
		controller->show(Ui::MakeConfirmBox({
			.text = tr::lng_settings_need_restart(),
			.confirmed = [] { Core::Restart(); },
			.confirmText = tr::lng_settings_restart_now(),
			.cancelText = tr::lng_settings_restart_later(),
		}));
	});
	return [=] {
		timer->callOnce(st::mainMenuButton.toggle.duration);
	};
}

not_null<Ui::SettingsButton*> AddExtraRow(
		not_null<Ui::VerticalLayout*> container,
		const MenuEntry &entry,
		Window::SessionController *controller) {
	const auto session = controller ? &controller->session() : nullptr;
	const auto custom = entry.icon.isEmpty()
		? nullptr
		: SideMenuIcon(entry.icon, session);
	const auto button = AddRow(
		container,
		SideMenuEntryTitle(entry),
		SideMenuEntryIcon(entry),
		custom);
	const auto id = Suffix(entry.key);
	switch (SideMenuExtraOf(entry.key)) {
	case SideMenuExtra::Option: {
		auto &option = Option(id);
		button->toggleOn(OptionValue(id));
		if (controller) {
			const auto restart = Restarter(button, controller);
			button->toggledChanges(
			) | rpl::filter([&option](bool on) {
				return (on != option.value());
			}) | rpl::on_next([=](bool on) {
				auto needed = false;
				if (ChangeSetting(id, QJsonValue(on), needed).isEmpty()
					&& needed) {
					restart();
				}
			}, button->lifetime());
		}
	} break;
	case SideMenuExtra::Switch: {
		const auto found = FindSwitch(id);
		if (!found) {
			break;
		}
		const auto current = found->current;
		const auto set = found->set;
		button->toggleOn(SwitchValue(*found));
		if (controller) {
			button->toggledChanges(
			) | rpl::filter([=](bool on) {
				return (on != current());
			}) | rpl::on_next(set, button->lifetime());
		}
	} break;
	case SideMenuExtra::Page: {
		const auto page = FindPage(id);
		if (controller && page) {
			const auto open = page->open;
			button->setClickedCallback([=] {
				open(controller);
			});
		}
	} break;
	case SideMenuExtra::Link: {
		const auto url = SideMenuNormalizedLink(entry.target);
		if (controller && !url.isEmpty()) {
			button->setClickedCallback([=] {
				const auto link = url;
				const auto weak = base::make_weak(controller);
				controller->window().hideSettingsAndLayer();
				UrlClickHandler::Open(link, QVariant::fromValue(
					ClickHandlerContext{ .sessionWindow = weak }));
			});
		}
	} break;
	case SideMenuExtra::None: break;
	}
	if (entry.badge) {
		AddSideMenuBadge(
			button,
			*entry.badge,
			entry.badgeColor,
			HasToggle(entry.key));
	}
	return button;
}

void StripShadows(not_null<Ui::RpWidget*> widget) {
	auto layout = dynamic_cast<Ui::VerticalLayout*>(widget.get());
	if (!layout) {
		const auto wrap = dynamic_cast<Ui::SlideWrap<Ui::VerticalLayout>*>(
			widget.get());
		layout = wrap ? wrap->entity() : nullptr;
	}
	if (!layout) {
		return;
	}
	for (auto i = layout->count(); i != 0;) {
		const auto row = layout->widgetAt(--i);
		if (dynamic_cast<Ui::PlainShadow*>(row.get())) {
			delete row.get();
		}
	}
}

[[nodiscard]] Ui::SettingsButton *FindButton(not_null<QObject*> object) {
	if (const auto button = dynamic_cast<Ui::SettingsButton*>(
			object.get())) {
		return button;
	}
	for (const auto child : object->children()) {
		if (const auto button = FindButton(child)) {
			return button;
		}
	}
	return nullptr;
}

[[nodiscard]] Ui::SettingsButton *FindButton(const Widgets &widgets) {
	for (const auto widget : widgets) {
		if (const auto button = FindButton(not_null<QObject*>(widget))) {
			return button;
		}
	}
	return nullptr;
}

bool RemoveNewBadges(not_null<Ui::SettingsButton*> button) {
	auto badges = std::vector<QWidget*>();
	for (const auto child : button->children()) {
		if (const auto badge = dynamic_cast<Ui::PaddingWrap<Ui::FlatLabel>*>(
				child)) {
			badges.push_back(badge);
		}
	}
	for (const auto badge : badges) {
		delete badge;
	}
	return !badges.empty();
}

void ReplaceIcon(
		not_null<Ui::SettingsButton*> button,
		std::shared_ptr<const MenuIcon> icon) {
	const auto left = button->st().iconLeft;
	for (const auto child : button->children()) {
		const auto widget = dynamic_cast<Ui::RpWidget*>(child);
		if (widget
			&& widget->testAttribute(Qt::WA_TransparentForMouseEvents)
			&& (style::RightToLeft()
				? (widget->x() == button->width() - left - widget->width())
				: (widget->x() == left))) {
			widget->hide();
		}
	}
	AddMenuIconToButton(button, left, std::move(icon));
}

void Restyle(
		not_null<Ui::SettingsButton*> button,
		const MenuEntry &entry,
		Main::Session *session) {
	if (!entry.icon.isEmpty()) {
		if (auto icon = SideMenuIcon(entry.icon, session)) {
			ReplaceIcon(button, std::move(icon));
		}
	}
	if (!entry.title.isEmpty()) {
		button->setTextOverride(SideMenuEntryTitle(entry));
	}
	const auto news = (entry.key == u"news"_q)
		&& (entry.badge || !entry.title.isEmpty())
		&& RemoveNewBadges(button);
	if (entry.badge) {
		AddSideMenuBadge(
			button,
			*entry.badge,
			entry.badgeColor,
			HasToggle(entry.key));
	} else if (news) {
		AddSideMenuBadge(
			button,
			tr::lng_premium_summary_new_badge(tr::now),
			QString(),
			false);
	}
}

[[nodiscard]] object_ptr<Ui::RpWidget> MakeSeparatorLine(
		not_null<QWidget*> parent,
		bool thick) {
	if (!thick) {
		return object_ptr<Ui::PlainShadow>(parent);
	}
	const auto &line = st::expandedMenuSeparator;
	auto result = object_ptr<Ui::FixedHeightWidget>(parent, line.width);
	const auto raw = result.data();
	raw->paintRequest(
	) | rpl::on_next([=, &line](QRect clip) {
		auto p = QPainter(raw);
		p.fillRect(clip, line.fg);
	}, raw->lifetime());
	return result;
}

not_null<Ui::SlideWrap<Ui::RpWidget>*> AddSeparator(
		not_null<Ui::VerticalLayout*> menu,
		bool thick) {
	const auto skip = st::mainMenuSkip;
	return menu->add(object_ptr<Ui::SlideWrap<Ui::RpWidget>>(
		menu,
		MakeSeparatorLine(menu, thick),
		style::margins(0, skip, 0, skip)));
}

[[nodiscard]] bool Visible(not_null<Ui::RpWidget*> widget) {
	if (widget->isHidden()) {
		return false;
	} else if (dynamic_cast<Ui::VerticalLayout*>(widget.get())) {
		return (widget->height() > 0);
	}
	return true;
}

void SetupSeparators(
		not_null<Ui::VerticalLayout*> menu,
		std::vector<Slot> list) {
	const auto slots = std::make_shared<std::vector<Slot>>(std::move(list));
	const auto update = [=] {
		auto seen = false;
		auto run = std::vector<const Slot*>();
		auto shown = base::flat_set<Ui::SlideWrap<Ui::RpWidget>*>();
		for (const auto &slot : *slots) {
			if (slot.separator) {
				if (seen) {
					run.push_back(&slot);
				}
				continue;
			} else if (!ranges::any_of(slot.widgets, Visible)) {
				continue;
			} else if (!run.empty()) {
				auto best = run.front();
				for (const auto candidate : run) {
					if (candidate->thick && !best->thick) {
						best = candidate;
					}
				}
				shown.emplace(best->separator);
				run.clear();
			}
			seen = true;
		}
		for (const auto &slot : *slots) {
			if (slot.separator) {
				slot.separator->toggle(
					shown.contains(slot.separator),
					anim::type::instant);
			}
		}
	};
	update();
	const auto scheduled = menu->lifetime().make_state<bool>(false);
	const auto schedule = [=] {
		if (!*scheduled) {
			*scheduled = true;
			crl::on_main(menu, [=] {
				*scheduled = false;
				update();
			});
		}
	};
	for (const auto &slot : *slots) {
		for (const auto widget : slot.widgets) {
			rpl::merge(
				widget->heightValue() | rpl::skip(1) | rpl::to_empty,
				widget->shownValue() | rpl::skip(1) | rpl::to_empty
			) | rpl::on_next(schedule, widget->lifetime());
		}
	}
}

[[nodiscard]] bool BuiltinAvailable(
		const MenuItemInfo &item,
		Main::Session *session) {
	if (item.gate
		&& !(item.flags & MenuItemFlag::DefaultGate)
		&& !base::options::lookup<bool>(item.gate).value()) {
		return false;
	} else if (!session) {
		return true;
	} else if (item.key == u"archive"_q) {
		return session->settings().archiveInMainMenu();
	} else if (item.key == u"money"_q) {
		return session->appConfig().walletAvailable();
	} else if (item.key == u"news"_q) {
		return Api::NewsAvailable(session);
	}
	return true;
}

void AddBuiltinPreview(
		not_null<Ui::VerticalLayout*> container,
		const MenuEntry &entry,
		const MenuItemInfo &item,
		Main::Session *session) {
	const auto dim = [](not_null<Ui::SettingsButton*> button) {
		button->setColorOverride(st::windowSubTextFg->c);
	};
	if (item.key == u"bots"_q) {
		auto added = false;
		if (session) {
			for (const auto &bot : session->attachWebView().attachBots()) {
				if (bot.inMainMenu && !bot.user->isOldWalletBot()) {
					AddRow(container, bot.name, &st::menuIconBot, nullptr);
					added = true;
				}
			}
		}
		if (!added) {
			dim(AddRow(container, MenuItemLabel(item), item.icon, nullptr));
		}
		return;
	} else if (item.key == u"scripts"_q) {
		const auto items = Scripting::ScriptMainMenuItems(session);
		for (const auto &script : items) {
			AddRow(
				container,
				(script.emoji.isEmpty()
					? script.text
					: (script.emoji + QChar(' ') + script.text)),
				&st::menuIconExperimental,
				nullptr);
		}
		if (items.empty()) {
			dim(AddRow(container, MenuItemLabel(item), item.icon, nullptr));
		}
		return;
	}
	const auto button = AddRow(
		container,
		SideMenuEntryTitle(entry),
		SideMenuEntryIcon(entry),
		entry.icon.isEmpty() ? nullptr : SideMenuIcon(entry.icon, session));
	if (item.key == u"night_mode"_q) {
		button->toggleOn(rpl::single(Window::Theme::IsNightMode()));
	} else if (item.key == u"ghost"_q) {
		button->toggleOn(rpl::single(Ghost()));
	} else if (item.key == u"streamer"_q) {
		button->toggleOn(rpl::single(StreamerMode()));
	}
	if (!BuiltinAvailable(item, session)) {
		dim(button);
	}
	if (entry.badge) {
		AddSideMenuBadge(
			button,
			*entry.badge,
			entry.badgeColor,
			HasToggle(entry.key));
	} else if (item.key == u"news"_q) {
		Ui::NewBadge::AddAfterButtonText(
			button,
			rpl::single(SideMenuEntryTitle(entry)),
			st::mainMenuButton,
			QDate(2026, 12, 3));
	}
	button->finishAnimating();
}

void Arrange(
		not_null<Ui::VerticalLayout*> menu,
		not_null<Marks*> marks,
		const MenuLayout &layout,
		Main::Session *session,
		Fn<not_null<Ui::SettingsButton*>(const MenuEntry&)> addExtra) {
	auto groups = base::flat_map<QString, Widgets>();
	auto leading = Widgets();
	auto hidden = base::flat_set<not_null<Ui::RpWidget*>>();
	auto shadows = Widgets();
	const auto &list = marks->list;
	auto mark = 0;
	for (auto i = 0; i != menu->count(); ++i) {
		while (mark < int(list.size()) && list[mark].second <= i) {
			++mark;
		}
		const auto widget = menu->widgetAt(i);
		if (dynamic_cast<Ui::PlainShadow*>(widget.get())) {
			shadows.push_back(widget);
			continue;
		} else if (widget->isHidden()) {
			hidden.emplace(widget);
		}
		StripShadows(widget);
		if (mark > 0) {
			groups[list[mark - 1].first].push_back(widget);
		} else {
			leading.push_back(widget);
		}
	}
	menu->detachRows();
	for (const auto shadow : shadows) {
		delete shadow.get();
	}
	marks->arranged = true;

	const auto readd = [&](not_null<Ui::RpWidget*> widget) {
		menu->add(object_ptr<Ui::RpWidget>::fromRaw(widget.get()));
		if (hidden.contains(widget)) {
			widget->hide();
		}
	};
	for (const auto widget : leading) {
		readd(widget);
	}
	auto slots = std::vector<Slot>();
	auto placed = base::flat_set<QString>();
	for (const auto &entry : layout) {
		if (entry.type == MenuEntry::Type::Separator) {
			const auto thick = (entry.separator == MenuSeparatorStyle::Thick);
			slots.push_back({
				.separator = AddSeparator(menu, thick),
				.thick = thick,
			});
			continue;
		} else if (entry.type != MenuEntry::Type::Item || entry.hidden) {
			continue;
		} else if (!LookupMenuItem(MenuKind::Side, entry.key)) {
			slots.push_back({ .widgets = { addExtra(entry) } });
			continue;
		}
		const auto i = groups.find(entry.key);
		if (i == end(groups) || i->second.empty()) {
			continue;
		}
		placed.emplace(entry.key);
		for (const auto widget : i->second) {
			readd(widget);
		}
		if (const auto button = FindButton(i->second)) {
			Restyle(button, entry, session);
		}
		slots.push_back({ .widgets = i->second });
	}
	const auto parked = Ui::CreateChild<Ui::RpWidget>(menu.get());
	parked->hide();
	for (const auto &[key, widgets] : groups) {
		if (!placed.contains(key)) {
			for (const auto widget : widgets) {
				widget->setParent(parked);
			}
		}
	}
	SetupSeparators(menu, std::move(slots));
	if (menu->width() > 0) {
		menu->resizeToWidth(menu->width());
	}
}

[[nodiscard]] bool OwnRowMenu(const QString &key) {
	return (key != u"archive"_q)
		&& (key != u"new_group"_q)
		&& (key != u"new_channel"_q)
		&& (key != u"news"_q)
		&& (key != u"bots"_q)
		&& (key != u"scripts"_q);
}

[[nodiscard]] std::vector<std::pair<QString, not_null<Ui::SettingsButton*>>>
CollectRowButtons(
		not_null<Ui::VerticalLayout*> menu,
		not_null<Marks*> marks) {
	auto result = std::vector<
		std::pair<QString, not_null<Ui::SettingsButton*>>>();
	const auto &list = marks->list;
	auto mark = 0;
	for (auto i = 0; i != menu->count(); ++i) {
		while (mark < int(list.size()) && list[mark].second <= i) {
			++mark;
		}
		if (!mark || !OwnRowMenu(list[mark - 1].first)) {
			continue;
		}
		const auto widget = menu->widgetAt(i);
		if (dynamic_cast<Ui::PlainShadow*>(widget.get())) {
			continue;
		} else if (const auto button = FindButton(
				not_null<QObject*>(widget))) {
			result.emplace_back(list[mark - 1].first, button);
		}
	}
	return result;
}

using SideBox = void(*)(
	not_null<Ui::GenericBox*>,
	MenuEntry,
	Fn<void(MenuEntry)>);

void EditSideMenuEntry(
		const QString &key,
		not_null<Window::SessionController*> controller,
		SideBox box) {
	const auto layout = EditableMenuLayout(MenuKind::Side);
	const auto i = ranges::find(layout, key, &MenuEntry::key);
	if (i == end(layout)) {
		return;
	}
	controller->show(Box(box, *i, [=](MenuEntry entry) {
		auto now = EditableMenuLayout(MenuKind::Side);
		const auto j = ranges::find(now, key, &MenuEntry::key);
		if (j != end(now)) {
			*j = std::move(entry);
			SaveMenuLayout(MenuKind::Side, now);
		}
	}));
}

void HideSideMenuEntry(const QString &key) {
	auto layout = EditableMenuLayout(MenuKind::Side);
	const auto i = ranges::find(layout, key, &MenuEntry::key);
	if (i != end(layout)) {
		i->hidden = true;
		SaveMenuLayout(MenuKind::Side, layout);
	}
}

} // namespace

void MarkSideMenuItem(
		not_null<Ui::VerticalLayout*> menu,
		const QString &key) {
	auto marks = FindMarks(menu);
	if (!marks) {
		marks = new Marks(menu.get());
	}
	marks->list.emplace_back(key, menu->count());
}

void ApplySideMenuLayout(
		not_null<Ui::VerticalLayout*> menu,
		not_null<Window::SessionController*> controller) {
	const auto marks = FindMarks(menu);
	if (!marks || controller->session().supportMode()) {
		return;
	}
	for (const auto &[key, button] : CollectRowButtons(menu, marks)) {
		SetupSideMenuRowMenu(button, key, controller);
	}
	if (!MenuLayoutCustom(MenuKind::Side)) {
		return;
	}
	Arrange(
		menu,
		marks,
		CurrentMenuLayout(MenuKind::Side),
		&controller->session(),
		[=](const MenuEntry &entry) {
			const auto button = AddExtraRow(menu, entry, controller);
			SetupSideMenuRowMenu(button, entry.key, controller);
			return button;
		});
}

void AddSideMenuRowActions(
		not_null<Ui::PopupMenu*> menu,
		const QString &key,
		not_null<Window::SessionController*> controller) {
	if (!SideMenuRightClick() || controller->session().supportMode()) {
		return;
	}
	const auto item = LookupMenuItem(MenuKind::Side, key);
	const auto group = item && (item->flags & MenuItemFlag::Group);
	const auto listed = !group && ranges::contains(
		EditableMenuLayout(MenuKind::Side),
		key,
		&MenuEntry::key);
	if (!menu->empty()) {
		menu->addSeparator();
	}
	const auto later = [=](Fn<void()> callback) {
		return [=] {
			crl::on_main(controller, callback);
		};
	};
	const auto inBox = [=](Fn<void()> callback) {
		return later([=] {
			controller->window().hideSettingsAndLayer(
				anim::type::instant);
			callback();
		});
	};
	if (listed) {
		menu->addAction(Lower(u"Rename\u2026"_q), inBox([=] {
			EditSideMenuEntry(key, controller, SideMenuItemBox);
		}), &st::menuIconEdit);
		menu->addAction(Lower(u"Change icon\u2026"_q), inBox([=] {
			EditSideMenuEntry(key, controller, SideMenuItemIconBox);
		}), &st::menuIconEmoji);
		const auto drawer = QPointer<QWidget>(menu->parentWidget());
		menu->addAction(Lower(u"Hide"_q), later([=] {
			HideSideMenuEntry(key);
			if (drawer) {
				controller->widget()->showMainMenu();
			}
		}), &st::menuIconStealth);
	}
	menu->addAction(Lower(u"Customize menu\u2026"_q), inBox([=] {
		controller->show(Box(MenuEditorBox, MenuKind::Side, -1));
	}), &st::menuIconCustomize);
}

void SetupSideMenuRowMenu(
		not_null<Ui::SettingsButton*> button,
		const QString &key,
		not_null<Window::SessionController*> controller) {
	if (!SideMenuRightClick() || controller->session().supportMode()) {
		return;
	}
	const auto menu = button->lifetime().make_state<
		base::unique_qptr<Ui::PopupMenu>>();
	base::install_event_filter(button, [=](not_null<QEvent*> e) {
		const auto type = e->type();
		if (type != QEvent::MouseButtonPress
			&& type != QEvent::MouseButtonDblClick
			&& type != QEvent::MouseButtonRelease) {
			return base::EventFilterResult::Continue;
		} else if (static_cast<QMouseEvent*>(e.get())->button()
			!= Qt::RightButton) {
			return base::EventFilterResult::Continue;
		} else if (type == QEvent::MouseButtonRelease) {
			*menu = base::make_unique_q<Ui::PopupMenu>(
				button,
				st::popupMenuWithIcons);
			AddSideMenuRowActions(menu->get(), key, controller);
			if ((*menu)->empty()) {
				*menu = nullptr;
			} else {
				Ui::KeepHoveredWhileShown(button, menu->get());
				(*menu)->popup(QCursor::pos());
			}
		}
		return base::EventFilterResult::Cancel;
	});
}

bool SideMenuArranged(not_null<Ui::VerticalLayout*> menu) {
	const auto marks = FindMarks(menu);
	return marks && marks->arranged;
}

SideMenuExtra SideMenuExtraOf(const QString &key) {
	if (key.startsWith(u"option."_q)) {
		return SideMenuExtra::Option;
	} else if (key.startsWith(u"page."_q)) {
		return SideMenuExtra::Page;
	} else if (key.startsWith(u"switch."_q)) {
		return SideMenuExtra::Switch;
	} else if (key.startsWith(u"link."_q)) {
		return SideMenuExtra::Link;
	}
	return SideMenuExtra::None;
}

bool SideMenuEntryValid(const MenuEntry &entry) {
	const auto id = Suffix(entry.key);
	switch (SideMenuExtraOf(entry.key)) {
	case SideMenuExtra::Option: return OptionValid(id);
	case SideMenuExtra::Page: return (FindPage(id) != nullptr);
	case SideMenuExtra::Switch: return (FindSwitch(id) != nullptr);
	case SideMenuExtra::Link: {
		auto number = false;
		id.toUInt(&number);
		return number && !SideMenuNormalizedLink(entry.target).isEmpty();
	}
	case SideMenuExtra::None: return false;
	}
	return false;
}

bool SideMenuBadgeColorValid(const QString &color) {
	static const auto hex = QRegularExpression(u"^#[0-9a-fA-F]{6}$"_q);
	return color.isEmpty()
		|| ranges::any_of(BadgePresetColors(), [&](const auto &preset) {
			return (preset.first == color);
		})
		|| hex.match(color).hasMatch();
}

QColor SideMenuBadgeColor(const QString &color) {
	for (const auto &[id, value] : BadgePresetColors()) {
		if (id == color) {
			return (*value)->c;
		}
	}
	const auto parsed = QColor(color);
	return (color.startsWith('#') && parsed.isValid())
		? parsed
		: st::windowBgActive->c;
}

std::vector<QString> SideMenuBadgePresets() {
	return BadgePresetColors()
		| ranges::views::keys
		| ranges::to_vector;
}

QString SideMenuLinkKey(const MenuLayout &layout) {
	auto last = 0u;
	for (const auto &entry : layout) {
		if (SideMenuExtraOf(entry.key) == SideMenuExtra::Link) {
			last = std::max(last, Suffix(entry.key).toUInt());
		}
	}
	return u"link."_q + QString::number(last + 1);
}

QString SideMenuNormalizedLink(const QString &target) {
	static const auto username = QRegularExpression(
		u"^@([A-Za-z0-9_]{3,64})$"_q);
	const auto text = target.trimmed();
	if (text.isEmpty() || text.contains(QRegularExpression(u"\\s"_q))) {
		return QString();
	} else if (const auto match = username.match(text); match.hasMatch()) {
		return u"https://t.me/"_q + match.captured(1);
	}
	const auto lower = text.toLower();
	if (lower.startsWith(u"tg://"_q)
		|| lower.startsWith(u"https://"_q)
		|| lower.startsWith(u"http://"_q)) {
		return (text.size() > lower.indexOf(u"://"_q) + 3) ? text : QString();
	} else if (lower.startsWith(u"t.me/"_q)
		|| lower.startsWith(u"telegram.me/"_q)
		|| lower.startsWith(u"telegram.dog/"_q)) {
		return u"https://"_q + text;
	}
	return QString();
}

QString SideMenuDefaultTitle(const MenuEntry &entry) {
	const auto id = Suffix(entry.key);
	switch (SideMenuExtraOf(entry.key)) {
	case SideMenuExtra::Option:
		if (const auto info = FindSetting(id)) {
			return Lower(info->name);
		}
		return id;
	case SideMenuExtra::Page:
		if (const auto page = FindPage(id)) {
			return page->title();
		}
		return id;
	case SideMenuExtra::Switch:
		if (const auto found = FindSwitch(id)) {
			return found->title();
		}
		return id;
	case SideMenuExtra::Link: return entry.target.trimmed();
	case SideMenuExtra::None:
		if (const auto item = LookupMenuItem(MenuKind::Side, entry.key)) {
			return MenuItemLabel(*item);
		}
		return entry.key;
	}
	return entry.key;
}

QString SideMenuEntryTitle(const MenuEntry &entry) {
	return entry.title.isEmpty()
		? SideMenuDefaultTitle(entry)
		: LowerOnly(entry.title);
}

const style::icon *SideMenuEntryIcon(const MenuEntry &entry) {
	if (!entry.icon.isEmpty()) {
		return Scripting::MenuIconByName(entry.icon.trimmed());
	}
	return DefaultIcon(entry);
}

std::shared_ptr<const MenuIcon> SideMenuIcon(
		const QString &spec,
		Main::Session *session) {
	const auto text = spec.trimmed();
	if (text.isEmpty()) {
		return nullptr;
	} else if (const auto icon = Scripting::MenuIconByName(text)) {
		return MakeStyleMenuIcon(icon);
	}
	auto number = false;
	const auto id = text.toULongLong(&number);
	if (number) {
		if (!session) {
			session = SideMenuSession();
		}
		return session ? MakeCustomEmojiMenuIcon(session, id) : nullptr;
	}
	return MakeEmojiMenuIcon(text);
}

Main::Session *SideMenuSession() {
	return Core::App().maybePrimarySession();
}

std::vector<SideMenuChoice> SideMenuOptionChoices() {
	auto result = std::vector<SideMenuChoice>();
	for (const auto &info : SettingsList()) {
		if (info.kind == u"toggle"_q && !info.name.isEmpty()) {
			result.push_back({
				.key = u"option."_q + info.id,
				.title = Lower(info.name),
				.icon = &st::menuIconCustomize,
			});
		}
	}
	ranges::sort(result, [](const auto &a, const auto &b) {
		return (a.title.localeAwareCompare(b.title) < 0);
	});
	return result;
}

std::vector<SideMenuChoice> SideMenuPageChoices() {
	return Pages() | ranges::views::transform([](const Page &page) {
		return SideMenuChoice{
			.key = u"page."_q + page.id,
			.title = page.title(),
			.icon = page.icon,
		};
	}) | ranges::to_vector;
}

std::vector<SideMenuChoice> SideMenuSwitchChoices() {
	return Switches() | ranges::views::transform([](const Switch &item) {
		return SideMenuChoice{
			.key = u"switch."_q + item.id,
			.title = item.title(),
			.icon = item.icon,
		};
	}) | ranges::to_vector;
}

rpl::producer<bool> SideMenuToggleValue(const QString &key) {
	const auto id = Suffix(key);
	switch (SideMenuExtraOf(key)) {
	case SideMenuExtra::Option:
		if (OptionValid(id)) {
			return OptionValue(id);
		}
		break;
	case SideMenuExtra::Switch:
		if (const auto found = FindSwitch(id)) {
			return SwitchValue(*found);
		}
		break;
	default: break;
	}
	return rpl::single(false);
}

void SideMenuFlipToggle(const QString &key, Fn<void()> restartNeeded) {
	const auto id = Suffix(key);
	switch (SideMenuExtraOf(key)) {
	case SideMenuExtra::Option: {
		if (!OptionValid(id)) {
			break;
		}
		auto needed = false;
		const auto on = !Option(id).value();
		if (ChangeSetting(id, QJsonValue(on), needed).isEmpty()
			&& needed
			&& restartNeeded) {
			restartNeeded();
		}
	} break;
	case SideMenuExtra::Switch:
		if (const auto found = FindSwitch(id)) {
			found->set(!found->current());
		}
		break;
	default: break;
	}
}

void SideMenuOpenPage(
		const QString &key,
		not_null<Window::SessionController*> controller) {
	if (SideMenuExtraOf(key) != SideMenuExtra::Page) {
		return;
	} else if (const auto page = FindPage(Suffix(key))) {
		page->open(controller);
	}
}

QSize SideMenuBadgeSize(const QString &text) {
	const auto &font = st::settingsPremiumNewBadge.style.font;
	const auto padding = st::settingsPremiumNewBadgePadding;
	return {
		font->width(LowerOnly(text)) + padding.left() + padding.right(),
		font->height + padding.top() + padding.bottom(),
	};
}

void PaintSideMenuBadge(
		QPainter &p,
		QPoint position,
		const QString &text,
		const QString &color) {
	const auto &font = st::settingsPremiumNewBadge.style.font;
	const auto padding = st::settingsPremiumNewBadgePadding;
	const auto background = SideMenuBadgeColor(color);
	const auto radius = padding.left();
	auto hq = PainterHighQualityEnabler(p);
	p.setPen(Qt::NoPen);
	p.setBrush(background);
	p.drawRoundedRect(
		QRect(position, SideMenuBadgeSize(text)),
		radius,
		radius);
	p.setFont(font);
	p.setPen(BadgeTextColor(background));
	p.drawText(
		position.x() + padding.left(),
		position.y() + padding.top() + font->ascent,
		LowerOnly(text));
}

void AddSideMenuBadge(
		not_null<Ui::SettingsButton*> button,
		const QString &text,
		const QString &color,
		bool toggle) {
	if (text.isEmpty()) {
		return;
	}
	const auto &font = st::settingsPremiumNewBadge.style.font;
	const auto padding = st::settingsPremiumNewBadgePadding;
	auto siblings = std::vector<QPointer<Ui::RpWidget>>();
	for (const auto child : button->children()) {
		if (const auto widget = dynamic_cast<Ui::RpWidget*>(child)) {
			siblings.push_back(widget);
		}
	}
	const auto badge = Ui::CreateChild<Ui::RpWidget>(button.get());
	badge->setAttribute(Qt::WA_TransparentForMouseEvents);
	badge->resize(SideMenuBadgeSize(text));
	badge->show();
	badge->paintRequest(
	) | rpl::on_next([=] {
		auto p = QPainter(badge);
		PaintSideMenuBadge(p, QPoint(), text, color);
	}, badge->lifetime());
	const auto &st = button->st();
	const auto place = [=, &st] {
		const auto width = button->width();
		const auto space = st.style.font->spacew;
		auto left = st.padding.left() + button->fullTextWidth() + space;
		for (const auto &sibling : siblings) {
			if (sibling
				&& !sibling->isHidden()
				&& std::abs(sibling->x() - left) <= space * 2) {
				left = sibling->x() + sibling->width() + space;
			}
		}
		const auto right = toggle
			? (st.toggleSkip
				+ 2 * st.toggle.border
				+ st.toggle.diameter
				+ st.toggle.width
				+ space)
			: st.padding.right();
		const auto available = width - left - right;
		badge->setVisible(available >= badge->width());
		const auto top = st.padding.top()
			+ st.style.font->ascent
			- font->ascent
			- padding.top();
		badge->moveToLeft(left, top, width);
	};
	rpl::merge(
		button->widthValue() | rpl::to_empty,
		button->fullTextWidthValue() | rpl::to_empty
	) | rpl::on_next(place, badge->lifetime());
	for (const auto &sibling : siblings) {
		rpl::merge(
			sibling->geometryValue() | rpl::to_empty,
			sibling->shownValue() | rpl::to_empty
		) | rpl::on_next(place, badge->lifetime());
	}
}

void FillSideMenuPreview(
		not_null<Ui::VerticalLayout*> container,
		const MenuLayout &layout) {
	const auto session = SideMenuSession();
	auto shown = std::vector<const MenuEntry*>();
	auto run = std::vector<const MenuEntry*>();
	for (const auto &entry : layout) {
		if (entry.type == MenuEntry::Type::Separator) {
			if (!shown.empty()) {
				run.push_back(&entry);
			}
			continue;
		} else if (entry.type != MenuEntry::Type::Item || entry.hidden) {
			continue;
		} else if (!LookupMenuItem(MenuKind::Side, entry.key)
			&& !SideMenuEntryValid(entry)) {
			continue;
		} else if (!run.empty()) {
			const auto thick = ranges::find(
				run,
				MenuSeparatorStyle::Thick,
				&MenuEntry::separator);
			shown.push_back((thick != end(run)) ? *thick : run.front());
			run.clear();
		}
		shown.push_back(&entry);
	}
	for (const auto entry : shown) {
		if (entry->type == MenuEntry::Type::Separator) {
			AddSeparator(
				container,
				(entry->separator == MenuSeparatorStyle::Thick));
		} else if (const auto item = LookupMenuItem(
				MenuKind::Side,
				entry->key)) {
			AddBuiltinPreview(container, *entry, *item, session);
		} else {
			AddExtraRow(container, *entry, nullptr)->finishAnimating();
		}
	}
}

} // namespace Tele
