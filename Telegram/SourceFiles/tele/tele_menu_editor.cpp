#include "tele/tele_menu_editor.h"

#include "base/options.h"
#include "base/event_filter.h"
#include "base/timer.h"
#include "core/application.h"
#include "main/main_account.h"
#include "main/main_session.h"
#include "core/shortcuts.h"
#include "lang/lang_keys.h"
#include "tele/tele_lowercase.h"
#include "tele/tele_menu_apply.h"
#include "tele/tele_menu_icon.h"
#include "tele/tele_menu_registry.h"
#include "tele/tele_notices.h"
#include "tele/tele_side_menu.h"
#include "tele/tele_side_menu_boxes.h"
#include "tele/tele_tray_menu.h"
#include "ui/layers/generic_box.h"
#include "ui/layers/show.h"
#include "ui/painter.h"
#include "ui/qt_object_factory.h"
#include "ui/widgets/buttons.h"
#include "ui/widgets/fields/input_field.h"
#include "ui/widgets/menu/menu.h"
#include "ui/widgets/menu/menu_add_action_callback.h"
#include "ui/widgets/menu/menu_add_action_callback_factory.h"
#include "ui/widgets/menu/menu_item_base.h"
#include "ui/widgets/popup_menu.h"
#include "ui/widgets/scroll_area.h"
#include "ui/widgets/shadow.h"
#include "ui/wrap/vertical_layout.h"
#include "window/window_controller.h"
#include "styles/style_basic.h"
#include "styles/style_chat.h"
#include "styles/style_chat_helpers.h"
#include "styles/style_layers.h"
#include "styles/style_media_player.h"
#include "styles/style_menu_icons.h"
#include "styles/style_widgets.h"
#include "styles/style_window_main_menu.h"

#include <QtGui/QClipboard>
#include <QtGui/QGuiApplication>
#include <QtWidgets/QApplication>

namespace Tele {
namespace {

using Path = std::vector<int>;
using Type = MenuEntry::Type;
using SideBox = void(*)(
	not_null<Ui::GenericBox*>,
	MenuEntry,
	Fn<void(MenuEntry)>);

struct State {
	MenuKind kind = MenuKind::Message;
	MenuLayout layout;
	int context = 0;
	rpl::event_stream<> changes;
	std::shared_ptr<Ui::Show> show;
};

[[nodiscard]] QString DefaultTitle() {
	return Lower(u"Submenu"_q);
}

[[nodiscard]] Path Parent(Path path) {
	path.pop_back();
	return path;
}

[[nodiscard]] bool IsPrefix(const Path &prefix, const Path &path) {
	return (prefix.size() <= path.size())
		&& std::equal(prefix.begin(), prefix.end(), path.begin());
}

[[nodiscard]] MenuLayout &Container(MenuLayout &layout, const Path &parent) {
	auto result = &layout;
	for (const auto index : parent) {
		result = &(*result)[index].entries;
	}
	return *result;
}

[[nodiscard]] MenuEntry &At(MenuLayout &layout, const Path &path) {
	return Container(layout, Parent(path))[path.back()];
}

[[nodiscard]] const MenuEntry *Find(
		const MenuLayout &layout,
		const Path &path) {
	auto list = &layout;
	auto result = (const MenuEntry*)nullptr;
	for (const auto index : path) {
		if (!list || index < 0 || index >= int(list->size())) {
			return nullptr;
		}
		result = &(*list)[index];
		list = (result->type == MenuEntry::Type::Submenu)
			? &result->entries
			: nullptr;
	}
	return result;
}

[[nodiscard]] bool IsSubmenu(const MenuLayout &layout, const Path &path) {
	const auto entry = Find(layout, path);
	return entry && (entry->type == MenuEntry::Type::Submenu);
}

void AdjustAfterRemove(const Path &removed, Path &path) {
	const auto depth = int(removed.size()) - 1;
	if (int(path.size()) > depth
		&& std::equal(removed.begin(), removed.begin() + depth, path.begin())
		&& path[depth] > removed.back()) {
		--path[depth];
	}
}

[[nodiscard]] MenuEntry Take(MenuLayout &layout, const Path &path) {
	auto &list = Container(layout, Parent(path));
	auto result = std::move(list[path.back()]);
	list.erase(list.begin() + path.back());
	return result;
}

Path Insert(
		MenuLayout &layout,
		Path parent,
		int index,
		MenuEntry entry) {
	auto &list = Container(layout, parent);
	index = std::clamp(index, 0, int(list.size()));
	list.insert(list.begin() + index, std::move(entry));
	parent.push_back(index);
	return parent;
}

std::optional<Path> Move(
		MenuLayout &layout,
		const Path &from,
		Path parent,
		int index) {
	if (IsPrefix(from, parent)) {
		return std::nullopt;
	} else if (Parent(from) == parent && from.back() < index) {
		--index;
	}
	AdjustAfterRemove(from, parent);
	auto entry = Take(layout, from);
	return Insert(layout, std::move(parent), index, std::move(entry));
}

void CollectSubmenus(
		const MenuLayout &layout,
		Path &prefix,
		std::vector<Path> &result) {
	for (auto i = 0; i != int(layout.size()); ++i) {
		if (layout[i].type != Type::Submenu) {
			continue;
		}
		prefix.push_back(i);
		result.push_back(prefix);
		CollectSubmenus(layout[i].entries, prefix, result);
		prefix.pop_back();
	}
}

[[nodiscard]] const style::PopupMenu &PreviewStyle(MenuKind kind) {
	switch (kind) {
	case MenuKind::ChatRow: return st::popupMenuExpandedSeparator;
	case MenuKind::Field: return st::defaultPopupMenu;
	default: return st::popupMenuWithIcons;
	}
}

[[nodiscard]] bool ExpandedNext(
		MenuKind kind,
		const MenuLayout &list,
		int index) {
	for (auto j = index + 1; j < int(list.size()); ++j) {
		const auto &next = list[j];
		if (next.type == MenuEntry::Type::Separator || next.hidden) {
			continue;
		} else if (next.type == MenuEntry::Type::Item) {
			const auto item = LookupMenuItem(kind, next.key);
			return item && (item->flags & MenuItemFlag::Expanded);
		}
		return false;
	}
	return false;
}

[[nodiscard]] bool SeparatorThick(
		MenuKind kind,
		MenuLayout &layout,
		const Path &path) {
	if (kind == MenuKind::Tray) {
		return false;
	}
	const auto &list = Container(layout, Parent(path));
	const auto &entry = list[path.back()];
	const auto &resolved = MenuSeparatorFor(
		PreviewStyle(kind).menu,
		entry.separator,
		ExpandedNext(kind, list, path.back()),
		path.size() == 1);
	return (resolved.width >= st::expandedMenuSeparator.width);
}

[[nodiscard]] bool SupportAccount() {
	const auto &account = Core::App().activeAccount();
	return account.sessionExists() && account.session().supportMode();
}

[[nodiscard]] bool Listed(const MenuItemInfo &item) {
	return item.active
		&& (!(item.flags & MenuItemFlag::SupportOnly) || SupportAccount());
}

[[nodiscard]] MenuLayout WithListed(MenuKind kind, MenuLayout layout) {
	for (auto i = layout.begin(); i != layout.end();) {
		if (i->type == MenuEntry::Type::Submenu) {
			i->entries = WithListed(kind, std::move(i->entries));
		} else if (i->type == MenuEntry::Type::Item) {
			const auto item = LookupMenuItem(kind, i->key);
			if (item ? !Listed(*item) : IsScriptMenuKey(i->key)) {
				i = layout.erase(i);
				continue;
			}
		}
		++i;
	}
	return layout;
}

[[nodiscard]] bool FeatureOn(const MenuItemInfo &item) {
	if (!item.gate || (item.flags & MenuItemFlag::DefaultGate)) {
		return true;
	}
	const auto &value = base::options::details::Lookup(item.gate).value();
	return !v::is<bool>(value) || v::get<bool>(value);
}

[[nodiscard]] QString FeatureHint(const MenuItemInfo &item) {
	if (FeatureOn(item)) {
		return QString();
	}
	const auto &option = base::options::details::Lookup(item.gate);
	return Lower(u"Turn on %1"_q).arg(Lower(option.name()));
}

[[nodiscard]] const MenuItemInfo *OffItem(
		MenuKind kind,
		const MenuEntry &data) {
	const auto item = (data.type == MenuEntry::Type::Item)
		? LookupMenuItem(kind, data.key)
		: nullptr;
	return (item && !FeatureOn(*item)) ? item : nullptr;
}

[[nodiscard]] bool TopLevelOnly(const MenuItemInfo &item) {
	return (item.flags & MenuItemFlag::Fixed)
		|| (item.flags & MenuItemFlag::TopLevel)
		|| (item.flags & MenuItemFlag::Strip);
}

[[nodiscard]] bool Applies(const MenuItemInfo &item, int context) {
	return !item.contexts
		|| (context >= 0 && (item.contexts & (uint32(1) << context)));
}

[[nodiscard]] std::optional<bool> StripShown(const MenuLayout &layout) {
	for (const auto &entry : layout) {
		if (entry.type == Type::Item && entry.key == u"reactions"_q) {
			return !entry.hidden;
		} else if (entry.type == Type::Submenu) {
			if (const auto shown = StripShown(entry.entries)) {
				return *shown && !entry.hidden;
			}
		}
	}
	return std::nullopt;
}

[[nodiscard]] QString EntryTitle(MenuKind kind, const MenuEntry &entry) {
	if (kind == MenuKind::Side && entry.type == Type::Item) {
		return SideMenuEntryTitle(entry);
	} else if (kind == MenuKind::Tray && entry.type == Type::Item) {
		return TrayMenuEntryTitle(entry);
	} else if (entry.type == Type::Submenu) {
		return (entry.title.isEmpty() || entry.title == u"Submenu"_q)
			? DefaultTitle()
			: MenuSubmenuTitle(entry.title);
	} else if (entry.type == Type::Item) {
		if (const auto item = LookupMenuItem(kind, entry.key)) {
			return MenuItemLabel(*item);
		}
	}
	return QString();
}

[[nodiscard]] const style::icon *EntryIcon(
		MenuKind kind,
		const MenuEntry &entry) {
	if (kind == MenuKind::Side && entry.type == Type::Item) {
		return SideMenuEntryIcon(entry);
	} else if (kind == MenuKind::Tray && entry.type == Type::Item) {
		return TrayMenuEntryIcon(entry);
	} else if (entry.type == Type::Submenu) {
		return MenuSubmenuIcon(entry.icon);
	} else if (entry.type == Type::Item) {
		if (const auto item = LookupMenuItem(kind, entry.key)) {
			return MenuItemIcon(*item);
		}
	}
	return nullptr;
}

class LayoutList final : public Ui::RpWidget {
public:
	LayoutList(QWidget *parent, not_null<State*> state);

