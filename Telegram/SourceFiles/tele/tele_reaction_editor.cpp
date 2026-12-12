#include "tele/tele_reaction_editor.h"

#include "base/event_filter.h"
#include "base/unixtime.h"
#include "base/unique_qptr.h"
#include "data/data_document.h"
#include "data/data_message_reactions.h"
#include "data/data_session.h"
#include "data/stickers/data_custom_emoji.h"
#include "history/admin_log/history_admin_log_item.h"
#include "history/history.h"
#include "history/history_item.h"
#include "history/view/history_view_element.h"
#include "history/view/reactions/history_view_reactions_selector.h"
#include "lang/lang_keys.h"
#include "main/main_session.h"
#include "settings/settings_common.h"
#include "tele/tele_lowercase.h"
#include "tele/tele_options.h"
#include "tele/tele_reaction_order.h"
#include "tele/tele_reaction_strip.h"
#include "tele/tele_translations.h"
#include "ui/chat/chat_style.h"
#include "ui/chat/chat_theme.h"
#include "ui/layers/generic_box.h"
#include "ui/painter.h"
#include "ui/vertical_list.h"
#include "ui/widgets/continuous_sliders.h"
#include "ui/widgets/labels.h"
#include "ui/widgets/menu/menu.h"
#include "ui/widgets/popup_menu.h"
#include "ui/widgets/shadow.h"
#include "window/section_widget.h"
#include "window/window_session_controller.h"
#include "styles/style_chat.h"
#include "styles/style_chat_helpers.h"
#include "styles/style_layers.h"
#include "styles/style_menu_icons.h"
#include "styles/style_settings.h"
#include "styles/style_widgets.h"

#include <QtWidgets/QApplication>

namespace Tele {
namespace {

constexpr auto kRemovingOpacity = 0.4;

using Ids = std::vector<Data::ReactionId>;
using Selector = HistoryView::Reactions::Selector;

[[nodiscard]] Data::PossibleItemReactionsRef Ordered(
		not_null<Main::Session*> session,
		const Ids &pinned) {
	return ApplyReactionOrder(
		session,
		Data::LookupPossibleReactions(session),
		pinned);
}

[[nodiscard]] Ids CollectIds(const Data::PossibleItemReactionsRef &list) {
	auto result = Ids();
	result.reserve(list.recent.size());
	for (const auto &reaction : list.recent) {
		result.push_back(reaction->id);
	}
	return result;
}

[[nodiscard]] Ids Trimmed(Ids list) {
	while (!list.empty() && list.back().empty()) {
		list.pop_back();
	}
	return list;
}

void Put(Ids &list, int slot, const Data::ReactionId &id) {
	if (int(list.size()) <= slot) {
		list.resize(slot + 1);
	}
	list[slot] = id;
}

[[nodiscard]] Ids Unpinned(Ids list, const Data::ReactionId &id) {
	for (auto &value : list) {
		if (value == id) {
			value = Data::ReactionId();
		}
	}
	return Trimmed(std::move(list));
}

[[nodiscard]] Ids PinnedAt(
		const Ids &pinned,
		const Data::ReactionId &id,
		int slot) {
	auto result = Unpinned(pinned, id);
	Put(result, slot, id);
	return result;
}

[[nodiscard]] Ids Appended(const Ids &pinned, const Data::ReactionId &id) {
	const auto without = Unpinned(pinned, id);
	return PinnedAt(without, id, int(without.size()));
}

[[nodiscard]] Ids Replaced(
		not_null<Main::Session*> session,
		const Ids &pinned,
		int slot,
		const Data::ReactionId &id) {
	const auto shown = CollectIds(Ordered(session, pinned));
	return PinnedAt(
		(slot < int(shown.size())) ? Unpinned(pinned, shown[slot]) : pinned,
		id,
		slot);
}

[[nodiscard]] Ids Moved(
		not_null<Main::Session*> session,
		const Ids &pinned,
		const Data::ReactionId &id,
		int slot) {
	auto shown = CollectIds(Ordered(session, pinned));
	const auto from = ranges::find(shown, id);
	if (from == end(shown)) {
		return pinned;
	}
	shown.erase(from);
	slot = std::clamp(slot, 0, int(shown.size()));
	shown.insert(begin(shown) + slot, id);
	auto result = Ids();
	for (auto i = 0, count = int(shown.size()); i != count; ++i) {
		const auto &value = shown[i];
		if (value == id || ranges::contains(pinned, value)) {
			Put(result, i, value);
		}
	}
	for (auto i = 0, count = int(pinned.size()); i != count; ++i) {
		const auto &value = pinned[i];
		if (value.empty() || ranges::contains(shown, value)) {
			continue;
		}
		auto free = i;
		while (free < int(result.size()) && !result[free].empty()) {
			++free;
		}
		Put(result, free, value);
	}
	return Trimmed(std::move(result));
}

[[nodiscard]] base::flat_set<Data::ReactionId> Marked(const Ids &pinned) {
	auto result = base::flat_set<Data::ReactionId>();
	for (const auto &id : pinned) {
		if (!id.empty()) {
			result.emplace(id);
		}
	}
	return result;
}

[[nodiscard]] int ValidCount(const QString &value) {
	const auto count = value.toInt();
	return (count >= kReactionStripMinCount
		&& count <= kReactionStripMaxCount)
		? count
		: 0;
}

[[nodiscard]] QString CountText(int count) {
	return count ? QString::number(count) : Lower(u"Auto"_q);
}

[[nodiscard]] AdminLog::OwnedItem GenerateItem(
		not_null<HistoryView::ElementDelegate*> delegate,
		not_null<History*> history) {
	const auto item = history->makeMessage({
		.id = history->nextNonHistoryEntryId(),
		.flags = MessageFlag::FakeHistoryItem,
		.from = history->peer->id,
		.date = base::unixtime::now(),
	}, TextWithEntities{ Lower(u"Pinned reactions keep their place in "
		"every message menu."_q) }, MTP_messageMediaEmpty());
	return AdminLog::OwnedItem(delegate, item);
}

class PreviewDelegate final : public HistoryView::SimpleElementDelegate {
public:
	using SimpleElementDelegate::SimpleElementDelegate;

