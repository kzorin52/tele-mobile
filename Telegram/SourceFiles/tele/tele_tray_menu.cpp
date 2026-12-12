#include "tele/tele_tray_menu.h"

#include "base/platform/base_platform_info.h"
#include "core/application.h"
#include "core/click_handler_types.h"
#include "core/core_settings.h"
#include "data/data_user.h"
#include "lang/lang_keys.h"
#include "main/main_account.h"
#include "main/main_domain.h"
#include "main/main_session.h"
#include "mainwindow.h"
#include "platform/platform_tray.h"
#include "tele/scripting/tele_script_icons.h"
#include "tele/scripting/tele_script_menus.h"
#include "tele/tele_lowercase.h"
#include "tele/tele_menu_icon.h"
#include "tele/tele_menu_registry.h"
#include "tele/tele_options.h"
#include "tele/tele_side_menu.h"
#include "tray_accounts_menu.h"
#include "ui/basic_click_handlers.h"
#include "ui/boxes/confirm_box.h"
#include "ui/painter.h"
#include "ui/text/text_utilities.h"
#include "ui/widgets/menu/menu.h"
#include "ui/widgets/menu/menu_action.h"
#include "window/window_controller.h"
#include "window/window_session_controller.h"
#include "styles/style_media_player.h"
#include "styles/style_widgets.h"