	void setScroll(not_null<Ui::ScrollArea*> scroll);
	void refresh();
	void add(MenuEntry entry);

	void startSeparatorDrag();
	void moveSeparatorDrag(QPoint global);
	void finishSeparatorDrag(QPoint global);

protected:
	void paintEvent(QPaintEvent *e) override;
	void mousePressEvent(QMouseEvent *e) override;
	void mouseMoveEvent(QMouseEvent *e) override;
	void mouseReleaseEvent(QMouseEvent *e) override;
	void contextMenuEvent(QContextMenuEvent *e) override;
	void leaveEventHook(QEvent *e) override;

private:
	struct Row {
		Path path;
		Type type = Type::Item;
		int depth = 0;
	};
	struct Drop {
		Path parent;
		int index = -1;
		std::optional<Path> onto;
		int line = -1;
		int lineLeft = 0;
		int highlight = -1;
	};

	[[nodiscard]] int rowHeight() const;
	[[nodiscard]] int indent() const;
	[[nodiscard]] int handleWidth() const;
	[[nodiscard]] int rowLeft(const Row &row) const;
	[[nodiscard]] QRect eyeRect(int index) const;
	[[nodiscard]] int rowAt(int y) const;
	[[nodiscard]] MenuEntry &entry(const Row &row) const;
	[[nodiscard]] std::optional<Drop> computeDrop(QPoint point) const;
	void updateDrop(QPoint point);
	void applyDrop();
	void finishDrag();
	void changed();
	void toggleHidden(const Path &path);
	void setSeparatorStyle(const Path &path, MenuSeparatorStyle style);
	void moveTo(const Path &from, Path parent, int index);
	void takeOut(const Path &path);
	void remove(const Path &path);
	void startRename(const Path &path);
	void showPath(const Path &path);
	void finishRename(bool save);
	void showRowMenu(int index, QPoint global);
	void addSideActions(const Row &row);
	void editSide(const QString &key, SideBox box);
	void autoscroll();
	void paintRow(
		QPainter &p,
		const Row &row,
		int top,
		const QString &accent = QString()) const;
	void paintFloating(QPainter &p, const Row &row, int top) const;
	void paintCustomIcon(QPainter &p, const QString &spec, QRect rect) const;
	[[nodiscard]] bool draggedAway(int index) const;