	HistoryView::Context elementContext() override {
		return HistoryView::Context::ContactPreview;
	}

};

class Editor final : public Ui::RpWidget {
public:
	Editor(
		QWidget *parent,
		not_null<Window::SessionController*> controller);

	[[nodiscard]] static int MinimalWidth();
	void reset();
	void rebuild();

protected:
	int resizeGetHeight(int newWidth) override;
	void paintEvent(QPaintEvent *e) override;
	void mousePressEvent(QMouseEvent *e) override;

private:
	struct Drag {
		Data::ReactionId id;
		Ids start;
		Ids shown;
		QImage image;
		QPoint grab;
		QPoint position;
		bool removing = false;
	};

	void setupMenu();
	void setupArea();
	void setupLayer();
	void collapseLater();
	void setPinned(Ids pinned);
	void showPinned(const Ids &pinned);
	void applyPinned();
	void setAreaHeight(int height);
	void resolveMissing();
	[[nodiscard]] bool idle() const;
	[[nodiscard]] int visibleReactions() const;
	[[nodiscard]] bool isButton(int index) const;
	[[nodiscard]] base::EventFilterResult handleSelectorEvent(
		not_null<QEvent*> e);
	void startDrag();
	void updateDrag(QPoint position);
	void finishDrag(QPoint position);
	void cancelDrag();
	void showContextMenu(int index);
	void paintLayer(QPainter &p);

