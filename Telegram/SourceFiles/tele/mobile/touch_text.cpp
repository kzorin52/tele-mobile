#include "tele/mobile/touch_text.h"

#include "base/platform/base_platform_haptic.h"
#include "history/history_item.h"
#include "history/history_message_selection.h"
#include "history/view/history_view_cursor_state.h"
#include "history/view/history_view_element.h"
#include "tele/mobile/mobile_mode.h"
#include "tele/mobile/page_motion.h"
#include "tele/mobile/touch_hold.h"
#include "tele/mobile/mobile_texts.h"
#include "tele/tele_lowercase.h"
#include "ui/effects/ripple_animation.h"
#include "ui/painter.h"
#include "ui/rp_widget.h"
#include "ui/ui_touch_input.h"
#include "ui/ui_utility.h"
#include "ui/widgets/buttons.h"
#include "ui/widgets/popup_menu.h"
#include "ui/widgets/shadow.h"
#include "ui/round_rect.h"
#include "styles/style_chat.h"
#include "styles/style_menu_icons.h"
#include "styles/style_mobile_touch.h"
#include "styles/style_widgets.h"

#include <QtGui/QtEvents>
#include <QtWidgets/QApplication>

namespace Tele::Mobile {
namespace {

using namespace HistoryView;

[[nodiscard]] TextState StateAt(
		not_null<const Element*> view,
		QPoint point) {
	auto request = StateRequest();
	request.flags = Ui::Text::StateRequest::Flag::LookupSymbol;
	auto result = view->textState(point, request);
	SyncFlatSelectionCursor(&result);
	return result;
}

[[nodiscard]] bool OverInfo(const TextState &state) {
	return state.link
		|| state.customTooltip
		|| (state.cursor != CursorState::None
			&& state.cursor != CursorState::Text);
}

[[nodiscard]] int Compare(
		const MessageSelectionEndpoint &a,
		const MessageSelectionEndpoint &b) {
	if (a.isRichPage() && b.isRichPage()) {
		return CompareMessageSelectionPositions(
			a.richPagePosition,
			b.richPagePosition);
	} else if (a.isFlat() && b.isFlat()) {
		return int(a.flat.offset()) - int(b.flat.offset());
	}
	return a.isRichPage() ? 1 : b.isRichPage() ? -1 : 0;
}

[[nodiscard]] std::pair<
	MessageSelectionEndpoint,
	MessageSelectionEndpoint> Ends(const MessageSelection &selection) {
	if (selection.isRichPage()) {
		const auto &rich = selection.richPage;
		return {
			MessageSelectionEndpoint::RichPage(
				rich.selection.from,
				rich.endpoints.from),
			MessageSelectionEndpoint::RichPage(
				rich.selection.to,
				rich.endpoints.to),
		};
	}
	return {
		MessageSelectionEndpoint::Flat({ selection.flat.from, false }),
		MessageSelectionEndpoint::Flat({
			uint16(selection.flat.to - 1),
			true,
		}),
	};
}

template <typename Predicate>
[[nodiscard]] int FirstWhere(int from, int till, Predicate &&predicate) {
	while (from < till) {
		const auto middle = from + (till - from) / 2;
		if (predicate(middle)) {
			till = middle;
		} else {
			from = middle + 1;
		}
	}
	return from;
}

[[nodiscard]] QRect LocateCaret(
		not_null<const Element*> view,
		const MessageSelectionEndpoint &target,
		bool start) {
	const auto g = view->innerGeometry();
	const auto width = std::max(g.width() - 1, 1);
	const auto bottom = g.y() + g.height();
	const auto at = [&](int x, int y) {
		return StateAt(view, QPoint(g.x() + x, y)).selectionCursor;
	};
	const auto rowEnd = [&](int y) {
		const auto left = at(0, y);
		const auto right = at(width - 1, y);
		return (Compare(left, right) > 0) ? left : right;
	};
	const auto y = FirstWhere(g.y(), bottom - 1, [&](int y) {
		const auto compared = Compare(rowEnd(y), target);
		return start ? (compared > 0) : (compared >= 0);
	});
	const auto till = rowEnd(y);
	const auto line = st::messageTextStyle.font->height;
	const auto next = FirstWhere(
		y + 1,
		std::min(y + 2 * line, bottom),
		[&](int y) { return Compare(rowEnd(y), till) > 0; });
	const auto height = (next < y + 2 * line && next < bottom)
		? (next - y)
		: std::min(line, bottom - y);

	const auto middle = std::min(y + height / 2, bottom - 1);
	const auto reversed = Compare(at(0, middle), at(width - 1, middle)) > 0;
	const auto state = [&](int offset) {
		const auto x = reversed ? (width - 1 - offset) : offset;
		return StateAt(view, QPoint(g.x() + x, middle));
	};
	const auto compared = [&](int offset) {
		const auto now = state(offset);
		return Compare(OverInfo(now) ? till : now.selectionCursor, target);
	};
	const auto first = FirstWhere(0, width, [&](int offset) {
		return compared(offset) >= 0;
	});
	const auto second = FirstWhere(first, width, [&](int offset) {
		return compared(offset) > 0;
	});
	const auto offset = (first == 0)
		? FirstWhere(0, second, [&](int offset) {
			return state(offset).cursor == CursorState::Text;
		})
		: (second == width)
		? FirstWhere(first, width, [&](int offset) {
			return state(offset).cursor != CursorState::Text;
		})
		: ((first + second) / 2);
	const auto x = reversed ? (width - offset) : offset;
	return QRect(g.x() + x, y, 1, height);
}

[[nodiscard]] MessageSelection FullTextSelection(
		not_null<const Element*> view) {
	const auto g = view->innerGeometry();
	const auto left = g.x();
	const auto right = g.x() + g.width() - 1;
	const auto bottom = g.y() + g.height() - 1;
	auto from = StateAt(view, QPoint(left, g.y()));
	auto till = StateAt(view, QPoint(right, bottom));
	const auto item = view->textItem()
		? view->textItem()
		: view->data().get();
	if (item->richPage()) {
		const auto step = st::messageTextStyle.font->height / 2;
		auto top = g.y();
		while (!from.selectionCursor.isRichPage() && top < bottom) {
			top += step;
			from = StateAt(view, QPoint(left, top));
		}
		auto low = bottom;
		while (!till.selectionCursor.isRichPage() && low > top) {
			low -= step;
			till = StateAt(view, QPoint(right, low));
		}
	}
	return view->selectionFromStates(from, till, TextSelectType::Letters);
}

[[nodiscard]] TextState AnchorState(
		not_null<const Element*> view,
		const MessageSelectionEndpoint &endpoint) {
	auto result = TextState(view);
	result.cursor = CursorState::Text;
	if (endpoint.isFlat()) {
		SetTextStatePosition(
			&result,
			endpoint.flat.symbol,
			endpoint.flat.afterSymbol);
	} else {
		result.selectionCursor = endpoint;
	}
	return result;
}

} // namespace

void ShowHoldMenu(
		not_null<Ui::RpWidget*> list,
		QPoint global,
		Fn<void(not_null<QContextMenuEvent*>)> show) {
	const auto was = QApplication::activePopupWidget();
	auto e = QContextMenuEvent(
		QContextMenuEvent::Mouse,
		list->mapFromGlobal(global),
		global);
	show(&e);
	ReleaseHold();
	const auto now = QApplication::activePopupWidget();
	if (now && now != was) {
		base::Platform::Haptic();
		DragIntoPopup(now, global);
	}
}

struct TextSelector::Handle {
	base::unique_qptr<Ui::RpWidget> widget;
	Caret caret;
	QPoint local;
};

TextSelector::TextSelector(Args &&args) : _args(std::move(args)) {
	_args.list->sizeValue() | rpl::on_next([=] {
		refresh();
	}, _args.list->lifetime());
}

TextSelector::~TextSelector() = default;

std::unique_ptr<TextSelector> TextSelector::Create(Args &&args) {
	return Enabled()
		? std::make_unique<TextSelector>(std::move(args))
		: nullptr;
}

void TextSelector::addAction(
		not_null<Ui::PopupMenu*> menu,
		not_null<Element*> view,
		Fn<Element*()> resolve,
		QPoint global) {
	if (FullTextSelection(view).empty()) {
		return;
	}
	const auto point = _args.list->mapFromGlobal(global)
		- _args.origin(view);
	menu->addAction(SelectTextText(), crl::guard(_args.list, [=] {
		if (const auto view = resolve()) {
			selectAt(view, point);
		}
	}), &st::menuIconSelect);
}

void TextSelector::selectAt(not_null<Element*> view, QPoint point) {
	const auto step = st::messageTextStyle.font->height / 2;
	for (const auto shift : { 0, step, -step }) {
		const auto state = StateAt(view, point + QPoint(shift, 0));
		if (state.cursor != CursorState::Text) {
			continue;
		}
		const auto word = view->selectionFromStates(
			state,
			state,
			TextSelectType::Words);
		if (!word.empty()
			&& !view->selectedText(word).rich.text.trimmed().isEmpty()) {
			_args.set(view, word);
			return;
		}
	}
	selectAll(view);
}

void TextSelector::selectAll(not_null<Element*> view) {
	const auto selection = FullTextSelection(view);
	if (!selection.empty()) {
		_args.set(view, selection);
	}
}

void TextSelector::refresh() {
	if (_scheduled) {
		return;
	}
	_scheduled = true;
	InvokeQueued(_args.list, [=] {
		_scheduled = false;
		sync();
	});
}

void TextSelector::sync() {
	const auto view = _args.view();
	const auto &selection = _args.selection();
	if (!view || selection.empty()) {
		_bar = nullptr;
		if (!_dragging) {
			_from = nullptr;
			_till = nullptr;
		}
		return;
	}
	create();
	const auto origin = _args.origin(view);
	const auto ends = Ends(selection);
	const auto locate = [&](
			const MessageSelectionEndpoint &endpoint,
			bool start) {
		const auto rect = LocateCaret(view, endpoint, start);
		return Caret{ rect.topLeft() + origin, rect.height() };
	};
	const auto from = locate(ends.first, true);
	const auto till = locate(ends.second, false);
	placeHandle(*_from, true, from);
	placeHandle(*_till, false, till);
	if (_dragging) {
		_bar = nullptr;
	} else {
		placeBar(from, till);
	}
}

void TextSelector::create() {
	if (_from) {
		return;
	}
	_from = std::make_unique<Handle>();
	_till = std::make_unique<Handle>();
	setupHandle(*_from, true);
	setupHandle(*_till, false);
}

void TextSelector::setupHandle(Handle &handle, bool start) {
	handle.widget = base::make_unique_q<Ui::RpWidget>(_args.list);
	const auto raw = handle.widget.get();
	const auto state = &handle;
	raw->setAttribute(Qt::WA_NoMousePropagation);
	Ui::HandleTouchAsMouse(raw);
	RegisterHorizontal(raw, [](DragRequest) {
		return HorizontalUse::Everywhere;
	});
	raw->paintRequest() | rpl::on_next([=] {
		auto p = QPainter(raw);
		auto hq = PainterHighQualityEnabler(p);
		const auto line = st::mobileTextHandleLine;
		const auto ball = st::mobileTextHandleBall;
		const auto x = state->local.x();
		const auto y = state->local.y();
		p.setPen(Qt::NoPen);
		p.setBrush(st::windowBgActive);
		p.drawRect(QRectF(x - line / 2., y, line, state->caret.height));
		p.drawEllipse(QRectF(
			x - ball / 2.,
			start ? (y - ball + line) : (y + state->caret.height - line),
			ball,
			ball));
	}, raw->lifetime());
	raw->events() | rpl::on_next([=](not_null<QEvent*> e) {
		const auto type = e->type();
		if (type != QEvent::MouseButtonPress
			&& type != QEvent::MouseMove
			&& type != QEvent::MouseButtonRelease) {
			return;
		}
		const auto mouse = static_cast<QMouseEvent*>(e.get());
		const auto global = mouse->globalPos();
		if (type == QEvent::MouseButtonPress) {
			press(start, global);
		} else if (type == QEvent::MouseMove) {
			move(global);
		} else {
			crl::on_main(raw, [=] { release(global); });
		}
	}, raw->lifetime());
}

void TextSelector::placeHandle(
		Handle &handle,
		bool start,
		const Caret &caret) {
	const auto size = st::mobileTouchTarget;
	const auto ball = st::mobileTextHandleBall;
	const auto inner = ball;
	const auto outer = size - inner;
	handle.caret = caret;
	handle.local = QPoint(start ? outer : inner, start ? (size / 2) : 0);
	handle.widget->setGeometry(QRect(
		caret.top - handle.local,
		QSize(size, caret.height + size / 2)));
	handle.widget->update();
	handle.widget->show();
	handle.widget->raise();
}

void TextSelector::placeBar(const Caret &from, const Caret &till) {
	struct Entry {
		QString text;
		Fn<void()> callback;
	};
	auto entries = std::vector<Entry>();
	if (_args.canCopy()) {
		entries.push_back({ Tele::Lower(u"Copy"_q), _args.copy });
	}
	entries.push_back({ Tele::Lower(u"Select all"_q), [=] {
		if (const auto view = _args.view()) {
			selectAll(view);
		}
	} });
	const auto center = QPoint(from.top.x(), from.top.y() + from.height / 2);
	entries.push_back({ Tele::Lower(u"More"_q), [=] {
		_args.menu(_args.list->mapToGlobal(center));
	} });

	_bar = base::make_unique_q<Ui::RpWidget>(_args.list);
	const auto raw = _bar.get();
	raw->setAttribute(Qt::WA_NoMousePropagation);
	const auto &menu = st::popupMenuWithIcons;
	const auto &font = menu.menu.itemStyle.font;
	const auto shadow = Ui::BoxShadow::ExtendFor(menu.shadow);
	const auto inner = menu.scrollPadding.top();
	auto left = shadow.left() + inner;
	for (auto &entry : entries) {
		const auto button = Ui::CreateChild<Ui::RippleButton>(
			raw,
			menu.menu.ripple);
		const auto text = entry.text;
		const auto width = font->width(text) + 2 * st::mobileTextBarPadding;
		button->setGeometry(
			left,
			shadow.top() + inner,
			width,
			st::phoneMenuItemHeight - 2 * inner);
		button->setAccessibleName(text);
		button->setClickedCallback([=, callback = entry.callback] {
			crl::on_main(_args.list, callback);
		});
		button->paintRequest() | rpl::on_next([=] {
			auto p = QPainter(button);
			button->paintRipple(p, 0, 0);
			p.setFont(st::popupMenuWithIcons.menu.itemStyle.font);
			p.setPen(st::popupMenuWithIcons.menu.itemFg);
			p.drawText(button->rect(), text, style::al_center);
		}, button->lifetime());
		left += width;
	}
	raw->resize(
		left + inner + shadow.right(),
		shadow.top() + st::phoneMenuItemHeight + shadow.bottom());
	const auto box = raw->rect().marginsRemoved(shadow);
	const auto boxShadow = raw->lifetime().make_state<Ui::BoxShadow>(
		menu.shadow);
	const auto round = raw->lifetime().make_state<Ui::RoundRect>(
		menu.radius,
		menu.menu.itemBg);
	raw->paintRequest() | rpl::on_next([=] {
		auto p = QPainter(raw);
		boxShadow->paint(p, box, st::popupMenuWithIcons.radius);
		round->paint(p, box);
	}, raw->lifetime());

	const auto skip = st::mobileTextHandleBall + st::mobileTextBarSkip;
	const auto [top, bottom] = _args.visible();
	const auto height = box.height();
	const auto above = from.top.y() - skip - height;
	const auto below = till.top.y() + till.height + skip;
	const auto y = (above >= top)
		? above
		: (below + height <= bottom)
		? below
		: (top + (bottom - top - height) / 2);
	const auto middle = (from.top.x() + till.top.x()) / 2;
	const auto x = std::clamp(
		middle - box.width() / 2,
		st::mobileTextBarSkip,
		std::max(
			_args.list->width() - box.width() - st::mobileTextBarSkip,
			st::mobileTextBarSkip));
	raw->move(QPoint(x, y) - box.topLeft());
	raw->show();
	raw->raise();
}

void TextSelector::press(bool start, QPoint global) {
	const auto view = _args.view();
	const auto &selection = _args.selection();
	if (!view || selection.empty() || _dragging) {
		return;
	}
	const auto &caret = (start ? _from : _till)->caret;
	const auto ends = Ends(selection);
	const auto center = caret.top + QPoint(0, caret.height / 2);
	_shift = _args.list->mapToGlobal(center) - global;
	_last = global + _shift;
	_dragging = true;
	base::Platform::Haptic();
	_args.start(view, AnchorState(view, start ? ends.second : ends.first));
	refresh();
}

void TextSelector::move(QPoint global) {
	const auto view = _dragging ? _args.view() : nullptr;
	if (!view) {
		return;
	}
	const auto g = view->innerGeometry().translated(_args.origin(view));
	const auto local = _args.list->mapFromGlobal(global + _shift);
	_last = _args.list->mapToGlobal(QPoint(
		std::clamp(local.x(), g.x(), g.x() + g.width() - 1),
		std::clamp(local.y(), g.y(), g.y() + g.height() - 1)));
	_args.update(_last);
}

void TextSelector::release(QPoint global) {
	if (!_dragging) {
		return;
	}
	move(global);
	_dragging = false;
	const auto weak = base::make_weak(_args.list.get());
	_args.finish(_last);
	if (weak) {
		Ui::SendTouchLeave(_args.list);
		refresh();
	}
}

} // namespace Tele::Mobile