	const not_null<State*> _state;
	std::vector<Row> _rows;
	Ui::ScrollArea *_scroll = nullptr;
	int _hovered = -1;
	int _pressed = -1;
	QPoint _pressPoint;
	QPoint _dragPoint;
	int _grabOffset = 0;
	bool _dragging = false;
	bool _separatorDrag = false;
	std::optional<Drop> _drop;
	base::Timer _autoscroll;
	base::unique_qptr<Ui::PopupMenu> _menu;
	base::unique_qptr<Ui::InputField> _rename;
	Path _renaming;
	std::unique_ptr<style::InputField> _renameSt;
	const Fn<void()> _repaint;
	mutable base::flat_map<QString, MenuIcon::PaintFn> _customIcons;

};

LayoutList::LayoutList(QWidget *parent, not_null<State*> state)
: RpWidget(parent)
, _state(state)
, _autoscroll([=] { autoscroll(); })
, _repaint([=] { update(); }) {
	setMouseTracking(true);
	setFocusPolicy(Qt::ClickFocus);
	const auto &menu = st::popupMenuWithIcons.menu;
	_renameSt = std::make_unique<style::InputField>(st::defaultInputField);
	const auto frame = st::lineWidth * 4;
	_renameSt->textMargins = style::margins(
		0,
		menu.itemPadding.top() - frame,
		0,
		menu.itemPadding.bottom() - frame);
	_renameSt->placeholderMargins = style::margins();
	_renameSt->placeholderScale = 0.;
	_renameSt->placeholderShift = 0;
	_renameSt->placeholderFont = menu.itemStyle.font;
	_renameSt->border = 0;
	_renameSt->borderActive = 0;
	_renameSt->style = menu.itemStyle;
	_renameSt->textBg = st::windowBgOver;
	_renameSt->textBgActive = st::windowBgOver;
	_renameSt->heightMin = rowHeight() - frame * 2;
	_renameSt->heightMax = rowHeight() - frame * 2;
	_renameSt->widthMin = 0;
	refresh();
}

void LayoutList::setScroll(not_null<Ui::ScrollArea*> scroll) {
	_scroll = scroll;
}

int LayoutList::rowHeight() const {
	const auto &st = st::popupMenuWithIcons.menu;
	return st.itemPadding.top()
		+ st.itemStyle.font->height
		+ st.itemPadding.bottom();
}

int LayoutList::indent() const {
	return st::boxRowPadding.left();
}

int LayoutList::handleWidth() const {
	return st::stickersReorderIcon.width() + st::boxRowPadding.left();
}

int LayoutList::rowLeft(const Row &row) const {
	return handleWidth() + row.depth * indent();
}

QRect LayoutList::eyeRect(int index) const {
	const auto &icon = st::menuIconShowInChat;
	const auto skip = st::boxRowPadding.right() / 2;
	return QRect(
		width() - skip - icon.width(),
		index * rowHeight() + (rowHeight() - icon.height()) / 2,
		icon.width(),
		icon.height());
}

int LayoutList::rowAt(int y) const {
	if (y < 0) {
		return -1;
	}
	const auto index = y / rowHeight();
	return (index < int(_rows.size())) ? index : -1;
}

MenuEntry &LayoutList::entry(const Row &row) const {
	return At(_state->layout, row.path);
}

void LayoutList::refresh() {
	const auto scrollTop = _scroll ? _scroll->scrollTop() : 0;
	finishRename(false);
	if (_dragging) {
		finishDrag();
	}
	_rows.clear();
	auto prefix = Path();
	const auto flatten = [&](const auto &self, const MenuLayout &list)
	-> void {
		for (auto i = 0; i != int(list.size()); ++i) {
			prefix.push_back(i);
			_rows.push_back({
				.path = prefix,
				.type = list[i].type,
				.depth = int(prefix.size()) - 1,
			});
			if (list[i].type == Type::Submenu) {
				self(self, list[i].entries);
			}
			prefix.pop_back();
		}
	};
	flatten(flatten, _state->layout);
	resize(width(), std::max(int(_rows.size()), 1) * rowHeight());
	if (_scroll && _scroll->scrollTop() != scrollTop) {
		_scroll->scrollToY(scrollTop);
	}
	update();
}

void LayoutList::add(MenuEntry entry) {
	const auto inserted = Insert(
		_state->layout,
		{},
		int(_state->layout.size()),
		std::move(entry));
	changed();
	showPath(inserted);
}

void LayoutList::showPath(const Path &path) {
	const auto i = ranges::find(_rows, path, &Row::path);
	if (!_scroll || i == end(_rows)) {
		return;
	}
	const auto index = int(i - begin(_rows));
	_scroll->scrollToY(index * rowHeight(), (index + 1) * rowHeight());
}

void LayoutList::changed() {
	refresh();
	_state->changes.fire({});
}

void LayoutList::paintRow(
		QPainter &p,
		const Row &row,
		int top,
		const QString &accent) const {
	const auto &st = st::popupMenuWithIcons.menu;
	const auto height = rowHeight();
	const auto &data = entry(row);
	const auto left = rowLeft(row);
	const auto skip = st::boxRowPadding.right() / 2;
	const auto opacity = p.opacity();
	st::stickersReorderIcon.paint(
		p,
		(handleWidth() - st::stickersReorderIcon.width()) / 2,
		top + (height - st::stickersReorderIcon.height()) / 2,
		width());
	if (row.type == Type::Separator) {
		const auto band = SeparatorThick(_state->kind, _state->layout, row.path)
			? st::expandedMenuSeparator.width
			: st::lineWidth;
		p.fillRect(
			left,
			top + (height - band) / 2,
			width() - left - skip,
			band,
			st::menuSeparatorFg);
		return;
	}
	const auto item = (row.type == Type::Item)
		? LookupMenuItem(_state->kind, data.key)
		: nullptr;
	const auto on = !item || FeatureOn(*item);
	const auto faded = data.hidden || !on;
	p.setOpacity(opacity * (faded ? 0.5 : 1.));
	if (const auto icon = EntryIcon(_state->kind, data)) {
		icon->paint(
			p,
			left + st.itemIconPosition.x(),
			top + st.itemIconPosition.y(),
			width());
	} else if (!data.icon.isEmpty()
		&& (_state->kind == MenuKind::Side
			|| (_state->kind == MenuKind::Tray && TrayMenuIcons()))) {
		paintCustomIcon(p, data.icon, QRect(
			QPoint(left, top) + st.itemIconPosition,
			MenuIconSize()));
	}
	const auto eye = eyeRect(0);
	const auto textLeft = left + st.itemPadding.left();
	const auto &font = st.itemStyle.font;
	auto textRight = eye.x() - skip;
	const auto hint = !accent.isEmpty()
		? accent
		: !item
		? QString()
		: !FeatureOn(*item)
		? FeatureHint(*item)
		: (row.depth > 0 && TopLevelOnly(*item))
		? Lower(u"Stays in the main menu"_q)
		: QString();
	p.setFont(font);
	if (!hint.isEmpty()) {
		const auto &small = st::defaultTextStyle.font;
		const auto title = EntryTitle(_state->kind, data);
		const auto dots = data.fresh ? st::boxRowPadding.left() : 0;
		const auto available = std::max(
			(textRight - textLeft) / 2,
			textRight - textLeft - font->width(title) - dots - skip);
		const auto shown = small->elided(hint, available);
		const auto hintWidth = small->width(shown);
		p.setFont(small);
		p.setPen(accent.isEmpty()
			? st::windowSubTextFg
			: st::windowActiveTextFg);
		p.drawText(
			textRight - hintWidth,
			top + (height - small->height) / 2 + small->ascent,
			shown);
		textRight -= hintWidth + skip;
		p.setFont(font);
	}
	auto title = EntryTitle(_state->kind, data);
	if (row.type == Type::Submenu) {
		title += QString::fromUtf8(" \xe2\x96\xb8");
	}
	const auto badge = (_state->kind == MenuKind::Side && data.badge)
		? *data.badge
		: QString();
	const auto badgeSize = badge.isEmpty()
		? QSize()
		: SideMenuBadgeSize(badge);
	const auto badgeSkip = badge.isEmpty()
		? 0
		: (badgeSize.width() + font->spacew);
	const auto dot = data.fresh ? st::boxRowPadding.left() / 2 : 0;
	const auto shown = font->elided(
		title,
		textRight - textLeft - dot * 2 - badgeSkip);
	p.setPen(on ? st::windowFg : st::windowSubTextFg);
	p.drawText(
		textLeft,
		top + st.itemPadding.top() + font->ascent,
		shown);
	if (!badge.isEmpty()) {
		PaintSideMenuBadge(
			p,
			QPoint(
				textLeft + font->width(shown) + font->spacew + dot * 2,
				top + (height - badgeSize.height()) / 2),
			badge,
			data.badgeColor);
	}
	if (data.fresh) {
		auto hq = PainterHighQualityEnabler(p);
		p.setPen(Qt::NoPen);
		p.setBrush(st::activeButtonBg);
		const auto size = dot;
		p.drawEllipse(
			textLeft + font->width(shown) + dot / 2,
			top + (height - size) / 2,
			size,
			size);
	}
	p.setOpacity(opacity);
	(data.hidden ? st::menuIconStealth : st::menuIconShowInChat).paint(
		p,
		eye.x(),
		top + eye.y(),
		width());
}

void LayoutList::paintCustomIcon(
		QPainter &p,
		const QString &spec,
		QRect rect) const {
	auto i = _customIcons.find(spec);
	if (i == end(_customIcons)) {
		const auto icon = SideMenuIcon(spec);
		i = _customIcons.emplace(
			spec,
			icon ? icon->bind(_repaint) : MenuIcon::PaintFn()).first;
	}
	if (i->second) {
		auto hq = PainterHighQualityEnabler(p);
		i->second(p, rect, st::menuIconColor->c);
	}
}

bool LayoutList::draggedAway(int index) const {
	return _dragging
		&& !_separatorDrag
		&& _pressed >= 0
		&& _pressed < int(_rows.size())
		&& IsPrefix(_rows[_pressed].path, _rows[index].path);
}

void LayoutList::paintFloating(QPainter &p, const Row &row, int top) const {
	const auto height = rowHeight();
	const auto margin = st::lineWidth * 4;
	const auto card = QRect(margin, top, width() - margin * 2, height);
	const auto radius = st::roundRadiusSmall;
	{
		auto hq = PainterHighQualityEnabler(p);
		p.setPen(Qt::NoPen);
		for (auto i = 3; i != 0; --i) {
			p.setOpacity(0.08 * (4 - i));
			p.setBrush(st::shadowFg);
			const auto spread = i * st::lineWidth * 2;
			p.drawRoundedRect(
				card.marginsAdded({ spread, spread, spread, spread * 2 }),
				radius + spread,
				radius + spread);
		}
		p.setOpacity(1.);
		p.setBrush(st::windowBg);
		p.setPen(st::activeButtonBg);
		p.drawRoundedRect(card, radius, radius);
	}
	p.save();
	p.setClipRect(card.marginsRemoved(
		{ st::lineWidth, st::lineWidth, st::lineWidth, st::lineWidth }));
	paintRow(p, row, top);
	p.restore();
}

void LayoutList::paintEvent(QPaintEvent *e) {
	auto p = QPainter(this);
	const auto height = rowHeight();
	const auto clip = e->rect();
	const auto radius = st::roundRadiusSmall;
	const auto inset = st::lineWidth * 2;
	for (auto i = 0; i != int(_rows.size()); ++i) {
		const auto top = i * height;
		if (top + height <= clip.y() || top >= clip.y() + clip.height()) {
			continue;
		}
		const auto rect = QRect(0, top, width(), height).marginsRemoved(
			{ inset, inset, inset, inset });
		if (draggedAway(i)) {
			auto hq = PainterHighQualityEnabler(p);
			p.setPen(Qt::NoPen);
			p.setBrush(st::windowBgOver);
			p.drawRoundedRect(rect, radius, radius);
			continue;
		}
		auto accent = QString();
		const auto renaming = _rename && (_rows[i].path == _renaming);
		if (renaming || (_drop && _drop->highlight == i)) {
			auto hq = PainterHighQualityEnabler(p);
			auto pen = QPen(st::activeButtonBg);
			pen.setWidth(st::lineWidth * 2);
			p.setPen(pen);
			p.setBrush(st::windowBgOver);
			p.drawRoundedRect(rect, radius, radius);
			accent = renaming
				? QString()
				: (_rows[i].type == Type::Submenu)
				? Lower(u"Move into"_q)
				: Lower(u"New submenu"_q);
		} else if (!_dragging && i == _hovered) {
			p.fillRect(0, top, width(), height, st::windowBgOver);
		}
		paintRow(p, _rows[i], top, accent);
	}
	if (_drop && _drop->line >= 0) {
		const auto thickness = st::lineWidth * 2;
		auto hq = PainterHighQualityEnabler(p);
		p.setPen(Qt::NoPen);
		p.setBrush(st::activeButtonBg);
		p.drawRoundedRect(
			QRect(
				_drop->lineLeft,
				_drop->line - thickness / 2,
				width() - _drop->lineLeft - inset,
				thickness),
			thickness / 2.,
			thickness / 2.);
		const auto dot = thickness * 3;
		p.drawEllipse(
			_drop->lineLeft - dot / 2,
			_drop->line - dot / 2,
			dot,
			dot);
	}
	if (_dragging
		&& !_separatorDrag
		&& _pressed >= 0
		&& _pressed < int(_rows.size())) {
		paintFloating(p, _rows[_pressed], _dragPoint.y() - _grabOffset);
	}
}

void LayoutList::mousePressEvent(QMouseEvent *e) {
	if (e->button() != Qt::LeftButton) {
		return;
	}
	const auto index = rowAt(e->pos().y());
	if (index < 0) {
		return;
	}
	const auto &row = _rows[index];
	if (row.type != Type::Separator
		&& eyeRect(index).marginsAdded(
			{ st::lineWidth * 4, 0, st::lineWidth * 4, 0 }
		).contains(e->pos())) {
		toggleHidden(row.path);
		return;
	}
	_pressed = index;
	_pressPoint = e->pos();
}

void LayoutList::mouseMoveEvent(QMouseEvent *e) {
	const auto index = rowAt(e->pos().y());
	if (_hovered != index) {
		_hovered = index;
		update();
	}
	setCursor((_dragging || index >= 0)
		? style::cur_pointer
		: style::cur_default);
	if (_pressed < 0 || _separatorDrag) {
		return;
	}
	if (!_dragging) {
		const auto distance = (e->pos() - _pressPoint).manhattanLength();
		if (distance < QApplication::startDragDistance()) {
			return;
		}
		_dragging = true;
		_grabOffset = std::clamp(
			_pressPoint.y() - _pressed * rowHeight(),
			0,
			rowHeight());
		_autoscroll.callEach(crl::time(15));
	}
	updateDrop(e->pos());
}

void LayoutList::mouseReleaseEvent(QMouseEvent *e) {
	if (_separatorDrag || e->button() != Qt::LeftButton) {
		return;
	}
	if (_dragging) {
		updateDrop(e->pos());
		applyDrop();
	}
	finishDrag();
}

void LayoutList::leaveEventHook(QEvent *e) {
	if (_hovered >= 0 && !_dragging) {
		_hovered = -1;
		update();
	}
}

void LayoutList::contextMenuEvent(QContextMenuEvent *e) {
	const auto index = rowAt(e->pos().y());
	if (index >= 0 && !_dragging) {
		showRowMenu(index, e->globalPos());
	}
}

void LayoutList::startSeparatorDrag() {
	_separatorDrag = true;
	_dragging = true;
	_pressed = -1;
	_autoscroll.callEach(crl::time(15));
}

void LayoutList::moveSeparatorDrag(QPoint global) {
	if (_separatorDrag) {
		updateDrop(mapFromGlobal(global));
	}
}

void LayoutList::finishSeparatorDrag(QPoint global) {
	if (!_separatorDrag) {
		return;
	}
	updateDrop(mapFromGlobal(global));
	applyDrop();
	finishDrag();
}

void LayoutList::finishDrag() {
	_autoscroll.cancel();
	_dragging = false;
	_separatorDrag = false;
	_pressed = -1;
	_drop = std::nullopt;
	update();
}

std::optional<LayoutList::Drop> LayoutList::computeDrop(
		QPoint point) const {
	const auto visible = _scroll
		? QRect(0, _scroll->scrollTop(), width(), _scroll->height())
		: rect();
	if (!visible.marginsAdded({ 0, rowHeight(), 0, rowHeight() }).contains(
			point)) {
		return std::nullopt;
	}
	const auto height = rowHeight();
	const auto dragged = (!_separatorDrag
		&& _pressed >= 0
		&& _pressed < int(_rows.size()))
		? &_rows[_pressed]
		: nullptr;
	const auto draggedType = dragged ? dragged->type : Type::Separator;
	const auto index = std::max(point.y(), 0) / height;
	if (index >= int(_rows.size())) {
		return Drop{
			.index = int(_state->layout.size()),
			.line = int(_rows.size()) * height,
			.lineLeft = handleWidth(),
		};
	}
	const auto &row = _rows[index];
	if (dragged && IsPrefix(dragged->path, row.path)) {
		return std::nullopt;
	}
	const auto fraction = (point.y() - index * height) / float64(height);
	const auto middle = (fraction >= 0.25 && fraction <= 0.75);
	if (middle
		&& !FlatMenuKind(_state->kind)
		&& draggedType != Type::Separator
		&& row.type != Type::Separator) {
		if (row.type == Type::Item) {
			return Drop{ .onto = row.path, .highlight = index };
		} else if (row.type == Type::Submenu) {
			return Drop{
				.parent = row.path,
				.index = int(entry(row).entries.size()),
				.highlight = index,
			};
		}
	}
	if (fraction < 0.5) {
		return Drop{
			.parent = Parent(row.path),
			.index = row.path.back(),
			.line = index * height,
			.lineLeft = rowLeft(row),
		};
	} else if (row.type == Type::Submenu) {
		return Drop{
			.parent = row.path,
			.index = 0,
			.line = (index + 1) * height,
			.lineLeft = rowLeft(row) + indent(),
		};
	}
	return Drop{
		.parent = Parent(row.path),
		.index = row.path.back() + 1,
		.line = (index + 1) * height,
		.lineLeft = rowLeft(row),
	};
}

void LayoutList::updateDrop(QPoint point) {
	_dragPoint = point;
	_drop = computeDrop(point);
	update();
}

void LayoutList::applyDrop() {
	if (!_drop) {
		return;
	}
	const auto drop = *_drop;
	auto &layout = _state->layout;
	if (_separatorDrag) {
		const auto inserted = Insert(
			layout,
			drop.parent,
			drop.index,
			MenuEntry{
				.type = Type::Separator,
				.separator = MenuSeparatorStyle::Thin,
			});
		changed();
		showPath(inserted);
		return;
	} else if (_pressed < 0 || _pressed >= int(_rows.size())) {
		return;
	}
	const auto from = _rows[_pressed].path;
	if (!drop.onto) {
		moveTo(from, drop.parent, drop.index);
		return;
	}
	auto target = *drop.onto;
	if (target == from || IsPrefix(from, target) || !Find(layout, target)) {
		return;
	}
	AdjustAfterRemove(from, target);
	auto moved = Take(layout, from);
	auto &slot = At(layout, target);
	auto submenu = MenuEntry{ .type = Type::Submenu, .title = u"Submenu"_q };
	submenu.entries.push_back(std::move(slot));
	submenu.entries.push_back(std::move(moved));
	slot = std::move(submenu);
	changed();
	startRename(target);
}

void LayoutList::moveTo(const Path &from, Path parent, int index) {
	const auto &layout = _state->layout;
	if (!Find(layout, from)
		|| (!parent.empty() && !IsSubmenu(layout, parent))) {
		return;
	} else if (const auto moved = Move(
			_state->layout,
			from,
			std::move(parent),
			index)) {
		changed();
		showPath(*moved);
	}
}

void LayoutList::toggleHidden(const Path &path) {
	if (!Find(_state->layout, path)) {
		return;
	}
	auto &data = At(_state->layout, path);
	if (const auto item = OffItem(_state->kind, data)) {
		base::options::lookup<bool>(item->gate).set(true);
		data.hidden = false;
		changed();
		return;
	}
	data.hidden = !data.hidden;
	changed();
}

void LayoutList::setSeparatorStyle(
		const Path &path,
		MenuSeparatorStyle style) {
	const auto found = Find(_state->layout, path);
	if (!found || found->type != Type::Separator) {
		return;
	}
	At(_state->layout, path).separator = style;
	changed();
}

void LayoutList::takeOut(const Path &path) {
	if (path.size() < 2 || !Find(_state->layout, path)) {
		return;
	}
	const auto submenu = Parent(path);
	moveTo(path, Parent(submenu), submenu.back() + 1);
}

void LayoutList::remove(const Path &path) {
	auto &layout = _state->layout;
	if (!Find(layout, path)) {
		return;
	}
	auto entry = Take(layout, path);
	if (entry.type == Type::Submenu) {
		auto &list = Container(layout, Parent(path));
		list.insert(
			list.begin() + path.back(),
			std::make_move_iterator(entry.entries.begin()),
			std::make_move_iterator(entry.entries.end()));
	}
	changed();
}

void LayoutList::startRename(const Path &path) {
	finishRename(false);
	if (!IsSubmenu(_state->layout, path)) {
		return;
	}
	const auto i = ranges::find(_rows, path, &Row::path);
	if (i == end(_rows)) {
		return;
	}
	const auto index = int(i - begin(_rows));
	const auto &st = st::popupMenuWithIcons.menu;
	const auto left = rowLeft(*i) + st.itemPadding.left();
	_renaming = path;
	_rename = base::make_unique_q<Ui::InputField>(
		this,
		*_renameSt,
		rpl::single(DefaultTitle()),
		entry(*i).title);
	_rename->resizeToWidth(
		eyeRect(index).x() - st::boxRowPadding.right() / 2 - left);
	_rename->moveToLeft(left, index * rowHeight() + st::lineWidth * 4);
	update();
	base::install_event_filter(_rename.get(), [=](not_null<QEvent*> e) {
		if (e->type() == QEvent::KeyPress
			&& static_cast<QKeyEvent*>(e.get())->key() == Qt::Key_Escape) {
			finishRename(false);
			return base::EventFilterResult::Cancel;
		}
		return base::EventFilterResult::Continue;
	});
	_rename->show();
	_rename->setFocusFast();
	_rename->selectAll();
	_rename->submits() | rpl::on_next([=] {
		finishRename(true);
	}, _rename->lifetime());
	_rename->cancelled() | rpl::on_next([=] {
		finishRename(false);
	}, _rename->lifetime());
	_rename->focusedChanges() | rpl::filter([](bool focused) {
		return !focused;
	}) | rpl::on_next([=] {
		finishRename(true);
	}, _rename->lifetime());
	if (_scroll) {
		_scroll->scrollToY(
			index * rowHeight(),
			(index + 1) * rowHeight());
	}
}

void LayoutList::finishRename(bool save) {
	if (!_rename) {
		return;
	}
	const auto title = _rename->getLastText().trimmed();
	const auto path = base::take(_renaming);
	auto field = base::take(_rename);
	if (field->hasFocus() || field->isAncestorOf(QApplication::focusWidget())) {
		setFocus();
	}
	field->hide();
	crl::on_main(this, [owned = std::move(field)]() mutable {
		owned = nullptr;
	});
	update();
	if (save && IsSubmenu(_state->layout, path)) {
		auto &data = At(_state->layout, path);
		data.title = title.isEmpty() ? u"Submenu"_q : title;
		changed();
	}
}

void LayoutList::showRowMenu(int index, QPoint global) {
	const auto row = _rows[index];
	const auto &data = entry(row);
	_menu = base::make_unique_q<Ui::PopupMenu>(
		this,
		st::popupMenuWithIcons);
	const auto path = row.path;
	if (row.type != Type::Separator) {
		const auto off = OffItem(_state->kind, data);
		_menu->addAction(
			(off
				? FeatureHint(*off)
				: data.hidden
				? Lower(u"Show"_q)
				: Lower(u"Hide"_q)),
			[=] { toggleHidden(path); },
			((off || data.hidden)
				? &st::menuIconShowInChat
				: &st::menuIconStealth));
	} else if (_state->kind != MenuKind::Tray) {
		const auto thick = SeparatorThick(
			_state->kind,
			_state->layout,
			path);
		const auto check = [](bool checked) {
			return checked ? &st::mediaPlayerMenuCheck : nullptr;
		};
		_menu->addAction(Lower(u"Thin"_q), [=] {
			setSeparatorStyle(path, MenuSeparatorStyle::Thin);
		}, check(!thick));
		_menu->addAction(Lower(u"Thick"_q), [=] {
			setSeparatorStyle(path, MenuSeparatorStyle::Thick);
		}, check(thick));
	}
	auto submenus = std::vector<Path>();
	auto prefix = Path();
	CollectSubmenus(_state->layout, prefix, submenus);
	submenus.erase(ranges::remove_if(submenus, [&](const Path &submenu) {
		return IsPrefix(path, submenu) || (submenu == Parent(path));
	}), submenus.end());
	if (!submenus.empty()) {
		const auto titles = ranges::views::all(
			submenus
		) | ranges::views::transform([&](const Path &submenu) {
			return EntryTitle(
				_state->kind,
				At(_state->layout, submenu));
		}) | ranges::to_vector;
		Ui::Menu::CreateAddActionCallback(_menu.get())({
			.text = Lower(u"Move to submenu"_q),
			.handler = nullptr,
			.icon = &st::menuIconAddToFolder,
			.fillSubmenu = [=](not_null<Ui::PopupMenu*> menu) {
				for (auto i = 0; i != int(submenus.size()); ++i) {
					const auto target = submenus[i];
					menu->addAction(titles[i], [=] {
						const auto entry = Find(_state->layout, target);
						if (entry && entry->type == Type::Submenu) {
							moveTo(path, target, int(entry->entries.size()));
						}
					});
				}
			},
		});
	}
	if (path.size() > 1) {
		_menu->addAction(
			Lower(u"Take out of submenu"_q),
			[=] { takeOut(path); },
			&st::menuIconLeave);
	}
	if (row.type == Type::Submenu) {
		_menu->addAction(
			Lower(u"Rename"_q),
			[=] { startRename(path); },
			&st::menuIconEdit);
	}
	if (row.type != Type::Item) {
		_menu->addAction(
			Lower(u"Remove"_q),
			[=] { remove(path); },
			&st::menuIconDelete);
	} else if (FlatMenuKind(_state->kind)) {
		addSideActions(row);
	}
	if (_menu->empty()) {
		_menu = nullptr;
		return;
	}
	_menu->popup(global);
}

void LayoutList::addSideActions(const Row &row) {
	const auto &data = entry(row);
	const auto key = data.key;
	const auto item = LookupMenuItem(_state->kind, key);
	const auto side = (_state->kind == MenuKind::Side);
	if (!item || !(item->flags & MenuItemFlag::Group)) {
		_menu->addAction(Lower(u"Edit\u2026"_q), [=] {
			editSide(key, side ? SideMenuItemBox : TrayMenuItemBox);
		}, &st::menuIconEdit);
		if (side) {
			_menu->addAction(Lower(u"Badge\u2026"_q), [=] {
				editSide(key, SideMenuBadgeBox);
			}, &st::menuIconTagEdit);
		}
	}
	if (!item) {
		const auto path = row.path;
		_menu->addAction(
			Lower(u"Remove"_q),
			[=] { remove(path); },
			&st::menuIconDelete);
	}
}

void LayoutList::editSide(const QString &key, SideBox box) {
	const auto i = ranges::find(_state->layout, key, &MenuEntry::key);
	if (i == end(_state->layout) || !_state->show) {
		return;
	}
	_state->show->showBox(Box(box, *i, crl::guard(this, [=](
			MenuEntry entry) {
		const auto j = ranges::find(_state->layout, key, &MenuEntry::key);
		if (j != end(_state->layout)) {
			*j = std::move(entry);
			_customIcons.clear();
			changed();
		}
	})));
}

void LayoutList::autoscroll() {
	if (!_scroll || !_dragging) {
		return;
	}
	const auto global = QCursor::pos();
	const auto local = _scroll->mapFromGlobal(global);
	const auto edge = rowHeight();
	auto delta = 0;
	if (local.y() < edge) {
		delta = -std::max((edge - local.y()) / 3, 1);
	} else if (local.y() > _scroll->height() - edge) {
		delta = std::max((local.y() - _scroll->height() + edge) / 3, 1);
	}
	if (delta) {
		_scroll->scrollToY(_scroll->scrollTop() + delta);
		updateDrop(mapFromGlobal(global));
	}
}

class SeparatorChip final : public Ui::RpWidget {
public:
	SeparatorChip(QWidget *parent, not_null<LayoutList*> list);

protected:
	void paintEvent(QPaintEvent *e) override;
	void mousePressEvent(QMouseEvent *e) override;
	void mouseMoveEvent(QMouseEvent *e) override;
	void mouseReleaseEvent(QMouseEvent *e) override;

private:
	const not_null<LayoutList*> _list;
	const QString _text;
	bool _pressed = false;

};

SeparatorChip::SeparatorChip(QWidget *parent, not_null<LayoutList*> list)
: RpWidget(parent)
, _list(list)
, _text(u"+ "_q + Lower(u"Separator"_q)) {
	const auto &font = st::normalFont;
	resize(
		font->width(_text) + font->height * 2,
		font->height * 2);
	setCursor(style::cur_sizeall);
}

void SeparatorChip::paintEvent(QPaintEvent *e) {
	auto p = QPainter(this);
	auto hq = PainterHighQualityEnabler(p);
	const auto radius = height() / 2.;
	p.setPen(Qt::NoPen);
	p.setBrush(_pressed ? st::windowBgActive : st::windowBgOver);
	p.drawRoundedRect(rect(), radius, radius);
	p.setFont(st::normalFont);
	p.setPen(st::windowActiveTextFg);
	p.drawText(rect(), _text, style::al_center);
}

void SeparatorChip::mousePressEvent(QMouseEvent *e) {
	if (e->button() != Qt::LeftButton) {
		return;
	}
	_pressed = true;
	_list->startSeparatorDrag();
	update();
}

void SeparatorChip::mouseMoveEvent(QMouseEvent *e) {
	if (_pressed) {
		_list->moveSeparatorDrag(e->globalPos());
	}
}

void SeparatorChip::mouseReleaseEvent(QMouseEvent *e) {
	if (!_pressed) {
		return;
	}
	_pressed = false;
	_list->finishSeparatorDrag(e->globalPos());
	update();
}

class Pill final : public Ui::AbstractButton {
public:
	Pill(
		QWidget *parent,
		const QString &text,
		const style::icon *icon,
		int height);

protected:
	void paintEvent(QPaintEvent *e) override;
	void onStateChanged(State was, StateChangeSource source) override;

private:
	const QString _text;
	const style::icon *_icon = nullptr;

};

Pill::Pill(
	QWidget *parent,
	const QString &text,
	const style::icon *icon,
	int height)
: AbstractButton(parent)
, _text(text)
, _icon(icon) {
	const auto &font = st::normalFont;
	resize(
		_text.isEmpty() ? height : (font->width(_text) + height),
		height);
	setCursor(style::cur_pointer);
}

void Pill::onStateChanged(State was, StateChangeSource source) {
	update();
}

void Pill::paintEvent(QPaintEvent *e) {
	auto p = QPainter(this);
	auto hq = PainterHighQualityEnabler(p);
	const auto radius = height() / 2.;
	p.setPen(Qt::NoPen);
	p.setBrush((isDown() || isOver())
		? st::windowBgActive
		: st::windowBgOver);
	p.drawRoundedRect(rect(), radius, radius);
	if (_icon) {
		_icon->paintInCenter(p, rect());
	}
	if (!_text.isEmpty()) {
		p.setFont(st::normalFont);
		p.setPen(st::windowActiveTextFg);
		p.drawText(rect(), _text, style::al_center);
	}
}

class Chips final : public Ui::RpWidget {
public:
	Chips(QWidget *parent, std::vector<QString> labels, int selected);