	const not_null<Window::SessionController*> _controller;
	const not_null<Main::Session*> _session;
	const std::unique_ptr<Ui::ChatStyle> _chatStyle;
	const std::unique_ptr<PreviewDelegate> _delegate;
	const Ui::BoxShadow _shadow;
	AdminLog::OwnedItem _item;
	const not_null<Ui::RpWidget*> _area;
	const not_null<Ui::Menu::Menu*> _menu;
	const not_null<Ui::RpWidget*> _layer;
	base::unique_qptr<Selector> _selector;
	base::unique_qptr<Ui::PopupMenu> _contextMenu;
	Ids _pinned;
	std::optional<Drag> _drag;
	QPoint _pressPosition;
	QRect _body;
	int _menuWidth = 0;
	int _stripTop = 0;
	int _collapsedHeight = 0;
	int _expandedHeight = 0;
	int _shownCount = 0;
	int _messageLeft = 0;
	int _messageTop = 0;
	int _pressIndex = -1;
	int _replaceAt = -1;
	bool _expanded = false;
	rpl::lifetime _resolveLifetime;

};

Editor::Editor(
	QWidget *parent,
	not_null<Window::SessionController*> controller)
: RpWidget(parent)
, _controller(controller)
, _session(&controller->session())
, _chatStyle(std::make_unique<Ui::ChatStyle>(
	_session->colorIndicesValue()))
, _delegate(std::make_unique<PreviewDelegate>(controller, [=] {
	update();
}))
, _shadow(st::popupMenuWithIcons.shadow)
, _item(GenerateItem(
	_delegate.get(),
	_session->data().history(PeerData::kServiceNotificationsId)))
, _area(Ui::CreateChild<Ui::RpWidget>(this))
, _menu(Ui::CreateChild<Ui::Menu::Menu>(
	_area.get(),
	st::popupMenuWithIcons.menu))
, _layer(Ui::CreateChild<Ui::RpWidget>(this))
, _pinned(ParseReactionOrder(ReactionsOrder())) {
	_chatStyle->apply(controller->defaultChatTheme().get());
	_item.get()->initDimensions();

	setupMenu();
	setupArea();
	setupLayer();

	_session->data().viewRepaintRequest(
	) | rpl::on_next([=](Data::RequestViewRepaint data) {
		if (data.view == _item.get()) {
			update();
		}
	}, lifetime());

	const auto reactions = &_session->data().reactions();
	rpl::merge(
		reactions->topUpdates(),
		reactions->recentUpdates(),
		reactions->defaultUpdates()
	) | rpl::on_next([=] {
		if (idle()) {
			rebuild();
		}
	}, lifetime());

	resolveMissing();
	rebuild();
}

int Editor::MinimalWidth() {
	const auto strip = 2 * st::reactStripSkip
		+ (kReactionStripMaxCount + 1) * st::reactStripSize;
	const auto &shadow = st::reactionCornerShadow;
	return 2 * st::msgMargin.left()
		+ shadow.left()
		+ strip
		+ shadow.right();
}

void Editor::setupMenu() {
	const auto add = [&](const QString &text, const style::icon &icon) {
		_menu->addAction(text, [] {}, &icon);
	};
	add(tr::lng_context_reply_msg(tr::now), st::menuIconReply);
	add(tr::lng_context_copy_text(tr::now), st::menuIconCopy);
	add(tr::lng_context_forward_msg(tr::now), st::menuIconForward);
	add(tr::lng_context_select_msg(tr::now), st::menuIconSelect);
	_menuWidth = _menu->width();
}

void Editor::setupArea() {
	_area->paintRequest(
	) | rpl::on_next([=] {
		if (_body.isEmpty()) {
			return;
		}
		const auto &st = st::popupMenuWithIcons;
		auto p = QPainter(_area);
		auto hq = PainterHighQualityEnabler(p);
		_shadow.paint(p, _body, st.radius);
		p.setPen(Qt::NoPen);
		p.setBrush(st.menu.itemBg);
		p.drawRoundedRect(_body, st.radius, st.radius);
	}, _area->lifetime());
}

void Editor::setupLayer() {
	_layer->setAttribute(Qt::WA_TransparentForMouseEvents);
	_layer->hide();
	sizeValue(
	) | rpl::on_next([=](QSize size) {
		_layer->setGeometry(QRect(QPoint(), size));
	}, _layer->lifetime());
	_layer->paintRequest(
	) | rpl::on_next([=] {
		auto p = QPainter(_layer);
		paintLayer(p);
	}, _layer->lifetime());
}

bool Editor::idle() const {
	return !_drag && !_expanded && (_pressIndex < 0);
}

void Editor::rebuild() {
	cancelDrag();
	_expanded = false;
	_replaceAt = -1;
	if (_selector) {
		_selector->beforeDestroy();
		_selector = nullptr;
	}
	const auto reactions = Ordered(_session, _pinned);
	_shownCount = int(reactions.recent.size());
	if (reactions.recent.empty()) {
		_body = QRect();
		_area->hide();
		resizeToWidth(width());
		update();
		return;
	}
	_selector = base::make_unique_q<Selector>(
		_area,
		st::reactPanelEmojiPan,
		_controller->uiShow(),
		reactions,
		TextWithEntities(),
		crl::guard(this, [=](bool) { collapseLater(); }),
		nullptr,
		[=] {
			return _controller->isGifPausedAtLeastFor(
				Window::GifPauseReason::Layer);
		},
		true);
	const auto selector = _selector.get();
	const auto &st = st::popupMenuWithIcons;
	const auto &extend = st::reactStripExtend;
	const auto added = extend.left() + extend.right();
	const auto outer = selector->countWidth(
		_menuWidth + added,
		st.menu.widthMax + added);
	const auto margins = selector->marginsForShadow();
	_stripTop = margins.top()
		+ selector->extendTopForCategoriesAndAbout(outer);
	_menu->setForceWidth(outer - added);
	_body = QRect(
		margins.left() + extend.left(),
		_stripTop + extend.top(),
		outer - added,
		st.scrollPadding.top() + _menu->height() + st.scrollPadding.bottom());
	_menu->move(_body.x(), _body.y() + st.scrollPadding.top());
	_area->resize(outer + margins.left() + margins.right(), _area->height());
	selector->initGeometry(_stripTop);
	selector->strip()->setMarked(Marked(_pinned));
	_collapsedHeight = std::max(
		_body.y() + _body.height() + _shadow.extend().bottom(),
		selector->y() + selector->height());
	_expandedHeight = std::max(
		_collapsedHeight,
		_stripTop + st::emojiPanMinHeight + margins.bottom());
	_area->resize(_area->width(), _collapsedHeight);
	_area->show();
	selector->show();

	selector->willExpand(
	) | rpl::on_next([=] {
		cancelDrag();
		_expanded = true;
		setAreaHeight(_expandedHeight);
	}, selector->lifetime());

	selector->chosen(
	) | rpl::on_next([=](HistoryView::Reactions::ChosenReaction chosen) {
		if (!_expanded || chosen.id.empty()) {
			return;
		}
		setPinned((_replaceAt >= 0)
			? Replaced(_session, _pinned, _replaceAt, chosen.id)
			: Appended(_pinned, chosen.id));
		collapseLater();
	}, selector->lifetime());

	selector->escapes(
	) | rpl::on_next([=] {
		collapseLater();
	}, selector->lifetime());

	base::install_event_filter(selector, [=](not_null<QEvent*> e) {
		return handleSelectorEvent(e);
	});

	resizeToWidth(width());
	_layer->raise();
	update();
}

void Editor::collapseLater() {
	crl::on_main(this, [=] {
		if (_expanded) {
			rebuild();
		}
	});
}

void Editor::reset() {
	if (_pinned.empty()) {
		return;
	}
	cancelDrag();
	setPinned({});
	applyPinned();
}

void Editor::applyPinned() {
	if (!_selector
		|| _expanded
		|| (int(Ordered(_session, _pinned).recent.size()) != _shownCount)) {
		rebuild();
	} else {
		showPinned(_pinned);
	}
}

void Editor::setAreaHeight(int height) {
	if (_area->height() != height) {
		_area->resize(_area->width(), height);
		resizeToWidth(width());
	}
}

void Editor::setPinned(Ids pinned) {
	_pinned = std::move(pinned);
	SetReactionsOrder(SerializeReactionOrder(_pinned));
	resolveMissing();
}

void Editor::showPinned(const Ids &pinned) {
	const auto reactions = Ordered(_session, pinned);
	_selector->applyStripReactions(reactions);
	_selector->strip()->setMarked(Marked(pinned));
	if (!_drag) {
		return;
	}
	const auto ids = CollectIds(reactions);
	const auto i = ranges::find(ids, _drag->id);
	const auto index = int(i - begin(ids));
	_selector->strip()->setHiddenIndex(
		(i != end(ids) && index < visibleReactions()) ? index : -1);
}

void Editor::resolveMissing() {
	_resolveLifetime.destroy();
	const auto owner = &_session->data();
	for (const auto &id : _pinned) {
		const auto custom = id.custom();
		if (!custom || owner->document(custom)->sticker()) {
			continue;
		}
		owner->customEmojiManager().resolve(
			custom
		) | rpl::on_next_error([=](not_null<DocumentData*>) {
			crl::on_main(this, [=] {
				if (idle()) {
					rebuild();
				}
			});
		}, [] {}, _resolveLifetime);
	}
}

int Editor::visibleReactions() const {
	const auto strip = _selector->strip();
	return strip->count() - (strip->hasButton() ? 1 : 0);
}

bool Editor::isButton(int index) const {
	const auto strip = _selector->strip();
	return strip->hasButton() && (index == strip->count() - 1);
}

base::EventFilterResult Editor::handleSelectorEvent(not_null<QEvent*> e) {
	using Result = base::EventFilterResult;
	if (_expanded || !_selector) {
		return Result::Continue;
	}
	const auto type = e->type();
	if (type == QEvent::MouseButtonPress
		|| type == QEvent::MouseButtonDblClick) {
		const auto mouse = static_cast<QMouseEvent*>(e.get());
		const auto index = _selector->lookupSelectedIndex(mouse->pos());
		if (mouse->button() == Qt::LeftButton) {
			_pressIndex = index;
			_pressPosition = mouse->pos();
			return Result::Continue;
		}
		return (index >= 0 && !isButton(index))
			? Result::Cancel
			: Result::Continue;
	} else if (type == QEvent::MouseMove) {
		const auto mouse = static_cast<QMouseEvent*>(e.get());
		if (_drag) {
			updateDrag(mouse->pos());
			return Result::Cancel;
		} else if (_pressIndex >= 0
			&& (mouse->buttons() & Qt::LeftButton)
			&& ((mouse->pos() - _pressPosition).manhattanLength()
				>= QApplication::startDragDistance())) {
			startDrag();
			if (_drag) {
				updateDrag(mouse->pos());
				return Result::Cancel;
			}
		}
		return Result::Continue;
	} else if (type == QEvent::MouseButtonRelease) {
		const auto mouse = static_cast<QMouseEvent*>(e.get());
		const auto index = _selector->lookupSelectedIndex(mouse->pos());
		if (mouse->button() != Qt::LeftButton) {
			return (index >= 0 && !isButton(index))
				? Result::Cancel
				: Result::Continue;
		}
		const auto pressed = std::exchange(_pressIndex, -1);
		if (_drag) {
			finishDrag(mouse->pos());
			return Result::Cancel;
		} else if (pressed < 0 || isButton(pressed)) {
			return Result::Continue;
		} else if (pressed == index) {
			_replaceAt = index;
			_selector->expand();
		}
		return Result::Cancel;
	} else if (type == QEvent::ContextMenu) {
		const auto menu = static_cast<QContextMenuEvent*>(e.get());
		const auto index = _selector->lookupSelectedIndex(menu->pos());
		if (index < 0 || isButton(index)) {
			return Result::Continue;
		}
		showContextMenu(index);
		return Result::Cancel;
	}
	return Result::Continue;
}

void Editor::startDrag() {
	const auto index = std::exchange(_pressIndex, -1);
	const auto strip = _selector->strip();
	if (index < 0 || index >= strip->count() || isButton(index)) {
		return;
	}
	const auto ids = CollectIds(Ordered(_session, _pinned));
	if (index >= int(ids.size())) {
		return;
	}
	auto drag = Drag{
		.id = ids[index],
		.start = _pinned,
		.shown = _pinned,
	};
	const auto slot = _selector->stripSlot(index);
	drag.grab = _pressPosition - slot.center();
	_selector->setSelected(-1);

	const auto ratio = style::DevicePixelRatio();
	drag.image = QImage(
		slot.size() * 2 * ratio,
		QImage::Format_ARGB32_Premultiplied);
	drag.image.setDevicePixelRatio(ratio);
	drag.image.fill(Qt::transparent);
	{
		auto p = QPainter(&drag.image);
		strip->paintOne(
			p,
			index,
			QPoint(slot.width() / 2, slot.height() / 2),
			1.);
	}
	strip->setHiddenIndex(index);
	_drag = std::move(drag);
	_selector->setCursor(style::cur_sizeall);
	_layer->show();
	_layer->raise();
}

void Editor::updateDrag(QPoint position) {
	auto &drag = *_drag;
	drag.position = _selector->mapTo(this, position);
	const auto strip = _selector->strip();
	const auto first = _selector->stripSlot(0);
	const auto size = first.width();
	const auto reactions = visibleReactions();
	const auto band = QRect(
		first.x(),
		first.y(),
		size * strip->count(),
		first.height()
	).marginsAdded({ size, first.height(), size, first.height() });
	const auto center = position - drag.grab;
	const auto inside = band.contains(center);
	const auto offset = (center.x() - first.x()) / float64(size);
	drag.removing = !inside && ranges::contains(drag.start, drag.id);
	auto shown = drag.removing
		? Unpinned(drag.start, drag.id)
		: drag.start;
	if (inside) {
		shown = Moved(
			_session,
			drag.start,
			drag.id,
			std::clamp(
				int(std::floor(offset)),
				0,
				std::max(reactions - 1, 0)));
		const auto same = (shown != drag.start)
			&& (CollectIds(Ordered(_session, shown))
				== CollectIds(Ordered(_session, drag.start)));
		if (same) {
			shown = drag.start;
		}
	}
	if (shown != drag.shown) {
		drag.shown = std::move(shown);
		showPinned(drag.shown);
	}
	_layer->update();
}

void Editor::finishDrag(QPoint position) {
	const auto drag = base::take(_drag);
	_layer->hide();
	_selector->strip()->setHiddenIndex(-1);
	_selector->setCursor(style::cur_default);
	if (drag->shown != _pinned) {
		setPinned(drag->shown);
		if (int(Ordered(_session, _pinned).recent.size()) != _shownCount) {
			rebuild();
			return;
		}
	}
	_selector->setSelected(_selector->lookupSelectedIndex(position));
}

void Editor::cancelDrag() {
	_pressIndex = -1;
	if (base::take(_drag)) {
		_layer->hide();
	}
}

void Editor::showContextMenu(int index) {
	const auto ids = CollectIds(Ordered(_session, _pinned));
	if (index >= int(ids.size()) || !ranges::contains(_pinned, ids[index])) {
		return;
	}
	const auto id = ids[index];
	_contextMenu = base::make_unique_q<Ui::PopupMenu>(
		this,
		st::popupMenuWithIcons);
	_contextMenu->addAction(Lower(u"Unpin"_q), [=] {
		if (_drag || _expanded || !_selector) {
			return;
		}
		setPinned(Unpinned(_pinned, id));
		applyPinned();
	}, &st::menuIconUnpin);
	_contextMenu->popup(QCursor::pos());
}

void Editor::paintLayer(QPainter &p) {
	if (!_drag || !_selector) {
		return;
	}
	const auto &drag = *_drag;
	const auto ratio = drag.image.devicePixelRatio();
	const auto size = QSize(
		int(drag.image.width() / ratio),
		int(drag.image.height() / ratio));
	const auto center = drag.position - drag.grab;
	p.setOpacity(drag.removing ? kRemovingOpacity : 1.);
	p.drawImage(
		QRect(
			center - QPoint(size.width() / 2, size.height() / 2),
			size),
		drag.image);
}

int Editor::resizeGetHeight(int newWidth) {
	if (newWidth < st::msgMinWidth) {
		return height();
	}
	const auto view = _item.get();
	const auto height = view->resizeGetHeight(newWidth);
	const auto skip = st::msgMargin.bottom();
	const auto bubble = view->innerGeometry();
	if (!_selector) {
		_messageLeft = (newWidth - bubble.width()) / 2 - bubble.x();
		_messageTop = skip;
		return _messageTop + height + st::normalFont->height + 2 * skip;
	}
	const auto below = bubble.y() + bubble.height() + st::reactStripSkip;
	_messageTop = std::max(skip, _stripTop - below);
	const auto areaTop = _messageTop + below - _stripTop;
	const auto margins = _selector->marginsForShadow();
	const auto anchor = bubble.x() - margins.left();
	const auto left = std::min(bubble.x(), anchor + margins.left());
	const auto right = std::max(
		bubble.x() + bubble.width(),
		anchor + _area->width() - margins.right());
	const auto centered = (newWidth - (right - left)) / 2 - left;
	const auto lowest = -anchor;
	const auto highest = newWidth - _area->width() - anchor;
	_messageLeft = (highest < lowest)
		? lowest
		: std::clamp(centered, lowest, highest);
	_area->move(anchor + _messageLeft, areaTop);
	return areaTop + _area->height() + skip;
}

void Editor::paintEvent(QPaintEvent *e) {
	const auto clip = e->rect();
	const auto theme = _controller->defaultChatTheme().get();
	Window::SectionWidget::PaintBackground(_controller, theme, this, clip);

	auto p = QPainter(this);
	const auto view = _item.get();
	auto context = theme->preparePaintContext(
		_chatStyle.get(),
		rect(),
		rect(),
		rect(),
		_controller->isGifPausedAtLeastFor(Window::GifPauseReason::Layer));
	context.outbg = view->hasOutLayout();
	p.translate(_messageLeft, _messageTop);
	view->draw(p, context);
	p.translate(-_messageLeft, -_messageTop);

	if (!_selector) {
		p.setFont(st::normalFont);
		p.setPen(st::msgServiceFg);
		p.drawText(
			QRect(
				0,
				_messageTop + view->height(),
				width(),
				height() - _messageTop - view->height()),
			Lower(u"Loading reactions\u2026"_q),
			style::al_center);
	}
}

void Editor::mousePressEvent(QMouseEvent *e) {
	if (_expanded) {
		collapseLater();
	}
}

} // namespace

void ReactionMenuBox(
		not_null<Ui::GenericBox*> box,
		not_null<Window::SessionController*> controller) {
	box->setTitle(rpl::single(Lower(u"Reactions in the menu"_q)));
	box->setWidth(std::max(st::boxWideWidth, Editor::MinimalWidth()));

	const auto editor = box->addRow(
		object_ptr<Editor>(box, controller),
		style::margins());

	box->addRow(
		object_ptr<Ui::FlatLabel>(
			box,
			Lower(u"Click a reaction to change it, drag to reorder."_q),
			st::boxDividerLabel),
		st::boxRowPadding + QMargins(0, st::defaultVerticalListSkip, 0, 0));

	Ui::AddSkip(box->verticalLayout());
	Ui::AddSubsectionTitle(
		box->verticalLayout(),
		rpl::single(Lower(u"Shown in the strip"_q)));

	const auto &labelSt = st::settingsScaleLabel;
	auto slider = Settings::MakeSliderWithLabel(
		box,
		st::settingsScale,
		labelSt,
		st::normalFont->spacew * 2,
		std::max(
			labelSt.style.font->width(CountText(0)),
			labelSt.style.font->width(
				QString::number(kReactionStripMaxCount))),
		true);
	const auto label = slider.label;
	const auto current = box->lifetime().make_state<int>(
		ValidCount(ReactionsStripCount()));
	label->setText(CountText(*current));
	slider.slider->setPseudoDiscrete(
		kReactionStripMaxCount - kReactionStripMinCount + 2,
		[](int index) {
			return index ? (kReactionStripMinCount + index - 1) : 0;
		},
		*current,
		[=](int count) {
			label->setText(CountText(count));
			if (*current == count) {
				return;
			}
			*current = count;
			SetReactionsStripCount(count ? QString::number(count) : QString());
			editor->rebuild();
		});
	box->addRow(std::move(slider.widget));

	box->addLeftButton(rpl::single(Lower(u"Reset"_q)), [=] {
		editor->reset();
	});
	box->addButton(tr::lng_close(), [=] {
		box->closeBox();
	});
}

rpl::producer<QString> ReactionMenuLabelValue() {
	return rpl::combine(
		ReactionsStripCountValue(),
		ReactionsOrderValue()
	) | rpl::map([](const QString &count, const QString &order) {
		const auto shown = CountText(ValidCount(count));
		const auto pinned = PinnedReactionsCount(ParseReactionOrder(order));
		return pinned
			? Lower(Plural(
				u"%1, %2 pinned"_q,
				u"%1, %2 pinned"_q,
				pinned)).arg(shown).arg(pinned)
			: shown;
	});
}

} // namespace Tele
