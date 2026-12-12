#include "tele/scripting/tele_script_hooks.h"
#include "tele/tele_menu_apply.h"

#include "base/event_filter.h"
#include "base/qt/qt_key_modifiers.h"
#include "data/data_forum_topic.h"
#include "data/data_peer.h"
#include "data/data_user.h"
#include "dialogs/dialogs_key.h"
#include "menu/menu_send_details.h"
#include "tele/tele_lowercase.h"
#include "tele/tele_menu_editor.h"
#include "tele/tele_menu_icon.h"
#include "tele/tele_menu_registry.h"
#include "ui/qt_object_factory.h"
#include "ui/widgets/fields/input_field.h"
#include "ui/widgets/menu/menu.h"
#include "ui/widgets/menu/menu_action.h"
#include "ui/widgets/menu/menu_separator.h"
#include "ui/widgets/menu/menu_toggle.h"
#include "ui/widgets/popup_menu.h"
#include "styles/style_chat.h"
#include "styles/style_widgets.h"

#include <typeinfo>

namespace Tele {
namespace {

class Tag final : public QObject {
public:
	explicit Tag(not_null<Ui::Menu::ItemBase*> item) : QObject(item.get()) {
	}

	QString key;
	const style::icon *icon = nullptr;
	std::shared_ptr<const MenuIcon> custom;
	Fn<void(not_null<Ui::PopupMenu*>)> fill;
	bool hasIcon = false;

};

[[nodiscard]] Tag *FindTag(not_null<Ui::Menu::ItemBase*> item) {
	for (const auto child : item->children()) {
		if (const auto tag = dynamic_cast<Tag*>(child)) {
			return tag;
		}
	}
	return nullptr;
}

[[nodiscard]] not_null<Tag*> EnsureTag(not_null<Ui::Menu::ItemBase*> item) {
	if (const auto tag = FindTag(item)) {
		return tag;
	}
	return new Tag(item);
}

struct Matcher {
	QString text;
	QString suffix;
	const char *name = nullptr;
	const style::icon *icon = nullptr;
	int item = 0;
	bool counted = false;
	bool prefix = false;
};

enum class ElementKind : uchar {
	Plain,
	Toggle,
	Fixed,
};

struct Element {
	not_null<Ui::Menu::ItemBase*> action;
	int index = 0;
	int item = -1;
	ElementKind kind = ElementKind::Fixed;
	const style::icon *icon = nullptr;
	std::shared_ptr<const MenuIcon> custom;
	const style::Menu *st = nullptr;
	Fn<void(not_null<Ui::PopupMenu*>)> fill;
	QString text;
	const style::MenuSeparator *separatorBefore = nullptr;
	const style::MenuSeparator *separatorAfter = nullptr;
	bool hasSeparatorBefore = false;
	bool hasSeparatorAfter = false;
	bool checkable = false;
	bool checked = false;
	bool submenu = false;
	bool placed = false;
	bool hidden = false;
};

struct Node {
	enum class Type : uchar {
		Element,
		Separator,
		Submenu,
	};
	Type type = Type::Element;
	int element = -1;
	const style::MenuSeparator *separator = nullptr;
	MenuSeparatorStyle style = MenuSeparatorStyle::Auto;
	bool styled = false;
	QString title;
	const style::icon *icon = nullptr;
	std::vector<Node> children;
};

struct Context {
	const MenuInfo &info;
	const style::Menu &st;
	std::vector<Element> &elements;
	base::flat_map<QString, std::vector<int>> byKey;
};

[[nodiscard]] std::vector<Matcher> CollectMatchers(
		const MenuInfo &info,
		const style::ComposeIcons *icons) {
	auto result = std::vector<Matcher>();
	for (auto item = 0; item != int(info.items.size()); ++item) {
		for (const auto &phrase : info.items[item].phrases) {
			const auto icon = (phrase.compose && icons)
				? phrase.compose(*icons)
				: phrase.icon;
			if (phrase.name) {
				result.push_back({
					.name = phrase.name,
					.icon = icon,
					.item = item,
				});
			} else if (!phrase.text) {
				continue;
			} else if (phrase.counted) {
				for (const auto count : { 1, 2, 5 }) {
					const auto sample = phrase.text(count);
					const auto number = QString::number(count);
					const auto position = sample.indexOf(number);
					if (position < 0) {
						continue;
					}
					result.push_back({
						.text = sample.left(position),
						.suffix = sample.mid(position + number.size()),
						.icon = icon,
						.item = item,
						.counted = true,
					});
				}
			} else {
				result.push_back({
					.text = phrase.text(0),
					.icon = icon,
					.item = item,
					.prefix = phrase.prefix,
				});
			}
		}
	}
	return result;
}

[[nodiscard]] bool Matches(
		const Matcher &matcher,
		not_null<Ui::Menu::ItemBase*> action) {
	if (matcher.name) {
		return (action->objectName() == QLatin1String(matcher.name));
	}
	const auto text = action->text();
	if (matcher.counted) {
		const auto from = int(matcher.text.size());
		const auto till = int(text.size() - matcher.suffix.size());
		return (till > from)
			&& text.startsWith(matcher.text)
			&& text.endsWith(matcher.suffix)
			&& text[from].isDigit();
	} else if (matcher.prefix) {
		return text.startsWith(matcher.text);
	}
	return (text == matcher.text)
		|| (text.size() > matcher.text.size()
			&& text.startsWith(matcher.text)
			&& text[matcher.text.size()] == QChar('\t'));
}

[[nodiscard]] const style::MenuSeparator *SeparatorStyle(
		not_null<Ui::Menu::ItemBase*> widget,
		const style::Menu &st) {
	const auto height = [](const style::MenuSeparator &separator) {
		return separator.padding.top()
			+ separator.width
			+ separator.padding.bottom();
	};
	return (widget->height() == height(st::expandedMenuSeparator))
		? &st::expandedMenuSeparator
		: &st.separator;
}

[[nodiscard]] std::vector<Element> CollectElements(
		not_null<Ui::Menu::Menu*> raw,
		const MenuInfo &info,
		const style::ComposeIcons *icons) {
	const auto matchers = CollectMatchers(info, icons);
	const auto &items = raw->items();
	auto result = std::vector<Element>();
	const style::MenuSeparator *separator = nullptr;
	auto hasSeparator = false;
	for (auto i = 0; i != int(items.size()); ++i) {
		const auto widget = items[i].get();
		const auto action = widget;
		if (action->isSeparator()) {
			separator = SeparatorStyle(widget, raw->st());
			hasSeparator = true;
			if (!result.empty() && !result.back().hasSeparatorAfter) {
				result.back().hasSeparatorAfter = true;
				result.back().separatorAfter = separator;
			}
			continue;
		}
		auto element = Element{ .action = action, .index = i };
		element.hasSeparatorBefore = base::take(hasSeparator);
		element.separatorBefore = base::take(separator);
		const auto tag = FindTag(action);
		if (tag && !tag->key.isEmpty()) {
			const auto &items = info.items;
			const auto j = ranges::find(items, tag->key, &MenuItemInfo::key);
			if (j != end(items)) {
				element.item = int(j - begin(info.items));
				element.icon = MenuItemIcon(*j);
			}
		}
		if (element.item < 0) {
			for (const auto &matcher : matchers) {
				if (Matches(matcher, action)) {
					element.item = matcher.item;
					element.icon = matcher.icon;
					break;
				}
			}
		}
		if (tag && tag->hasIcon) {
			element.icon = tag->icon;
		}
		if (tag) {
			element.fill = tag->fill;
			element.custom = tag->custom;
		}
		const auto known = (element.item >= 0)
			|| (tag && (tag->hasIcon || tag->custom));
		const auto fixed = (element.item >= 0)
			&& (info.items[element.item].flags & MenuItemFlag::Fixed);
		const auto &type = typeid(*widget);
		const auto plain = (type == typeid(Ui::Menu::Action))
			|| (type == typeid(Ui::Menu::ImportedAction))
			|| (type == typeid(IconMenuAction));
		if (known && !fixed && plain) {
			element.kind = ElementKind::Plain;
		} else if (known && !fixed && type == typeid(Ui::Menu::Toggle)) {
			element.kind = ElementKind::Toggle;
		}
		if (element.kind != ElementKind::Fixed) {
			element.st = &static_cast<Ui::Menu::Action*>(widget)->st();
			element.text = action->text();
			element.checkable = action->isCheckable();
			element.checked = action->isChecked();
		}
		element.submenu = action->hasSubmenu();
		result.push_back(std::move(element));
	}
	return result;
}

void HideAll(const MenuLayout &layout, Context &context) {
	for (const auto &entry : layout) {
		if (entry.type == MenuEntry::Type::Item) {
			if (const auto i = context.byKey.find(entry.key)
				; i != end(context.byKey)) {
				for (const auto index : i->second) {
					context.elements[index].hidden = true;
				}
			}
		} else if (entry.type == MenuEntry::Type::Submenu) {
			HideAll(entry.entries, context);
		}
	}
}

void Emit(
		const MenuLayout &layout,
		std::vector<Node> &out,
		Context &context) {
	for (const auto &entry : layout) {
		if (entry.type == MenuEntry::Type::Separator) {
			out.push_back({
				.type = Node::Type::Separator,
				.style = entry.separator,
			});
		} else if (entry.type == MenuEntry::Type::Submenu) {
			if (entry.hidden) {
				HideAll(entry.entries, context);
				continue;
			}
			auto node = Node{
				.type = Node::Type::Submenu,
				.title = entry.title,
				.icon = MenuSubmenuIcon(entry.icon),
			};
			Emit(entry.entries, node.children, context);
			out.push_back(std::move(node));
		} else if (const auto i = context.byKey.find(entry.key)
			; i != end(context.byKey)) {
			for (const auto index : i->second) {
				auto &element = context.elements[index];
				if (entry.hidden) {
					element.hidden = true;
				} else {
					element.placed = true;
					out.push_back({ .element = index });
				}
			}
		}
	}
}

[[nodiscard]] bool Movable(const Element &element) {
	return (element.kind != ElementKind::Fixed)
		&& (!element.submenu || element.fill);
}

void Extract(
		std::vector<Node> &list,
		std::vector<Node> &lifted,
		const std::vector<Element> &elements) {
	for (auto i = list.begin(); i != list.end();) {
		if (i->type == Node::Type::Submenu) {
			Extract(i->children, lifted, elements);
			++i;
		} else if (i->type == Node::Type::Element
			&& !Movable(elements[i->element])) {
			lifted.push_back(std::move(*i));
			i = list.erase(i);
		} else {
			++i;
		}
	}
}

void Lift(std::vector<Node> &top, const std::vector<Element> &elements) {
	for (auto i = 0; i < int(top.size()); ++i) {
		if (top[i].type != Node::Type::Submenu) {
			continue;
		}
		auto lifted = std::vector<Node>();
		Extract(top[i].children, lifted, elements);
		const auto count = int(lifted.size());
		top.insert(
			top.begin() + i,
			std::make_move_iterator(lifted.begin()),
			std::make_move_iterator(lifted.end()));
		i += count;
	}
}

[[nodiscard]] bool Contains(const Node &node, int element) {
	if (node.type == Node::Type::Element) {
		return (node.element == element);
	} else if (node.type == Node::Type::Submenu) {
		return ranges::any_of(node.children, [&](const Node &child) {
			return Contains(child, element);
		});
	}
	return false;
}

void PlaceUnknown(std::vector<Node> &top, std::vector<Element> &elements) {
	for (auto index = 0; index != int(elements.size()); ++index) {
		auto &element = elements[index];
		if (element.placed || element.hidden) {
			continue;
		}
		auto position = 0;
		for (auto previous = index - 1; previous >= 0; --previous) {
			if (!elements[previous].placed) {
				continue;
			}
			const auto i = ranges::find_if(top, [&](const Node &node) {
				return Contains(node, previous);
			});
			if (i != end(top)) {
				position = int(i - begin(top)) + 1;
				break;
			}
		}
		auto nodes = std::vector<Node>();
		if (element.hasSeparatorBefore) {
			nodes.push_back({
				.type = Node::Type::Separator,
				.separator = element.separatorBefore,
				.styled = true,
			});
		}
		nodes.push_back({ .element = index });
		if (element.hasSeparatorAfter) {
			nodes.push_back({
				.type = Node::Type::Separator,
				.separator = element.separatorAfter,
				.styled = true,
			});
		}
		top.insert(
			top.begin() + position,
			std::make_move_iterator(nodes.begin()),
			std::make_move_iterator(nodes.end()));
		element.placed = true;
	}
}

[[nodiscard]] bool HasItems(const Node &node) {
	return ranges::any_of(node.children, [](const Node &child) {
		return (child.type != Node::Type::Separator);
	});
}

[[nodiscard]] bool Redundant(
		const Node &node,
		const std::vector<Element> &elements) {
	if (node.children.size() != 1
		|| node.children.front().type != Node::Type::Element
		|| node.title.isEmpty()) {
		return false;
	}
	const auto &element = elements[node.children.front().element];
	return element.action->text().startsWith(
		node.title,
		Qt::CaseInsensitive);
}

void Collapse(
		std::vector<Node> &list,
		const Context &context,
		bool top) {
	for (auto i = list.begin(); i != list.end();) {
		if (i->type == Node::Type::Submenu) {
			Collapse(i->children, context, false);
			if (!HasItems(*i)) {
				i = list.erase(i);
				continue;
			} else if (Redundant(*i, context.elements)) {
				auto child = std::move(i->children.front());
				*i = std::move(child);
			}
		}
		++i;
	}
	const auto resolve = [&](const Node &node, const Node &next) {
		if (node.styled && node.separator) {
			return node.separator;
		}
		const auto item = (next.type == Node::Type::Element)
			? context.elements[next.element].item
			: -1;
		const auto expanded = (item >= 0)
			&& (context.info.items[item].flags & MenuItemFlag::Expanded);
		return &MenuSeparatorFor(context.st, node.style, expanded, top);
	};
	auto result = std::vector<Node>();
	auto run = std::vector<Node>();
	result.reserve(list.size());
	for (auto &node : list) {
		if (node.type == Node::Type::Separator) {
			run.push_back(std::move(node));
			continue;
		} else if (!run.empty() && !result.empty()) {
			auto thickest = (const style::MenuSeparator*)nullptr;
			for (const auto &separator : run) {
				const auto resolved = resolve(separator, node);
				if (!thickest || resolved->width > thickest->width) {
					thickest = resolved;
				}
			}
			result.push_back({
				.type = Node::Type::Separator,
				.separator = thickest,
				.styled = true,
			});
		}
		run.clear();
		result.push_back(std::move(node));
	}
	list = std::move(result);
}

void KeepFixedOrder(
		std::vector<Node> &top,
		const std::vector<Element> &elements) {
	auto positions = std::vector<int>();
	auto fixed = std::vector<int>();
	for (auto i = 0; i != int(top.size()); ++i) {
		const auto &node = top[i];
		if (node.type == Node::Type::Element
			&& elements[node.element].kind == ElementKind::Fixed) {
			positions.push_back(i);
			fixed.push_back(node.element);
		}
	}
	ranges::sort(fixed);
	for (auto i = 0; i != int(positions.size()); ++i) {
		top[positions[i]].element = fixed[i];
	}
}

void FitToggleNow(not_null<Ui::Menu::Toggle*> item) {
	const auto &st = item->st();
	const auto &toggle = st.itemToggle;
	const auto text = item->text().split('\t').front();
	const auto needed = std::clamp(
		st.itemPadding.left()
			+ st.itemStyle.font->width(text)
			+ st.itemRightSkip
			+ toggle.border * 2
			+ toggle.diameter
			+ toggle.width
			- st.itemToggleShift
			+ st.itemPadding.right(),
		st.widthMin,
		st.widthMax);
	if (item->minWidth() < needed) {
		item->setMinWidth(needed);
	}
}

[[nodiscard]] base::unique_qptr<Ui::Menu::ItemBase> MakeItem(
		not_null<Ui::Menu::Menu*> parent,
		const style::Menu &topSt,
		const Element &element) {
	const auto &st = (element.st && element.st != &topSt)
		? *element.st
		: parent->st();
	auto result = base::unique_qptr<Ui::Menu::ItemBase>();
	if (element.kind == ElementKind::Toggle) {
		result = base::make_unique_q<Ui::Menu::Toggle>(
			parent,
			st,
			element.text,
			Fn<void()>(),
			element.icon,
			element.icon);
	} else if (element.custom) {
		result = base::make_unique_q<IconMenuAction>(
			parent,
			st,
			element.text,
			nullptr,
			element.custom);
	} else {
		result = base::make_unique_q<Ui::Menu::Action>(
			parent,
			st,
			element.text,
			nullptr,
			element.icon,
			element.icon);
	}
	const auto original = element.action;
	result->setCheckable(element.checkable);
	result->setChecked(element.checked);
	result->setEnabled(original->isEnabled());
	result->setPreventClose(original->preventClose());
	const auto weak = QPointer<Ui::Menu::ItemBase>(original.get());
	result->setActionTriggered([=] {
		if (const auto strong = weak.data()) {
			strong->trigger();
		}
	});
	if (element.kind == ElementKind::Toggle) {
		FitToggleNow(static_cast<Ui::Menu::Toggle*>(result.get()));
	}
	return result;
}

[[nodiscard]] base::unique_qptr<Ui::Menu::ItemBase> MakeSeparator(
		not_null<Ui::Menu::Menu*> parent,
		const style::MenuSeparator *separator) {
	return base::make_unique_q<Ui::Menu::Separator>(
		parent,
		parent->st(),
		separator ? *separator : parent->st().separator);
}

[[nodiscard]] base::unique_qptr<Ui::Menu::ItemBase> MakeSubmenuItem(
		not_null<Ui::Menu::Menu*> parent,
		const style::Menu &st,
		const Node &node) {
	return base::make_unique_q<Ui::Menu::Action>(
		parent,
		st,
		(node.title == u"Submenu"_q) ? Lower(node.title) : LowerOnly(node.title),
		nullptr,
		node.icon,
		node.icon);
}

void Fill(
		not_null<Ui::PopupMenu*> menu,
		const std::vector<Node> &nodes,
		const style::Menu &topSt,
		const std::vector<Element> &elements);

void FillSubmenu(
		not_null<Ui::PopupMenu*> menu,
		not_null<Ui::Menu::ItemBase*> item,
		const Node &node,
		const style::Menu &topSt,
		const std::vector<Element> &elements) {
	const auto submenu = menu->ensureSubmenu(item, menu->st());
	Fill(submenu, node.children, topSt, elements);
}

void Fill(
		not_null<Ui::PopupMenu*> menu,
		const std::vector<Node> &nodes,
		const style::Menu &topSt,
		const std::vector<Element> &elements) {
	const auto raw = menu->menu();
	for (const auto &node : nodes) {
		if (node.type == Node::Type::Separator) {
			menu->addSeparator(node.separator);
		} else if (node.type == Node::Type::Submenu) {
			const auto item = menu->addAction(
				MakeSubmenuItem(raw, raw->st(), node));
			FillSubmenu(menu, item, node, topSt, elements);
		} else {
			const auto &element = elements[node.element];
			const auto item = menu->addAction(MakeItem(raw, topSt, element));
			if (element.submenu && element.fill) {
				element.fill(menu->ensureSubmenu(item, menu->st()));
			}
		}
	}
}

void Realize(
		not_null<Ui::PopupMenu*> menu,
		const std::vector<Node> &top,
		std::vector<Element> &elements) {
	const auto raw = menu->menu();
	const auto &topSt = raw->st();
	auto keep = base::flat_set<not_null<Ui::Menu::ItemBase*>>();
	for (const auto &element : elements) {
		if (element.kind == ElementKind::Fixed && !element.hidden) {
			keep.emplace(element.action);
		}
	}
	for (auto i = int(raw->items().size()); i != 0;) {
		const auto item = raw->items()[--i].get();
		if (keep.contains(item)) {
			continue;
		} else if (item->isSeparator()) {
			raw->removeAction(i);
		} else {
			raw->takeAction(i).release();
		}
	}
	auto position = 0;
	for (const auto &node : top) {
		if (node.type == Node::Type::Separator) {
			raw->insertAction(
				position++,
				MakeSeparator(raw, node.separator));
		} else if (node.type == Node::Type::Submenu) {
			const auto item = raw->insertAction(
				position++,
				MakeSubmenuItem(raw, topSt, node));
			FillSubmenu(menu, item, node, topSt, elements);
		} else {
			const auto &element = elements[node.element];
			if (element.kind == ElementKind::Fixed) {
				++position;
				continue;
			}
			const auto item = raw->insertAction(
				position++,
				MakeItem(raw, topSt, element));
			if (element.submenu && element.fill) {
				element.fill(menu->ensureSubmenu(item, menu->st()));
			} else if (element.submenu) {
				menu->moveSubmenu(element.action, item);
			}
		}
	}
}

[[nodiscard]] std::optional<bool> LayoutHides(
		const MenuLayout &layout,
		const QString &key) {
	for (const auto &entry : layout) {
		if (entry.type == MenuEntry::Type::Item && entry.key == key) {
			return entry.hidden;
		} else if (entry.type == MenuEntry::Type::Submenu) {
			if (const auto hidden = LayoutHides(entry.entries, key)) {
				return entry.hidden || *hidden;
			}
		}
	}
	return std::nullopt;
}

[[nodiscard]] Ui::PopupMenu *FindPopup(not_null<Ui::Menu::ItemBase*> item) {
	for (auto object = item->parent(); object; object = object->parent()) {
		if (const auto popup = dynamic_cast<Ui::PopupMenu*>(object)) {
			return popup;
		}
	}
	return nullptr;
}

[[nodiscard]] int PeerMenuContext(const Dialogs::EntryState &request) {
	if (request.key.topic()) {
		return 4;
	}
	const auto peer = request.key.peer();
	if (!peer) {
		return -1;
	} else if (const auto user = peer->asUser()) {
		return user->isBot() ? 3 : 0;
	}
	return peer->isBroadcast() ? 2 : 1;
}

[[nodiscard]] int RefineContext(
		const MenuApplyArgs &args,
		const MenuInfo &info,
		const std::vector<Element> &elements) {
	const auto find = [&](const QString &key) -> const Element* {
		const auto i = ranges::find_if(elements, [&](const Element &e) {
			return (e.item >= 0) && (info.items[e.item].key == key);
		});
		return (i != end(elements)) ? &*i : nullptr;
	};
	switch (args.kind) {
	case MenuKind::Message:
		return find(u"clear_selection"_q) ? 5 : args.context;
	case MenuKind::Send:
		return find(u"draft_send"_q) ? 2 : args.context;
	case MenuKind::Field: {
		const auto all = find(u"select_all"_q);
		return (all && all->action->isEnabled()) ? 0 : 1;
	}
	default: return args.context;
	}
}

[[nodiscard]] std::vector<not_null<Ui::PopupMenu*>> OpenSubmenus(
		not_null<Ui::PopupMenu*> menu) {
	auto result = std::vector<not_null<Ui::PopupMenu*>>();
	for (const auto child : menu->children()) {
		const auto popup = dynamic_cast<Ui::PopupMenu*>(child);
		if (popup && popup->isVisible()) {
			result.push_back(popup);
		}
	}
	return result;
}

void CloseSubmenus(not_null<Ui::PopupMenu*> menu) {
	if (OpenSubmenus(menu).empty()) {
		return;
	}
	const auto raw = menu->menu();
	raw->setMouseSelectionFrozen(false);
	raw->setChildShownAction(nullptr);
	const auto &items = raw->items();
	for (auto i = 0; i != int(items.size()); ++i) {
		const auto item = items[i].get();
		if (item->isEnabled()
			&& !item->isSeparator()
			&& !item->hasSubmenu()) {
			raw->setSelected(i, true);
			break;
		}
	}
	raw->clearSelection();
	for (const auto child : OpenSubmenus(menu)) {
		child->hideMenu(true);
	}
}

void CloseSubmenusOutsideItems(not_null<Ui::PopupMenu*> menu) {
	const auto weak = QPointer<Ui::PopupMenu>(menu.get());
	menu->menu()->setMouseMoveDelegate([=](QPoint global) {
		const auto strong = weak.data();
		if (!strong) {
			return;
		}
		const auto inner = strong->inner();
		const auto top = strong->mapToGlobal(inner.topLeft()).y();
		const auto window = QRect(
			strong->mapToGlobal(QPoint()),
			strong->size());
		if (window.contains(global)
			&& (global.y() < top || global.y() >= top + inner.height())) {
			CloseSubmenus(strong);
		}
	});
}

void OpenEditorOnShow(
		not_null<Ui::PopupMenu*> menu,
		MenuKind kind,
		int context) {
	const auto weak = QPointer<Ui::PopupMenu>(menu.get());
	const auto anchor = QPointer<QWidget>(menu->parentWidget());
	const auto done = std::make_shared<bool>(false);
	base::install_event_filter(menu, [=](not_null<QEvent*> e) {
		if (e->type() != QEvent::Show || *done) {
			return base::EventFilterResult::Continue;
		}
		*done = true;
		if (const auto strong = weak.data()) {
			strong->setAttribute(Qt::WA_DontShowOnScreen);
		}
		crl::on_main([=] {
			if (const auto strong = weak.data()) {
				strong->hideMenu(true);
			}
			if (const auto strong = anchor.data()) {
				ShowMenuEditor(strong, kind, context);
			}
		});
		return base::EventFilterResult::Continue;
	});
}

[[nodiscard]] std::optional<MenuKind> PeerMenuKind(
		const Dialogs::EntryState &request) {
	using Section = Dialogs::EntryState::Section;
	if (request.key.folder() || request.key.sublist()) {
		return std::nullopt;
	}
	switch (request.section) {
	case Section::History:
	case Section::Replies: return MenuKind::Chat;
	case Section::Profile: return MenuKind::Profile;
	case Section::ContextMenu: return MenuKind::ChatRow;
	default: return std::nullopt;
	}
}

} // namespace

struct MenuScope::State {
	std::optional<MenuKind> kind;
	int context = -1;
	PeerData *peer = nullptr;
	MsgId topicId = 0;
	QPointer<Ui::Menu::ItemBase> last;
};

const style::MenuSeparator &MenuSeparatorFor(
		const style::Menu &st,
		MenuSeparatorStyle style,
		bool expandedNext,
		bool top) {
	const auto &thick = st::expandedMenuSeparator;
	switch (style) {
	case MenuSeparatorStyle::Thick: return thick;
	case MenuSeparatorStyle::Thin:
		return (st.separator.width >= thick.width)
			? st::defaultMenuSeparator
			: st.separator;
	case MenuSeparatorStyle::Auto: break;
	}
	return (top && expandedNext) ? thick : st.separator;
}

void FitMenuToggle(not_null<Ui::Menu::Toggle*> item) {
	FitToggleNow(item);
}

Ui::Menu::ItemBase *TagMenuAction(
		Ui::Menu::ItemBase *action,
		const QString &key,
		const style::icon *icon) {
	if (action) {
		const auto tag = EnsureTag(action);
		tag->key = key;
		if (icon) {
			tag->icon = icon;
			tag->hasIcon = true;
		}
	}
	return action;
}

Ui::Menu::ItemBase *TagMenuAction(
		Ui::Menu::ItemBase *action,
		const QString &key,
		std::shared_ptr<const MenuIcon> custom) {
	if (action) {
		const auto tag = EnsureTag(action);
		tag->key = key;
		tag->custom = std::move(custom);
	}
	return action;
}

Ui::Menu::ItemBase *TagMenuSubmenu(
		Ui::Menu::ItemBase *action,
		const QString &key,
		Fn<void(not_null<Ui::PopupMenu*>)> fill) {
	if (action) {
		const auto tag = EnsureTag(action);
		tag->key = key;
		tag->fill = std::move(fill);
	}
	return action;
}

void TagLastMenuAction(not_null<Ui::PopupMenu*> menu, const QString &key) {
	const auto &items = menu->menu()->items();
	if (!items.empty()) {
		TagMenuAction(items.back().get(), key);
	}
}

void ApplyMenuLayout(not_null<Ui::PopupMenu*> menu, MenuApplyArgs args) {
	const auto raw = menu->menu();
	if (raw->empty()) {
		return;
	} else if (args.kind == MenuKind::Message) {
		CloseSubmenusOutsideItems(menu);
	}
	const auto &info = LookupMenu(args.kind);
	auto elements = CollectElements(raw, info, args.icons);
	if (ranges::none_of(elements, [](const Element &e) {
		return (e.item >= 0);
	})) {
		return;
	} else if (base::IsAltPressed()) {
		OpenEditorOnShow(
			menu,
			args.kind,
			RefineContext(args, info, elements));
	}
	auto context = Context{
		.info = info,
		.st = raw->st(),
		.elements = elements,
	};
	for (auto i = 0; i != int(elements.size()); ++i) {
		if (elements[i].item >= 0) {
			context.byKey[info.items[elements[i].item].key].push_back(i);
		}
	}
	auto top = std::vector<Node>();
	Emit(CurrentMenuLayout(args.kind), top, context);
	Lift(top, elements);
	PlaceUnknown(top, elements);
	Collapse(top, context, true);
	KeepFixedOrder(top, elements);
	Realize(menu, top, elements);
}

MenuScope::MenuScope(
	const Dialogs::EntryState &request,
	const Ui::Menu::MenuCallback &callback)
: _state(std::make_shared<State>())
, _callback([state = _state, callback](
		Ui::Menu::MenuCallback::Args &&args) -> Ui::Menu::ItemBase* {
	const auto plain = !args.isSeparator
		&& !args.separatorSt
		&& !args.make
		&& !args.addTopShift;
	const auto icon = args.icon;
	const auto result = callback(std::move(args));
	if (result) {
		state->last = result;
		if (plain) {
			const auto tag = EnsureTag(result);
			if (!tag->hasIcon) {
				tag->icon = icon;
				tag->hasIcon = true;
			}
		}
	}
	return result;
}) {
	_state->kind = PeerMenuKind(request);
	_state->context = PeerMenuContext(request);
	_state->peer = request.key.peer();
	if (const auto topic = request.key.topic()) {
		_state->topicId = topic->rootId();
	}
}

const Ui::Menu::MenuCallback &MenuScope::callback() const {
	return _callback;
}

void MenuScope::apply() const {
	const auto last = _state->last.data();
	if (!_state->kind || !last) {
		return;
	}
	const auto popup = FindPopup(last);
	if (!popup || !ranges::any_of(popup->menu()->items(), [&](
			const base::unique_qptr<Ui::Menu::ItemBase> &item) {
		return (item.get() == last);
	})) {
		return;
	}
	if (const auto peer = _state->peer) {
		Scripting::AppendScriptActions(
			popup,
			*_state->kind,
			peer,
			MsgId(),
			QString(),
			_state->topicId);
	}
	ApplyMenuLayout(popup, {
		.kind = *_state->kind,
		.context = _state->context,
	});
}

void ApplyFolderMenuLayout(not_null<Ui::PopupMenu*> menu, int32 filterId) {
	ApplyMenuLayout(menu, {
		.kind = MenuKind::FolderTab,
		.context = filterId ? 0 : 1,
	});
}

void ApplySendMenuLayout(
		not_null<Ui::PopupMenu*> menu,
		const SendMenu::Details &details,
		const style::ComposeIcons &icons) {
	using namespace SendMenu;
	const auto media = (details.spoiler != SpoilerState::None)
		|| (details.caption != CaptionState::None)
		|| (details.photoQuality != PhotoQualityState::None)
		|| (details.cover != CoverState::None)
		|| details.price.has_value();
	ApplyMenuLayout(menu, {
		.kind = MenuKind::Send,
		.context = media ? 1 : 0,
		.icons = &icons,
	});
}

void SetupFieldMenuLayout(not_null<Ui::InputField*> field) {
	field->addContextMenuHook([](Ui::InputField::ContextMenuRequest request) {
		request.customizePopupMenu([](not_null<Ui::PopupMenu*> menu) {
			ApplyMenuLayout(menu, { .kind = MenuKind::Field });
		});
	});
}

bool MenuLayoutHides(MenuKind kind, const QString &key) {
	return LayoutHides(CurrentMenuLayout(kind), key).value_or(false);
}

} // namespace Tele