	[[nodiscard]] rpl::producer<int> selectedValue() const;

protected:
	int resizeGetHeight(int newWidth) override;
	void paintEvent(QPaintEvent *e) override;
	void mousePressEvent(QMouseEvent *e) override;
	void mouseMoveEvent(QMouseEvent *e) override;

private:
	[[nodiscard]] int chipAt(QPoint point) const;

	std::vector<QString> _labels;
	std::vector<QRect> _rects;
	rpl::variable<int> _selected;

};

Chips::Chips(QWidget *parent, std::vector<QString> labels, int selected)
: RpWidget(parent)
, _labels(std::move(labels))
, _selected(selected) {
	setMouseTracking(true);
}

rpl::producer<int> Chips::selectedValue() const {
	return _selected.value();
}

int Chips::resizeGetHeight(int newWidth) {
	const auto &font = st::normalFont;
	const auto height = font->height * 2;
	const auto padding = font->height;
	const auto skip = font->height / 2;
	_rects.clear();
	auto x = 0;
	auto y = 0;
	for (const auto &label : _labels) {
		const auto width = font->width(label) + padding * 2;
		if (x > 0 && x + width > newWidth) {
			x = 0;
			y += height + skip;
		}
		_rects.emplace_back(x, y, width, height);
		x += width + skip;
	}
	return _rects.empty() ? 0 : (y + height);
}

void Chips::paintEvent(QPaintEvent *e) {
	auto p = QPainter(this);
	auto hq = PainterHighQualityEnabler(p);
	p.setFont(st::normalFont);
	const auto selected = _selected.current();
	for (auto i = 0; i != int(_rects.size()); ++i) {
		const auto &rect = _rects[i];
		const auto radius = rect.height() / 2.;
		p.setPen(Qt::NoPen);
		p.setBrush((i == selected) ? st::activeButtonBg : st::windowBgOver);
		p.drawRoundedRect(rect, radius, radius);
		p.setPen((i == selected) ? st::activeButtonFg : st::windowFg);
		p.drawText(rect, _labels[i], style::al_center);
	}
}

int Chips::chipAt(QPoint point) const {
	for (auto i = 0; i != int(_rects.size()); ++i) {
		if (_rects[i].contains(point)) {
			return i;
		}
	}
	return -1;
}

void Chips::mousePressEvent(QMouseEvent *e) {
	if (const auto index = chipAt(e->pos()); index >= 0) {
		_selected = index;
		update();
	}
}

void Chips::mouseMoveEvent(QMouseEvent *e) {
	setCursor((chipAt(e->pos()) >= 0)
		? style::cur_pointer
		: style::cur_default);
}

class MenuFrame final : public Ui::RpWidget {
public:
	MenuFrame(QWidget *parent, const style::PopupMenu &st);