namespace Tele {
namespace {

class TrayMenuAction final : public Ui::Menu::Action {
public:
	TrayMenuAction(
		not_null<Ui::Menu::Menu*> parent,
		const style::Menu &st,
		Fn<void()> callback,
		std::shared_ptr<const MenuIcon> icon);

protected:
	void paintEvent(QPaintEvent *e) override;
	void checkStateChanged() override;

private:
	const std::shared_ptr<const MenuIcon> _icon;
	const MenuIcon::PaintFn _paint;

};

TrayMenuAction::TrayMenuAction(
	not_null<Ui::Menu::Menu*> parent,
	const style::Menu &st,
	Fn<void()> callback,
	std::shared_ptr<const MenuIcon> icon)
: Action(parent, st, QString(), std::move(callback), nullptr, nullptr)
, _icon(std::move(icon))
, _paint(_icon ? _icon->bind([=] { update(); }) : MenuIcon::PaintFn()) {
}

void TrayMenuAction::checkStateChanged() {
	update();
}

void TrayMenuAction::paintEvent(QPaintEvent *e) {
	Action::paintEvent(e);
	const auto icon = _paint && MenuHasIcons(st());
	const auto checked = isChecked();
	if (!icon && !checked) {
		return;
	}
	auto p = QPainter(this);
	if (icon) {
		auto hq = PainterHighQualityEnabler(p);
		const auto size = MenuIconSize();
		const auto &position = st().itemIconPosition;
		const auto left = style::RightToLeft()
			? (width() - position.x() - size.width())
			: position.x();
		const auto color = isEnabled()
			? MenuIconColor(st(), isSelected())
			: st().itemFgDisabled->c;
		_paint(p, QRect(QPoint(left, position.y()), size), color);
	}
	if (checked) {
		const auto &check = st::mediaPlayerMenuCheck;
		check.paint(
			p,
			width() - st::mediaPlayerSpeedMenu.activeCheckSkip - check.width(),
			(height() - check.height()) / 2,
			width());
	}
}

[[nodiscard]] const style::Menu &CheckStyle(const style::Menu &st) {
	static auto cache = base::flat_map<
		const style::Menu*,
		std::unique_ptr<style::Menu>>();
	auto &result = cache[&st];
	if (!result) {
		result = std::make_unique<style::Menu>(st);
		result->itemPadding.setRight(st.itemPadding.right()
			+ st::mediaPlayerMenuCheck.width());
	}
	return *result;
}

[[nodiscard]] QString ActionText(const QString &text) {
	return Ui::Text::FixAmpersandInAction(text);
}

[[nodiscard]] QString StateText(const MenuEntry &entry, bool first) {
	const auto &custom = first ? entry.title : entry.secondTitle;
	if (!custom.isEmpty()) {
		return LowerOnly(custom);
	}
	const auto defaults = TrayMenuDefaultStates(entry.key);
	return first ? defaults.first : defaults.second;
}

[[nodiscard]] QString QuitText(const MenuEntry &entry) {
	return entry.title.isEmpty()
		? tr::lng_quit_from_tray(tr::now)
		: LowerOnly(entry.title);
}

[[nodiscard]] std::shared_ptr<const MenuIcon> EntryMenuIcon(
		const MenuEntry &entry) {
	return (TrayMenuIcons() && !entry.icon.isEmpty())
		? SideMenuIcon(entry.icon)
		: nullptr;
}

[[nodiscard]] QString ScriptText(const Scripting::AppMenuItem &item) {
	return item.emoji.isEmpty()
		? item.text
		: (item.emoji + QChar(' ') + item.text);
}

[[nodiscard]] std::shared_ptr<const MenuIcon> ScriptMenuIcon(
		const Scripting::AppMenuItem &item) {
	return (TrayMenuIcons() && item.icon && !item.icon->empty())
		? item.icon->painter()
		: nullptr;
}

[[nodiscard]] std::vector<QString> AccountNames() {
	auto result = std::vector<QString>();
	for (const auto &account : Core::App().domain().orderedAccounts()) {
		if (account->sessionExists()) {
			result.push_back(account->session().user()->name());
		}
	}
	if (result.size() < 2) {
		result.clear();
	}
	return result;
}

[[nodiscard]] std::vector<const MenuEntry*> Arrange(
		const MenuLayout &layout,
		Fn<bool(const MenuEntry&)> present) {
	auto result = std::vector<const MenuEntry*>();
	auto separator = (const MenuEntry*)nullptr;
	for (const auto &entry : layout) {
		if (entry.type == MenuEntry::Type::Separator) {
			if (!result.empty()) {
				separator = &entry;
			}
			continue;
		} else if (entry.type != MenuEntry::Type::Item
			|| entry.hidden
			|| !present(entry)) {
			continue;
		} else if (separator && entry.key != u"accounts"_q) {
			result.push_back(separator);
		}
		separator = nullptr;
		result.push_back(&entry);
	}
	return result;
}

Window::SessionController *ShowMainWindow() {
	const auto window = Core::App().activePrimaryWindow();
	if (!window) {
		return nullptr;
	}
	window->widget()->showFromTray();
	return window->sessionController();
}

void ShowRestartBox() {
	if (const auto window = Core::App().activePrimaryWindow()) {
		window->widget()->showFromTray();
		window->show(Ui::MakeConfirmBox({
			.text = tr::lng_settings_need_restart(),
			.confirmed = [] { Core::Restart(); },
			.confirmText = tr::lng_settings_restart_now(),
			.cancelText = tr::lng_settings_restart_later(),
		}));
	}
}

void OpenLink(const QString &url) {
	auto context = ClickHandlerContext();
	if (const auto controller = ShowMainWindow()) {
		controller->window().hideSettingsAndLayer();
		context.sessionWindow = base::make_weak(controller);
	}
	UrlClickHandler::Open(url, QVariant::fromValue(context));
}

[[nodiscard]] TrayMenuItemDescriptor ExtraItem(
		const MenuEntry &entry,
		std::shared_ptr<const MenuIcon> icon) {
	const auto key = entry.key;
	auto result = TrayMenuItemDescriptor{
		.text = rpl::single(ActionText(TrayMenuEntryTitle(entry))),
		.icon = std::move(icon),
	};
	switch (SideMenuExtraOf(key)) {
	case SideMenuExtra::Option:
	case SideMenuExtra::Switch:
		result.callback = [=] {
			SideMenuFlipToggle(key, ShowRestartBox);
		};
		result.checked = SideMenuToggleValue(key);
		break;
	case SideMenuExtra::Page:
		result.callback = [=] {
			if (const auto controller = ShowMainWindow()) {
				SideMenuOpenPage(key, controller);
			}
		};
		break;
	case SideMenuExtra::Link: {
		const auto url = SideMenuNormalizedLink(entry.target);
		result.callback = [=] {
			OpenLink(url);
		};
	} break;
	case SideMenuExtra::None: break;
	}
	return result;
}

void AddItem(
		Platform::Tray &tray,
		TrayMenuItemDescriptor &&item,
		[[maybe_unused]] bool icons) {
#ifdef Q_OS_WIN
	if (icons) {
		tray.addIconAction(
			std::move(item.text),
			std::move(item.callback),
			std::move(item.icon),
			std::move(item.checked));
		return;
	}
#endif // Q_OS_WIN
	if (item.checked) {
		tray.addCheckableAction(
			std::move(item.text),
			std::move(*item.checked),
			std::move(item.callback));
	} else {
		tray.addAction(std::move(item.text), std::move(item.callback));
	}
}

} // namespace

bool FillTrayMenu(Platform::Tray &tray, const TrayMenuHooks &hooks) {
	const auto locked = Core::App().passcodeLocked();
	const auto scripts = locked
		? std::vector<Scripting::AppMenuItem>()
		: Scripting::ScriptTrayMenuItems();
	const auto scriptIcons = TrayMenuIcons()
		&& ranges::any_of(scripts, [](const Scripting::AppMenuItem &item) {
			return item.icon && !item.icon->empty();
		});
	if (!MenuLayoutCustom(MenuKind::Tray) && !scriptIcons) {
		return false;
	}
	const auto layout = CurrentMenuLayout(MenuKind::Tray);
	const auto shown = Arrange(layout, [&](const MenuEntry &entry) {
		const auto &key = entry.key;
		if (key == u"show_hide"_q || key == u"quit"_q) {
			return true;
		} else if (key == u"notifications"_q) {
			return !locked;
		} else if (key == u"scripts"_q) {
			return !scripts.empty();
		} else if (key == u"accounts"_q) {
			return !locked && Platform::IsMac() && !AccountNames().empty();
		}
		return !locked && SideMenuEntryValid(entry);
	});
	auto icons = base::flat_map<
		const MenuEntry*,
		std::shared_ptr<const MenuIcon>>();
	for (const auto entry : shown) {
		if (auto icon = EntryMenuIcon(*entry)) {
			icons.emplace(entry, std::move(icon));
		}
	}
	const auto withIcons = !icons.empty()
		|| (scriptIcons
			&& ranges::contains(shown, u"scripts"_q, &MenuEntry::key));
	const auto iconFor = [&](const MenuEntry *entry) {
		const auto i = icons.find(entry);
		return (i != end(icons))
			? i->second
			: std::shared_ptr<const MenuIcon>();
	};
#ifdef Q_OS_WIN
	tray.setMenuIcons(withIcons);
#endif // Q_OS_WIN
	for (const auto entry : shown) {
		const auto &key = entry->key;
		if (entry->type == MenuEntry::Type::Separator) {
			tray.addSeparator();
		} else if (key == u"show_hide"_q) {
			const auto active = hooks.windowActive;
			AddItem(tray, {
				.text = hooks.textUpdates() | rpl::map([=, copy = *entry] {
					return ActionText(StateText(copy, active()));
				}),
				.callback = hooks.showHide,
				.icon = iconFor(entry),
			}, withIcons);
		} else if (key == u"notifications"_q) {
			AddItem(tray, {
				.text = hooks.textUpdates() | rpl::map([copy = *entry] {
					const auto on = Core::App().settings().desktopNotify();
					return ActionText(StateText(copy, on));
				}),
				.callback = hooks.toggleNotifications,
				.icon = iconFor(entry),
			}, withIcons);
		} else if (key == u"scripts"_q) {
			for (const auto &script : scripts) {
				const auto callback = script.callback;
				AddItem(tray, {
					.text = rpl::single(ScriptText(script)),
					.callback = [=] {
						if (callback) {
							callback();
						}
					},
					.icon = ScriptMenuIcon(script),
				}, withIcons);
			}
		} else if (key == u"quit"_q) {
			auto text = entry->title.isEmpty()
				? tr::lng_quit_from_tray()
				: rpl::single(ActionText(QuitText(*entry))) | rpl::type_erased;
			AddItem(tray, {
				.text = std::move(text),
				.callback = [] { Core::Quit(); },
				.icon = iconFor(entry),
			}, withIcons);
		} else if (key == u"accounts"_q) {
			Core::TrayAccountsMenu::Fill(tray);
		} else {
			AddItem(tray, ExtraItem(*entry, iconFor(entry)), withIcons);
		}
	}
	return true;
}

rpl::producer<> TrayMenuLayoutChanges() {
	const auto current = [] {
		return MenuLayoutCustom(MenuKind::Tray)
			? SerializeMenuLayout(CurrentMenuLayout(MenuKind::Tray))
			: QString();
	};
	auto layout = rpl::single(
		rpl::empty
	) | rpl::then(
		MenuLayoutsChanges()
	) | rpl::map(
		current
	) | rpl::distinct_until_changed(
	) | rpl::skip(1) | rpl::to_empty;
	auto environment = rpl::merge(
		Lang::Updated(),
		Core::App().domain().accountsChanges(),
		Core::App().domain().activeSessionChanges() | rpl::to_empty
	) | rpl::filter([] {
		return MenuLayoutCustom(MenuKind::Tray);
	});
	return rpl::merge(std::move(layout), std::move(environment));
}

not_null<Ui::Menu::ItemBase*> AddTrayMenuItem(
		not_null<Ui::Menu::Menu*> menu,
		TrayMenuItemDescriptor &&descriptor) {
	const auto checkable = descriptor.checked.has_value();
	const auto &st = menu->st();
	const auto raw = menu->addAction(base::make_unique_q<TrayMenuAction>(
		menu,
		checkable ? CheckStyle(st) : st,
		std::move(descriptor.callback),
		MenuHasIcons(st) ? std::move(descriptor.icon) : nullptr));
	raw->setCheckable(checkable);
	std::move(
		descriptor.text
	) | rpl::on_next([=](const QString &text) {
		raw->setText(text);
	}, raw->lifetime());
	if (checkable) {
		std::move(
			*descriptor.checked
		) | rpl::on_next([=](bool checked) {
			raw->setChecked(checked);
		}, raw->lifetime());
	}
	return raw;
}

bool TrayMenuIcons() {
	return Platform::IsWindows();
}

bool TrayMenuTwoStates(const QString &key) {
	return (key == u"show_hide"_q) || (key == u"notifications"_q);
}

std::pair<QString, QString> TrayMenuDefaultStates(const QString &key) {
	if (key == u"show_hide"_q) {
		return {
			tr::lng_minimize_to_tray(tr::now),
			tr::lng_open_from_tray(tr::now),
		};
	} else if (key == u"notifications"_q) {
		return {
			tr::lng_disable_notifications_from_tray(tr::now),
			tr::lng_enable_notifications_from_tray(tr::now),
		};
	}
	return {};
}

QString TrayMenuDefaultTitle(const MenuEntry &entry) {
	if (const auto item = LookupMenuItem(MenuKind::Tray, entry.key)) {
		return MenuItemLabel(*item);
	}
	return SideMenuDefaultTitle(entry);
}

QString TrayMenuEntryTitle(const MenuEntry &entry) {
	if (TrayMenuTwoStates(entry.key)) {
		return StateText(entry, true) + u" / "_q + StateText(entry, false);
	} else if (entry.key == u"quit"_q) {
		return QuitText(entry);
	} else if (LookupMenuItem(MenuKind::Tray, entry.key)) {
		return TrayMenuDefaultTitle(entry);
	}
	return SideMenuEntryTitle(entry);
}

const style::icon *TrayMenuEntryIcon(const MenuEntry &entry) {
	return (TrayMenuIcons() && !entry.icon.isEmpty())
		? Scripting::MenuIconByName(entry.icon.trimmed())
		: nullptr;
}

bool TrayMenuHasIcons(const MenuLayout &layout) {
	return ranges::any_of(layout, [](const MenuEntry &entry) {
		return (entry.type == MenuEntry::Type::Item)
			&& !entry.hidden
			&& (EntryMenuIcon(entry) != nullptr);
	});
}

void FillTrayMenuPreview(
		not_null<Ui::Menu::Menu*> menu,
		const MenuLayout &layout) {
	const auto shown = Arrange(layout, [](const MenuEntry &entry) {
		return (entry.key == u"accounts"_q)
			? Platform::IsMac()
			: (LookupMenuItem(MenuKind::Tray, entry.key)
				|| SideMenuEntryValid(entry));
	});
	const auto add = [&](
			const QString &text,
			std::shared_ptr<const MenuIcon> icon) {
		return AddTrayMenuItem(menu, {
			.text = rpl::single(text),
			.icon = std::move(icon),
		});
	};
	const auto placeholder = [&](const MenuEntry &entry) {
		add(TrayMenuDefaultTitle(entry), nullptr)->setEnabled(false);
	};
	for (const auto entry : shown) {
		const auto &key = entry->key;
		if (entry->type == MenuEntry::Type::Separator) {
			menu->addSeparator();
		} else if (key == u"show_hide"_q) {
			add(ActionText(StateText(*entry, true)), EntryMenuIcon(*entry));
		} else if (key == u"notifications"_q) {
			const auto on = Core::App().settings().desktopNotify();
			add(ActionText(StateText(*entry, on)), EntryMenuIcon(*entry));
		} else if (key == u"scripts"_q) {
			const auto scripts = Scripting::ScriptTrayMenuItems();
			for (const auto &script : scripts) {
				add(ScriptText(script), ScriptMenuIcon(script));
			}
			if (scripts.empty()) {
				placeholder(*entry);
			}
		} else if (key == u"quit"_q) {
			add(ActionText(QuitText(*entry)), EntryMenuIcon(*entry));
		} else if (key == u"accounts"_q) {
			if (!menu->empty()) {
				menu->addSeparator();
			}
			const auto names = AccountNames();
			for (const auto &name : names) {
				add(ActionText(name), nullptr);
			}
			if (names.empty()) {
				placeholder(*entry);
			}
		} else {
			auto item = ExtraItem(*entry, EntryMenuIcon(*entry));
			item.callback = nullptr;
			AddTrayMenuItem(menu, std::move(item));
		}
	}
}

} // namespace Tele
