#include "tele/scripting/tele_script_menus.h"
#include "tele/scripting/tele_script_menus_ui.h"
#include "tele/scripting/tele_script_icons.h"

#include "core/application.h"
#include "main/main_account.h"
#include "main/main_domain.h"
#include "platform/platform_tray.h"
#include "settings/settings_common.h"
#include "tele/tele_side_menu.h"
#include "ui/widgets/buttons.h"
#include "ui/widgets/shadow.h"
#include "ui/wrap/vertical_layout.h"
#include "window/window_session_controller.h"
#include "styles/style_window.h"
#include "styles/style_window_main_menu.h"

namespace Tele::Scripting {
namespace {

struct OwnerItems {
	const void *owner = nullptr;
	std::vector<AppMenuItem> items;
};

struct Registry {
	std::vector<OwnerItems> owners;
	rpl::event_stream<> changes;
};

[[nodiscard]] Registry &MainMenuRegistry() {
	static auto result = Registry();
	return result;
}

[[nodiscard]] Registry &TrayRegistry() {
	static auto result = Registry();
	return result;
}

void SetItems(
		Registry &registry,
		const void *owner,
		std::vector<AppMenuItem> items) {
	auto &owners = registry.owners;
	const auto i = ranges::find(owners, owner, &OwnerItems::owner);
	if (items.empty()) {
		if (i == end(owners)) {
			return;
		}
		owners.erase(i);
	} else if (i != end(owners)) {
		i->items = std::move(items);
	} else {
		owners.push_back({ .owner = owner, .items = std::move(items) });
	}
	registry.changes.fire({});
}

[[nodiscard]] std::vector<AppMenuItem> CollectItems(
		const Registry &registry,
		Main::Session *session) {
	auto result = std::vector<AppMenuItem>();
	for (const auto &entry : registry.owners) {
		const auto owner = entry.items.front().session;
		if (!owner || owner == session) {
			result.insert(end(result), begin(entry.items), end(entry.items));
		}
	}
	return result;
}

[[nodiscard]] std::vector<AppMenuItem> CollectTrayItems() {
	const auto &owners = TrayRegistry().owners;
	if (owners.empty() || !Core::App().domain().started()) {
		return {};
	}
	const auto &account = Core::App().activeAccount();
	const auto active = account.sessionExists()
		? &account.session()
		: nullptr;
	auto chosen = base::flat_map<QString, const OwnerItems*>();
	for (const auto &entry : owners) {
		if (!entry.items.front().session) {
			continue;
		}
		auto &already = chosen[entry.items.front().script];
		if (!already || entry.items.front().session == active) {
			already = &entry;
		}
	}
	auto result = std::vector<AppMenuItem>();
	for (const auto &entry : owners) {
		if (!entry.items.front().session
			|| chosen[entry.items.front().script] == &entry) {
			result.insert(end(result), begin(entry.items), end(entry.items));
		}
	}
	return result;
}

[[nodiscard]] QString ItemText(const AppMenuItem &item) {
	return item.emoji.isEmpty()
		? item.text
		: (item.emoji + QChar(' ') + item.text);
}

} // namespace

void SetScriptMainMenuItems(
		const void *owner,
		std::vector<AppMenuItem> items) {
	SetItems(MainMenuRegistry(), owner, std::move(items));
}

void SetScriptTrayMenuItems(
		const void *owner,
		std::vector<AppMenuItem> items) {
	SetItems(TrayRegistry(), owner, std::move(items));
}

std::vector<AppMenuItem> ScriptMainMenuItems(Main::Session *session) {
	return CollectItems(MainMenuRegistry(), session);
}

std::vector<AppMenuItem> ScriptTrayMenuItems() {
	return CollectTrayItems();
}

void AddScriptMainMenuItems(
		not_null<Ui::VerticalLayout*> menu,
		not_null<Window::SessionController*> controller,
		Fn<void()> close) {
	MarkSideMenuItem(menu, u"scripts"_q);
	const auto wrap = menu->add(object_ptr<Ui::VerticalLayout>(menu));
	const auto session = &controller->session();
	const auto fill = [=] {
		wrap->clear();
		const auto items = CollectItems(MainMenuRegistry(), session);
		if (items.empty()) {
			return;
		} else if (!SideMenuArranged(menu)) {
			wrap->add(
				object_ptr<Ui::PlainShadow>(wrap),
				{ 0, st::mainMenuSkip, 0, st::mainMenuSkip });
		}
		for (const auto &item : items) {
			const auto callback = item.callback;
			const auto icon = item.icon;
			const auto button = Settings::AddButtonWithIcon(
				wrap,
				rpl::single(ItemText(item)),
				st::mainMenuButton,
				((icon && icon->builtin)
					? Settings::IconDescriptor{ .icon = icon->builtin }
					: Settings::IconDescriptor()));
			if (icon && icon->custom) {
				AddMenuIconToButton(
					button,
					st::mainMenuButton.iconLeft,
					icon->custom);
			}
			SetupSideMenuRowMenu(button, u"scripts"_q, controller);
			button->setClickedCallback([=] {
				const auto hide = close;
				const auto copy = callback;
				hide();
				if (copy) {
					crl::on_main([=] { copy(); });
				}
			});
		}
		wrap->resizeToWidth(menu->width());
	};
	fill();
	MainMenuRegistry().changes.events(
	) | rpl::on_next(fill, wrap->lifetime());
}

rpl::producer<> ScriptTrayMenuChanges() {
	return rpl::merge(
		TrayRegistry().changes.events(),
		Core::App().domain().activeSessionChanges(
		) | rpl::filter([] {
			return !TrayRegistry().owners.empty();
		}) | rpl::to_empty);
}

void FillScriptTrayMenu(Platform::Tray &tray) {
	if (Core::App().passcodeLocked()) {
		return;
	}
	for (const auto &item : CollectTrayItems()) {
		const auto callback = item.callback;
		tray.addAction(rpl::single(ItemText(item)), [=] {
			if (callback) {
				callback();
			}
		});
	}
}

} // namespace Tele::Scripting