	[[nodiscard]] not_null<Ui::Menu::Menu*> menu() const;
	[[nodiscard]] QRect frame() const;
	void moveFrameTo(int x, int y);
	void sync();

protected:
	void paintEvent(QPaintEvent *e) override;
	void mousePressEvent(QMouseEvent *e) override;

private:
	const style::PopupMenu &_st;
	const Ui::BoxShadow _shadow;
	const not_null<Ui::Menu::Menu*> _menu;

};

MenuFrame::MenuFrame(QWidget *parent, const style::PopupMenu &st)
: RpWidget(parent)
, _st(st)
, _shadow(st.shadow)
, _menu(Ui::CreateChild<Ui::Menu::Menu>(this, st.menu)) {
	const auto outer = _shadow.extend() + _st.scrollPadding;
	_menu->move(outer.left(), outer.top());
	_menu->resizesFromInner() | rpl::on_next([=] {
		sync();
	}, lifetime());
	sync();
}

void MenuFrame::sync() {
	const auto outer = _shadow.extend() + _st.scrollPadding;
	resize(
		_menu->width() + outer.left() + outer.right(),
		_menu->height() + outer.top() + outer.bottom());
}

not_null<Ui::Menu::Menu*> MenuFrame::menu() const {
	return _menu;
}

QRect MenuFrame::frame() const {
	return geometry().marginsRemoved(_shadow.extend());
}

void MenuFrame::moveFrameTo(int x, int y) {
	const auto extend = _shadow.extend();
	move(x - extend.left(), y - extend.top());
}

void MenuFrame::paintEvent(QPaintEvent *e) {
	auto p = QPainter(this);
	auto hq = PainterHighQualityEnabler(p);
	const auto inner = rect().marginsRemoved(_shadow.extend());
	_shadow.paint(p, inner, _st.radius);
	p.setPen(Qt::NoPen);
	p.setBrush(_st.menu.itemBg);
	p.drawRoundedRect(inner, _st.radius, _st.radius);
}

void MenuFrame::mousePressEvent(QMouseEvent *e) {
	e->accept();
}

class PreviewPane : public Ui::RpWidget {
public:
	using RpWidget::RpWidget;

	virtual void setScroll(not_null<Ui::ScrollArea*> scroll) = 0;
	virtual void refresh() = 0;
	virtual bool closeSubmenus() = 0;
	virtual void setPaneWidth(int width) = 0;

};

class Preview final : public PreviewPane {
public:
	Preview(QWidget *parent, not_null<State*> state);

	void setScroll(not_null<Ui::ScrollArea*> scroll) override;

	void refresh() override;
	bool closeSubmenus() override;
	void setPaneWidth(int width) override;
	struct Widths {
		int single = 0;
		int full = 0;
	};
	[[nodiscard]] static Widths NaturalWidths(not_null<State*> state);

protected:
	int resizeGetHeight(int newWidth) override;
	void paintEvent(QPaintEvent *e) override;
	void mousePressEvent(QMouseEvent *e) override;

private:
	struct Shown {
		const MenuEntry *entry = nullptr;
		Path path;
	};
	struct Level {
		base::unique_qptr<MenuFrame> frame;
		Ui::Menu::Menu *menu = nullptr;
		base::flat_map<Ui::Menu::ItemBase*, Path> paths;
		Path path;
		int top = 0;
	};

	[[nodiscard]] std::vector<Shown> visible(
		const MenuLayout &list,
		const Path &prefix,
		bool top) const;
	void lifted(
		const MenuLayout &list,
		const Path &prefix,
		std::vector<Shown> &result) const;
	[[nodiscard]] bool enabled(const MenuEntry &entry) const;
	void fill(
		not_null<Ui::Menu::Menu*> menu,
		const MenuLayout &list,
		const Path &prefix,
		base::flat_map<Ui::Menu::ItemBase*, Path> &paths,
		bool top);
	[[nodiscard]] Ui::Menu::Menu *levelMenu(int level) const;
	[[nodiscard]] const base::flat_map<Ui::Menu::ItemBase*, Path> *levelPaths(
		int level) const;
	void setupMenu(not_null<Ui::Menu::Menu*> menu, int level);
	void clicked(int level, Ui::Menu::ItemBase *action);
	void open(int level, const Path &path);
	void closeFrom(int level);
	[[nodiscard]] QRect stripRect() const;
	[[nodiscard]] int outerLeft() const;
	void place();

	const not_null<State*> _state;
	const style::PopupMenu &_popup;
	const style::Menu &_st;
	const Ui::BoxShadow _shadow;
	int _paneWidth = 0;
	Ui::ScrollArea *_scroll = nullptr;
	const not_null<MenuFrame*> _mainFrame;
	const not_null<Ui::Menu::Menu*> _main;
	base::flat_map<Ui::Menu::ItemBase*, Path> _mainPaths;
	std::vector<Level> _levels;
	bool _pending = false;
	bool _restoring = false;
	bool _strip = false;

};

Preview::Preview(QWidget *parent, not_null<State*> state)
: PreviewPane(parent)
, _state(state)
, _popup(PreviewStyle(state->kind))
, _st(_popup.menu)
, _shadow(_popup.shadow)
, _mainFrame(Ui::CreateChild<MenuFrame>(this, _popup))
, _main(_mainFrame->menu()) {
	setupMenu(_main, -1);
	_main->resizesFromInner() | rpl::on_next([=] {
		place();
	}, lifetime());
	refresh();
}

Preview::Widths Preview::NaturalWidths(not_null<State*> state) {
	const auto &popup = PreviewStyle(state->kind);
	const auto menu = base::make_unique_q<Ui::Menu::Menu>(
		nullptr,
		popup.menu);
	for (const auto &item : LookupMenu(state->kind).items) {
		if (!Listed(item)) {
			continue;
		}
		const auto icon = MenuItemIcon(item);
		const auto action = menu->addAction(
			MenuItemLabel(item),
			[] {},
			icon,
			icon);
		if (item.flags & MenuItemFlag::Submenu) {
			action->setHasSubmenu(true);
		}
	}
	auto submenus = std::vector<Path>();
	auto prefix = Path();
	CollectSubmenus(state->layout, prefix, submenus);
	auto titles = std::vector<QString>{ DefaultTitle() };
	for (const auto &path : submenus) {
		titles.push_back(EntryTitle(state->kind, At(state->layout, path)));
	}
	for (const auto &title : titles) {
		const auto action = menu->addAction(title, [] {});
		action->setHasSubmenu(true);
	}
	const auto column = menu->width()
		+ popup.scrollPadding.left()
		+ popup.scrollPadding.right();
	const auto extend = Ui::BoxShadow::ExtendFor(popup.shadow);
	const auto skip = st::boxRowPadding.left() / 2;
	const auto margins = std::max(extend.left(), skip)
		+ std::max(extend.right(), skip);
	return {
		.single = margins + column,
		.full = margins + column + skip + column,
	};
}

void Preview::setScroll(not_null<Ui::ScrollArea*> scroll) {
	_scroll = scroll;
	scroll->sizeValue() | rpl::skip(1) | rpl::on_next([=] {
		place();
	}, lifetime());
}

void Preview::setPaneWidth(int width) {
	_paneWidth = width;
	place();
}

int Preview::outerLeft() const {
	return std::max(
		_shadow.extend().left(),
		st::boxRowPadding.left() / 2);
}

QRect Preview::stripRect() const {
	if (!_strip) {
		return QRect();
	}
	const auto padding = _popup.scrollPadding;
	return QRect(
		outerLeft(),
		_shadow.extend().top(),
		std::max(
			_main->width() + padding.left() + padding.right(),
			st::normalFont->height * 8),
		st::normalFont->height * 2 + padding.top() + padding.bottom());
}

bool Preview::enabled(const MenuEntry &entry) const {
	if (entry.type != Type::Item) {
		return true;
	}
	const auto item = LookupMenuItem(_state->kind, entry.key);
	return item && FeatureOn(*item) && Applies(*item, _state->context);
}

void Preview::lifted(
		const MenuLayout &list,
		const Path &prefix,
		std::vector<Shown> &result) const {
	for (auto i = 0; i != int(list.size()); ++i) {
		const auto &entry = list[i];
		auto path = prefix;
		path.push_back(i);
		if (entry.hidden) {
			continue;
		} else if (entry.type == Type::Submenu) {
			lifted(entry.entries, path, result);
		} else if (entry.type == Type::Item) {
			const auto item = LookupMenuItem(_state->kind, entry.key);
			if (item
				&& TopLevelOnly(*item)
				&& !(item->flags & MenuItemFlag::Strip)) {
				result.push_back({ &entry, path });
			}
		}
	}
}

std::vector<Preview::Shown> Preview::visible(
		const MenuLayout &list,
		const Path &prefix,
		bool top) const {
	auto result = std::vector<Shown>();
	for (auto i = 0; i != int(list.size()); ++i) {
		const auto &entry = list[i];
		auto path = prefix;
		path.push_back(i);
		if (entry.hidden) {
			continue;
		} else if (entry.type == Type::Separator) {
			if (!result.empty()) {
				result.push_back({ &entry, path });
			}
			continue;
		} else if (entry.type == Type::Submenu) {
			if (top) {
				lifted(entry.entries, path, result);
			}
			if (visible(entry.entries, path, false).empty()) {
				continue;
			}
		} else if (const auto item = LookupMenuItem(_state->kind, entry.key)
			; !item
			|| (item->flags & MenuItemFlag::Strip)
			|| (!top && TopLevelOnly(*item))) {
			continue;
		}
		result.push_back({ &entry, path });
	}
	while (!result.empty() && result.back().entry->type == Type::Separator) {
		result.pop_back();
	}
	return result;
}

void Preview::fill(
		not_null<Ui::Menu::Menu*> menu,
		const MenuLayout &list,
		const Path &prefix,
		base::flat_map<Ui::Menu::ItemBase*, Path> &paths,
		bool top) {
	const auto shown = visible(list, prefix, top);
	auto thickest = (const style::MenuSeparator*)nullptr;
	for (auto i = 0; i != int(shown.size()); ++i) {
		const auto &[entry, path] = shown[i];
		if (entry->type == Type::Separator) {
			auto j = i + 1;
			while (shown[j].entry->type == Type::Separator) {
				++j;
			}
			const auto &next = *shown[j].entry;
			const auto item = (next.type == Type::Item)
				? LookupMenuItem(_state->kind, next.key)
				: nullptr;
			const auto expanded = item
				&& (item->flags & MenuItemFlag::Expanded);
			const auto &resolved = MenuSeparatorFor(
				_st,
				entry->separator,
				expanded,
				top);
			if (!thickest || resolved.width > thickest->width) {
				thickest = &resolved;
			}
			if (j == i + 1) {
				menu->addSeparator(base::take(thickest));
			}
			continue;
		}
		const auto icon = EntryIcon(_state->kind, *entry);
		const auto action = menu->addAction(
			EntryTitle(_state->kind, *entry),
			[] {},
			icon,
			icon);
		if (entry->type == Type::Submenu) {
			action->setHasSubmenu(true);
			paths.emplace(action.get(), path);
		} else {
			const auto item = LookupMenuItem(_state->kind, entry->key);
			action->setEnabled(enabled(*entry));
			if (item && (item->flags & MenuItemFlag::Submenu)) {
				action->setHasSubmenu(true);
			}
		}
	}
}

Ui::Menu::Menu *Preview::levelMenu(int level) const {
	return (level < 0)
		? _main.get()
		: (level < int(_levels.size()))
		? _levels[level].menu
		: nullptr;
}

const base::flat_map<Ui::Menu::ItemBase*, Path> *Preview::levelPaths(int level) const {
	return (level < 0)
		? &_mainPaths
		: (level < int(_levels.size()))
		? &_levels[level].paths
		: nullptr;
}

void Preview::setupMenu(not_null<Ui::Menu::Menu*> menu, int level) {
	menu->setTriggeredCallback([=](const Ui::Menu::CallbackData &data) {
		clicked(level, data.action);
	});
	menu->setMousePressDelegate([=](QPoint) {
		clicked(level, nullptr);
	});
}

void Preview::clicked(int level, Ui::Menu::ItemBase *action) {
	if (_pending) {
		return;
	}
	auto path = std::optional<Path>();
	if (const auto paths = levelPaths(level); paths && action) {
		if (const auto i = paths->find(action); i != paths->end()) {
			path = i->second;
		}
	}
	_pending = true;
	crl::on_main(this, [=] {
		_pending = false;
		if (!path) {
			closeFrom(0);
			return;
		}
		const auto child = level + 1;
		if (child < int(_levels.size()) && _levels[child].path == *path) {
			closeFrom(child);
		} else {
			open(level, *path);
		}
	});
}

void Preview::open(int level, const Path &path) {
	const auto parent = levelMenu(level);
	const auto paths = levelPaths(level);
	if (!parent || !paths || !IsSubmenu(_state->layout, path)) {
		return;
	}
	auto action = (Ui::Menu::ItemBase*)nullptr;
	for (const auto &[key, value] : *paths) {
		if (value == path) {
			action = key;
		}
	}
	if (!action) {
		return;
	}
	const auto &items = parent->items();
	const auto i = ranges::find(
		items,
		action,
		&base::unique_qptr<Ui::Menu::ItemBase>::get);
	if (i == end(items)) {
		return;
	}
	const auto item = action;
	const auto index = int(i - begin(items));
	const auto top = item->mapTo(this, QPoint()).y();
	closeFrom(level + 1);
	parent->setMouseSelectionFrozen(true);
	parent->setChildShownAction(action);
	parent->setSelected(index, true);

	auto frame = base::make_unique_q<MenuFrame>(this, _popup);
	const auto menu = frame->menu();
	auto children = base::flat_map<Ui::Menu::ItemBase*, Path>();
	fill(menu, At(_state->layout, path).entries, path, children, false);
	setupMenu(menu, level + 1);
	frame->show();
	const auto raw = frame.get();
	_levels.push_back({
		.frame = std::move(frame),
		.menu = menu,
		.paths = std::move(children),
		.path = path,
		.top = top,
	});
	place();
	if (_scroll && !_restoring && !raw->isHidden()) {
		const auto rect = raw->frame();
		_scroll->scrollToY(rect.y(), rect.y() + rect.height());
		_scroll->scrollToX(rect.x(), rect.x() + rect.width());
	}
}

void Preview::closeFrom(int level) {
	level = std::max(level, 0);
	if (level > int(_levels.size())) {
		return;
	}
	while (int(_levels.size()) > level) {
		auto last = base::take(_levels.back().frame);
		_levels.pop_back();
		if (last) {
			last->hide();
			crl::on_main(this, [owned = std::move(last)]() mutable {
				owned = nullptr;
			});
		}
	}
	if (const auto parent = levelMenu(level - 1)) {
		parent->setChildShownAction(nullptr);
		parent->setMouseSelectionFrozen(false);
		parent->clearSelection();
	}
	place();
}

bool Preview::closeSubmenus() {
	if (_levels.empty()) {
		return false;
	}
	closeFrom(0);
	return true;
}

void Preview::refresh() {
	const auto scrollTop = _scroll ? _scroll->scrollTop() : 0;
	const auto scrollLeft = _scroll ? _scroll->scrollLeft() : 0;
	_restoring = true;
	auto chain = std::vector<Path>();
	for (const auto &level : _levels) {
		chain.push_back(level.path);
	}
	closeFrom(0);
	_main->clearActions();
	_mainPaths.clear();
	_strip = (_state->kind == MenuKind::Message)
		&& StripShown(_state->layout).value_or(false);
	fill(_main, _state->layout, {}, _mainPaths, true);
	for (auto i = 0; i != int(chain.size()); ++i) {
		const auto was = _levels.size();
		open(i - 1, chain[i]);
		if (_levels.size() == was) {
			break;
		}
	}
	place();
	_restoring = false;
	if (_scroll) {
		_scroll->scrollToY(scrollTop);
		_scroll->scrollToX(scrollLeft);
	}
}

void Preview::place() {
	const auto skip = st::boxRowPadding.left() / 2;
	const auto extend = _shadow.extend();
	const auto left = outerLeft();
	const auto right = std::max(extend.right(), skip);
	const auto strip = stripRect();
	const auto top = strip.isEmpty()
		? extend.top()
		: (strip.y()
			+ strip.height()
			+ std::max(skip, extend.bottom() + extend.top() / 2));
	_mainFrame->sync();
	_mainFrame->moveFrameTo(left, top);
	const auto mainRect = _mainFrame->frame();
	const auto viewport = (_scroll && _scroll->width() > 0)
		? _scroll->width()
		: _paneWidth;
	const auto viewLeft = _scroll ? _scroll->scrollLeft() : 0;
	const auto minX = viewLeft + left;
	auto paneWidth = std::max(
		viewport,
		mainRect.x() + mainRect.width() + right);
	auto bottom = mainRect.y() + mainRect.height();
	auto parentRect = mainRect;
	for (const auto &level : _levels) {
		level.frame->sync();
		level.frame->show();
	}
	for (auto i = 0; i != int(_levels.size()); ++i) {
		const auto frame = _levels[i].frame.get();
		const auto width = frame->frame().width();
		const auto maxX = std::max(minX, viewLeft + viewport - right - width);
		auto x = parentRect.x() + parentRect.width() + skip;
		if (x > maxX && i > 0) {
			const auto previous = _levels[i - 1].frame.get();
			x = previous->frame().x();
			previous->hide();
		}
		x = std::clamp(x, minX, maxX);
		frame->moveFrameTo(x, _levels[i].top - _popup.scrollPadding.top());
		frame->raise();
		parentRect = frame->frame();
	}
	for (const auto &level : _levels) {
		if (!level.frame->isHidden()) {
			const auto rect = level.frame->frame();
			bottom = std::max(bottom, rect.y() + rect.height());
			paneWidth = std::max(paneWidth, rect.x() + rect.width() + right);
		}
	}
	resize(paneWidth, bottom + std::max(extend.bottom(), skip));
	update();
}

int Preview::resizeGetHeight(int newWidth) {
	return height();
}

void Preview::mousePressEvent(QMouseEvent *e) {
	closeSubmenus();
}

void Preview::paintEvent(QPaintEvent *e) {
	if (!_strip) {
		return;
	}
	auto p = QPainter(this);
	auto hq = PainterHighQualityEnabler(p);
	const auto skip = st::boxRowPadding.left() / 2;
	const auto radius = _popup.radius;
	const auto strip = stripRect();
	_shadow.paint(p, strip, radius);
	p.setPen(Qt::NoPen);
	p.setBrush(_st.itemBg);
	p.drawRoundedRect(strip, radius, radius);
	const auto &icon = st::menuIconReactions;
	icon.paint(
		p,
		strip.x() + skip,
		strip.y() + (strip.height() - icon.height()) / 2,
		width());
	p.setFont(st::normalFont);
	p.setPen(st::windowSubTextFg);
	p.drawText(
		strip.marginsRemoved({ skip * 2 + icon.width(), 0, 0, 0 }),
		Lower(u"Reactions"_q),
		style::al_left);
}

class SidePreview final : public PreviewPane {
public:
	SidePreview(QWidget *parent, not_null<State*> state);

	void setScroll(not_null<Ui::ScrollArea*> scroll) override;
	void refresh() override;
	bool closeSubmenus() override;
	void setPaneWidth(int width) override;

	[[nodiscard]] static int NaturalWidth();

protected:
	void paintEvent(QPaintEvent *e) override;

private:
	[[nodiscard]] QRect card() const;
	void place();

	const not_null<State*> _state;
	const Ui::BoxShadow _shadow;
	const not_null<Ui::VerticalLayout*> _rows;
	Ui::ScrollArea *_scroll = nullptr;
	int _paneWidth = 0;

};

SidePreview::SidePreview(QWidget *parent, not_null<State*> state)
: PreviewPane(parent)
, _state(state)
, _shadow(st::defaultPopupMenu.shadow)
, _rows(Ui::CreateChild<Ui::VerticalLayout>(this)) {
	_rows->setAttribute(Qt::WA_TransparentForMouseEvents);
	_rows->heightValue() | rpl::on_next([=] {
		place();
	}, lifetime());
	refresh();
}

int SidePreview::NaturalWidth() {
	const auto extend = Ui::BoxShadow::ExtendFor(st::defaultPopupMenu.shadow);
	const auto skip = st::boxRowPadding.left() / 2;
	return std::max(extend.left(), skip)
		+ st::mainMenuWidth
		+ std::max(extend.right(), skip);
}

void SidePreview::setScroll(not_null<Ui::ScrollArea*> scroll) {
	_scroll = scroll;
}

void SidePreview::refresh() {
	const auto scrollTop = _scroll ? _scroll->scrollTop() : 0;
	_rows->clear();
	FillSideMenuPreview(_rows, _state->layout);
	_rows->resizeToWidth(st::mainMenuWidth);
	place();
	if (_scroll) {
		_scroll->scrollToY(scrollTop);
	}
}

bool SidePreview::closeSubmenus() {
	return false;
}

void SidePreview::setPaneWidth(int width) {
	_paneWidth = width;
	place();
}

QRect SidePreview::card() const {
	const auto extend = _shadow.extend();
	return QRect(
		std::max(extend.left(), st::boxRowPadding.left() / 2),
		extend.top(),
		st::mainMenuWidth,
		_rows->height() + st::mainMenuSkip * 2);
}

void SidePreview::place() {
	const auto rect = card();
	const auto skip = st::boxRowPadding.left() / 2;
	const auto extend = _shadow.extend();
	_rows->moveToLeft(rect.x(), rect.y() + st::mainMenuSkip);
	resize(
		std::max(
			_paneWidth,
			rect.x() + rect.width() + std::max(extend.right(), skip)),
		rect.y() + rect.height() + std::max(extend.bottom(), skip));
	update();
}

void SidePreview::paintEvent(QPaintEvent *e) {
	auto p = QPainter(this);
	auto hq = PainterHighQualityEnabler(p);
	const auto rect = card();
	const auto radius = st::defaultPopupMenu.radius;
	_shadow.paint(p, rect, radius);
	p.setPen(Qt::NoPen);
	p.setBrush(st::mainMenuBg);
	p.drawRoundedRect(rect, radius, radius);
}

class TrayPreview final : public PreviewPane {
public:
	TrayPreview(QWidget *parent, not_null<State*> state);

	void setScroll(not_null<Ui::ScrollArea*> scroll) override;
	void refresh() override;
	bool closeSubmenus() override;
	void setPaneWidth(int width) override;

	[[nodiscard]] static int NaturalWidth();

private:
	void place();

	const not_null<State*> _state;
	base::unique_qptr<MenuFrame> _frame;
	Ui::ScrollArea *_scroll = nullptr;
	int _paneWidth = 0;

};

TrayPreview::TrayPreview(QWidget *parent, not_null<State*> state)
: PreviewPane(parent)
, _state(state) {
	refresh();
}

int TrayPreview::NaturalWidth() {
	const auto &st = st::defaultPopupMenu;
	const auto extend = Ui::BoxShadow::ExtendFor(st.shadow);
	const auto skip = st::boxRowPadding.left() / 2;
	return std::max(extend.left(), skip)
		+ st.scrollPadding.left()
		+ st.menu.widthMax
		+ st.scrollPadding.right()
		+ std::max(extend.right(), skip);
}

void TrayPreview::setScroll(not_null<Ui::ScrollArea*> scroll) {
	_scroll = scroll;
}

void TrayPreview::refresh() {
	const auto scrollTop = _scroll ? _scroll->scrollTop() : 0;
	_frame = base::make_unique_q<MenuFrame>(
		this,
		(TrayMenuHasIcons(_state->layout)
			? st::popupMenuWithIcons
			: st::defaultPopupMenu));
	_frame->setAttribute(Qt::WA_TransparentForMouseEvents);
	FillTrayMenuPreview(_frame->menu(), _state->layout);
	_frame->sizeValue() | rpl::on_next([=] {
		place();
	}, _frame->lifetime());
	_frame->show();
	if (_scroll) {
		_scroll->scrollToY(scrollTop);
	}
}

bool TrayPreview::closeSubmenus() {
	return false;
}

void TrayPreview::setPaneWidth(int width) {
	_paneWidth = width;
	place();
}

void TrayPreview::place() {
	if (!_frame) {
		return;
	}
	const auto skip = st::boxRowPadding.left() / 2;
	const auto extend = Ui::BoxShadow::ExtendFor(st::defaultPopupMenu.shadow);
	_frame->moveFrameTo(std::max(extend.left(), skip), extend.top());
	const auto frame = _frame->frame();
	resize(
		std::max(
			_paneWidth,
			frame.x() + frame.width() + std::max(extend.right(), skip)),
		frame.y() + frame.height() + std::max(extend.bottom(), skip));
	update();
}

[[nodiscard]] base::flat_set<QString> TakenKeys(const MenuLayout &layout) {
	auto result = base::flat_set<QString>();
	for (const auto &entry : layout) {
		if (entry.type == Type::Item) {
			result.emplace(entry.key);
		}
	}
	return result;
}

void FillSideMenuAdd(
		not_null<Ui::PopupMenu*> menu,
		not_null<State*> state,
		not_null<LayoutList*> list,
		SideBox itemBox) {
	const auto add = crl::guard(list, [=](QString key) {
		list->add(MenuEntry{ .key = key });
	});
	menu->addAction(Lower(u"Tele option\u2026"_q), [=] {
		state->show->showBox(Box(
			SideMenuOptionBox,
			TakenKeys(state->layout),
			add));
	}, &st::menuIconCustomize);
	const auto taken = TakenKeys(state->layout);
	const auto addChoices = [&](
			const QString &text,
			const style::icon *icon,
			std::vector<SideMenuChoice> choices) {
		choices.erase(ranges::remove_if(choices, [&](const auto &choice) {
			return taken.contains(choice.key);
		}), end(choices));
		if (choices.empty()) {
			return;
		}
		Ui::Menu::CreateAddActionCallback(menu)({
			.text = text,
			.handler = nullptr,
			.icon = icon,
			.fillSubmenu = [=](not_null<Ui::PopupMenu*> submenu) {
				auto separated = false;
				for (const auto &choice : choices) {
					const auto tele = choice.key.startsWith(u"page.tele"_q);
					if (tele && !separated && !submenu->empty()) {
						submenu->addSeparator();
					}
					separated = separated || tele;
					const auto key = choice.key;
					submenu->addAction(
						choice.title,
						[=] { add(key); },
						choice.icon);
				}
			},
		});
	};
	addChoices(
		Lower(u"Settings page"_q),
		&st::menuIconSettings,
		SideMenuPageChoices());
	addChoices(
		Lower(u"Telegram option"_q),
		&st::menuIconManage,
		SideMenuSwitchChoices());
	menu->addAction(Lower(u"Custom button\u2026"_q), [=] {
		state->show->showBox(Box(
			itemBox,
			MenuEntry{ .key = SideMenuLinkKey(state->layout) },
			crl::guard(list, [=](MenuEntry entry) {
				list->add(std::move(entry));
			})));
	}, &st::menuIconLink);
}

[[nodiscard]] int PreselectContext(const MenuInfo &info, int context) {
	return (context >= 0 && context < int(info.contexts.size()))
		? context
		: 0;
}

} // namespace

MenuLayout EditableMenuLayout(MenuKind kind) {
	return WithListed(kind, CurrentMenuLayout(kind));
}

void MenuEditorBox(
		not_null<Ui::GenericBox*> box,
		MenuKind kind,
		int context) {
	const auto &info = LookupMenu(kind);
	const auto side = (kind == MenuKind::Side);
	const auto tray = (kind == MenuKind::Tray);
	const auto flat = FlatMenuKind(kind);
	const auto state = box->lifetime().make_state<State>(State{
		.kind = kind,
		.layout = EditableMenuLayout(kind),
		.context = PreselectContext(info, context),
		.show = box->uiShow(),
	});
	const auto skip = st::boxRowPadding.left();
	const auto widths = side
		? Preview::Widths{
			.single = SidePreview::NaturalWidth(),
			.full = SidePreview::NaturalWidth(),
		}
		: tray
		? Preview::Widths{
			.single = TrayPreview::NaturalWidth(),
			.full = TrayPreview::NaturalWidth(),
		}
		: Preview::NaturalWidths(state);
	const auto natural = st::boxWideWidth + skip + widths.full;
	const auto window = box->window();
	const auto available = (window && window != box.get())
		? std::max(window->width() - skip * 2, st::boxWidth)
		: natural;
	const auto width = std::min(natural, available);
	const auto &font = st::normalFont;
	const auto pill = font->height * 2;
	const auto margin = st::boxRowPadding.left() / 2;
	const auto presetsText = Lower(u"Presets"_q)
		+ QString::fromUtf8(" \xe2\x96\xbe");
	const auto addText = u"+ "_q + Lower(u"Add"_q);
	const auto listMin = margin * 3
		+ (font->width(u"+ "_q + Lower(u"Separator"_q)) + pill)
		+ (font->width(presetsText) + pill)
		+ margin / 2
		+ pill
		+ (flat ? (font->width(addText) + pill + margin / 2) : 0);
	const auto listWidth = std::clamp(
		width - skip - widths.single,
		std::min(listMin, width / 2),
		int(st::boxWideWidth));
	const auto height = st::boxMaxListHeight;
	box->setWidth(width);
	box->setTitle(rpl::single(info.name()));

	const auto content = box->addRow(
		object_ptr<Ui::RpWidget>(box),
		style::margins());
	content->resize(width, height);

	const auto listScroll = Ui::CreateChild<Ui::ScrollArea>(
		content,
		st::boxScroll);
	const auto list = listScroll->setOwnedWidget(
		object_ptr<LayoutList>(listScroll, state));
	list->setScroll(listScroll);

	const auto chip = Ui::CreateChild<SeparatorChip>(content, list);
	const auto toolbar = chip->height();
	const auto presets = Ui::CreateChild<Pill>(
		content,
		Lower(u"Presets"_q) + QString::fromUtf8(" \xe2\x96\xbe"),
		nullptr,
		toolbar);
	const auto more = Ui::CreateChild<Pill>(
		content,
		QString(),
		&st::menuToggleIcon,
		toolbar);
	const auto addPill = flat
		? Ui::CreateChild<Pill>(content, addText, nullptr, toolbar)
		: nullptr;

	auto labels = std::vector<QString>();
	for (const auto &label : info.contexts) {
		labels.push_back(label());
	}
	const auto chips = Ui::CreateChild<Chips>(
		content,
		std::move(labels),
		state->context);
	const auto previewScroll = Ui::CreateChild<Ui::ScrollArea>(
		content,
		st::boxScroll);
	const auto preview = side
		? static_cast<PreviewPane*>(previewScroll->setOwnedWidget(
			object_ptr<SidePreview>(previewScroll, state)))
		: tray
		? static_cast<PreviewPane*>(previewScroll->setOwnedWidget(
			object_ptr<TrayPreview>(previewScroll, state)))
		: static_cast<PreviewPane*>(previewScroll->setOwnedWidget(
			object_ptr<Preview>(previewScroll, state)));
	preview->setScroll(previewScroll);

	const auto left = st::boxRowPadding.left() / 2;
	const auto gap = left / 2;
	chip->moveToLeft(left, 0);
	if (addPill) {
		addPill->moveToLeft(left + chip->width() + gap, 0);
	}
	more->moveToLeft(listWidth - left - more->width(), 0);
	presets->moveToLeft(more->x() - gap - presets->width(), 0);
	const auto listTop = toolbar + st::boxLittleSkip;
	listScroll->setGeometry(0, listTop, listWidth, height - listTop);
	list->resizeToWidth(listWidth);

	const auto previewLeft = listWidth + skip;
	const auto previewWidth = width - previewLeft;
	chips->resizeToWidth(previewWidth);
	chips->moveToLeft(previewLeft, 0);
	chips->heightValue() | rpl::on_next([=](int chipsHeight) {
		const auto top = chipsHeight + st::boxLittleSkip;
		previewScroll->setGeometry(
			previewLeft,
			top,
			previewWidth,
			height - top);
		preview->setPaneWidth(previewWidth);
		preview->refresh();
	}, content->lifetime());

	chips->selectedValue() | rpl::on_next([=](int selected) {
		state->context = selected;
		preview->refresh();
	}, content->lifetime());

	state->changes.events() | rpl::on_next([=] {
		preview->refresh();
	}, content->lifetime());

	const auto apply = [=](MenuLayout layout) {
		state->layout = WithListed(kind, std::move(layout));
		list->refresh();
		preview->refresh();
	};
	const auto presetsMenu = content->lifetime().make_state<
		base::unique_qptr<Ui::PopupMenu>>();
	const auto popupBelow = [=](not_null<QWidget*> anchor) {
		const auto menu = presetsMenu->get();
		const auto extend = Ui::BoxShadow::ExtendFor(menu->st().shadow);
		menu->popup(anchor->mapToGlobal(QPoint(
			-extend.left(),
			anchor->height() - extend.top())));
	};
	presets->setClickedCallback([=] {
		*presetsMenu = base::make_unique_q<Ui::PopupMenu>(
			presets,
			st::defaultPopupMenu);
		const auto add = [&](const QString &text, MenuPreset preset) {
			(*presetsMenu)->addAction(text, [=] {
				apply(MenuPresetLayout(kind, preset));
			});
		};
		add(Lower(u"Default"_q), MenuPreset::Default);
		if (!flat) {
			add(Lower(u"Upstream order"_q), MenuPreset::Upstream);
		}
		add(Lower(u"Minimal"_q), MenuPreset::Minimal);
		if (!flat) {
			add(Lower(u"Power user"_q), MenuPreset::Power);
		}
		popupBelow(presets);
	});
	if (addPill) {
		addPill->setClickedCallback([=] {
			*presetsMenu = base::make_unique_q<Ui::PopupMenu>(
				addPill,
				st::popupMenuWithIcons);
			FillSideMenuAdd(
				presetsMenu->get(),
				state,
				list,
				side ? SideMenuItemBox : TrayMenuItemBox);
			popupBelow(addPill);
		});
	}
	const auto copy = [=] {
		const auto text = MenuLayoutClipboardText(kind, state->layout);
		QGuiApplication::clipboard()->setText(text);
		ShowCopiedToast(
			box,
			Lower(u"Layout copied to clipboard."_q),
			{ text });
	};
	const auto paste = [=] {
		const auto text = QGuiApplication::clipboard()->text();
		if (auto layout = ParseMenuLayoutClipboard(kind, text)) {
			apply(std::move(*layout));
		} else {
			ShowTeleToast(
				box,
				Lower(u"The clipboard has no layout for this menu."_q));
		}
	};
	more->setClickedCallback([=] {
		*presetsMenu = base::make_unique_q<Ui::PopupMenu>(
			more,
			st::popupMenuWithIcons);
		(*presetsMenu)->addAction(
			Lower(u"Copy layout"_q),
			copy,
			&st::menuIconCopy);
		(*presetsMenu)->addAction(
			Lower(u"Paste layout"_q),
			paste,
			&st::menuIconImportTheme);
		popupBelow(more);
	});

	Shortcuts::Requests(
	) | rpl::filter([=] {
		return box->isVisible() && box->window()->isActiveWindow();
	}) | rpl::on_next([=](not_null<Shortcuts::Request*> request) {
		request->check(Shortcuts::Command::Search, 1)
			&& request->handle([] { return true; });
	}, box->lifetime());

	box->setFocusCallback([=] {
		list->setFocus();
	});
	const auto swallowed = [](not_null<QKeyEvent*> key) {
		if (key->matches(QKeySequence::Find)
			|| key->key() == Qt::Key_Search) {
			return true;
		}
		const auto modifiers = key->modifiers()
			& ~(Qt::ShiftModifier | Qt::KeypadModifier);
		const auto text = key->text();
		return !modifiers && !text.isEmpty() && text[0].isPrint();
	};
	base::install_event_filter(box, [=](not_null<QEvent*> e) {
		const auto type = e->type();
		if (type != QEvent::ShortcutOverride && type != QEvent::KeyPress) {
			return base::EventFilterResult::Continue;
		}
		const auto key = static_cast<QKeyEvent*>(e.get());
		if (key->key() == Qt::Key_Escape) {
			if (type == QEvent::KeyPress && preview->closeSubmenus()) {
				return base::EventFilterResult::Cancel;
			}
			return base::EventFilterResult::Continue;
		} else if (!swallowed(key)) {
			return base::EventFilterResult::Continue;
		}
		key->accept();
		return base::EventFilterResult::Cancel;
	});

	box->addButton(tr::lng_settings_save(), [=] {
		SaveMenuLayout(kind, state->layout);
		box->closeBox();
	});
	box->addButton(tr::lng_cancel(), [=] {
		box->closeBox();
	});
	box->addLeftButton(rpl::single(Lower(u"Reset"_q)), [=] {
		apply(MenuPresetLayout(kind, MenuPreset::Default));
	});
}

void ShowMenuEditor(not_null<QWidget*> anchor, MenuKind kind, int context) {
	const auto window = Core::App().findWindow(anchor);
	const auto target = window ? window : Core::App().activeWindow();
	if (target) {
		target->show(Box(MenuEditorBox, kind, context));
	}
}

} // namespace Tele
