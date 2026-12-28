#include "tele/mobile/mobile_window.h"

#include "base/event_filter.h"
#include "base/qt_signal_producer.h"
#include "dialogs/dialogs_widget.h"
#include "info/info_section_widget.h"
#include "mainwidget.h"
#include "mainwindow.h"
#include "tele/mobile/mobile_mode.h"
#include "tele/mobile/page_motion.h"
#include "ui/chat/chat_theme.h"
#include "ui/effects/animations.h"
#include "ui/chat/chat_style.h"
#include "ui/layers/layer_widget.h"
#include "ui/ui_phone_mode.h"
#include "ui/ui_utility.h"
#include "ui/widgets/elastic_scroll.h"
#include "ui/widgets/scroll_area.h"
#include "window/section_widget.h"
#include "window/window_main_menu.h"
#include "window/window_session_controller.h"

#ifdef DESKTOP_APP_MOBILE
#include "ui/platform/ui_platform_window_insets.h"
#endif // DESKTOP_APP_MOBILE

#include "styles/style_chat.h"
#include "styles/style_dialogs.h"
#include "styles/style_info.h"
#include "styles/style_intro.h"
#include "styles/style_profile.h"
#include "styles/style_widgets.h"
#include "styles/style_window.h"

#include <QtCore/QCoreApplication>
#include <QtGui/QGuiApplication>
#include <QtGui/QInputMethodQueryEvent>
#include <QtWidgets/QApplication>

namespace Tele::Mobile {
namespace {

constexpr auto kKeyboardDuration = crl::time(250);
constexpr auto kKeyboardJump = 40;

#ifndef DESKTOP_APP_MOBILE
constexpr auto kFakeKeyboardHeight = 336;
constexpr auto kFakeKeyboardHeightWide = 209;
#endif // DESKTOP_APP_MOBILE

QMargins Safe;
bool IntroCoverShown = false;

[[nodiscard]] rpl::producer<QMargins> SafeAreaValue(
		not_null<MainWindow*> window) {
#ifdef DESKTOP_APP_MOBILE
	return Ui::Platform::SafeAreaInsetsValue(window);
#else // DESKTOP_APP_MOBILE
	return window->bodyWidget()->sizeValue(
	) | rpl::map([](QSize size) {
		const auto scaled = [](int left, int top, int right, int bottom) {
			return QMargins(
				style::ConvertScale(left),
				style::ConvertScale(top),
				style::ConvertScale(right),
				style::ConvertScale(bottom));
		};
		return (size.width() > size.height())
			? scaled(62, 0, 62, 21)
			: scaled(0, 59, 0, 34);
	}) | rpl::distinct_until_changed();
#endif // DESKTOP_APP_MOBILE
}

[[nodiscard]] rpl::producer<int> KeyboardValue(
		not_null<MainWindow*> window) {
#ifdef DESKTOP_APP_MOBILE
	return Ui::Platform::KeyboardHeightValue();
#else // DESKTOP_APP_MOBILE
	return rpl::single(
		qApp->focusObject()
	) | rpl::then(base::qt_signal_producer(
		qApp,
		&QGuiApplication::focusObjectChanged
	)) | rpl::map([=](QObject *object) {
		auto query = QInputMethodQueryEvent(Qt::ImEnabled);
		if (object) {
			QCoreApplication::sendEvent(object, &query);
		}
		return query.value(Qt::ImEnabled).toBool()
			? style::ConvertScale((window->width() > window->height())
				? kFakeKeyboardHeightWide
				: kFakeKeyboardHeight)
			: 0;
	});
#endif // DESKTOP_APP_MOBILE
}

struct SideBand {
	QPointer<QWidget> list;
	int top = 0;
	int height = 0;
};

SideBand Band;

struct Cover {
	QPointer<QWidget> widget;
	Fn<void(QPainter&, QRect)> paint;
	Fn<QColor()> color;
};

std::vector<Cover> Covers;

[[nodiscard]] rpl::event_stream<> &EdgeChanges() {
	static auto result = rpl::event_stream<>();
	return result;
}

[[nodiscard]] Window::AbstractSectionWidget *ShownSection(
		not_null<MainWidget*> main) {
	for (const auto child : main->children()) {
		const auto section = dynamic_cast<Window::AbstractSectionWidget*>(
			child);
		if (section && !section->isHidden()) {
			return section;
		}
	}
	return nullptr;
}

[[nodiscard]] rpl::variable<QColor> &TopColorNow() {
	static auto result = rpl::variable<QColor>(st::windowBg->c);
	return result;
}

[[nodiscard]] const Cover *ShownCover(
		not_null<MainWidget*> main,
		Window::AbstractSectionWidget *section) {
	const auto i = ranges::find_if(Covers, [&](const Cover &cover) {
		const auto widget = cover.widget.data();
		return section
			&& widget
			&& section->isAncestorOf(widget)
			&& widget->mapTo(main, QPoint()).y() == 0;
	});
	return (i != end(Covers)) ? &*i : nullptr;
}

[[nodiscard]] bool ShowsMessages(
		not_null<MainWidget*> main,
		not_null<Window::AbstractSectionWidget*> section) {
	return (section != main->firstSection())
		&& !dynamic_cast<Dialogs::Widget*>(section.get())
		&& !dynamic_cast<Info::SectionWidget*>(section.get());
}

[[nodiscard]] QWidget *MessagesScroll(not_null<QWidget*> section) {
	auto result = (QWidget*)nullptr;
	for (const auto child : section->children()) {
		if (!dynamic_cast<Ui::ElasticScroll*>(child)
			&& !dynamic_cast<Ui::ScrollArea*>(child)) {
			continue;
		}
		const auto scroll = static_cast<QWidget*>(child);
		if (!result || result->height() < scroll->height()) {
			result = scroll;
		}
	}
	return result;
}

void PaintWallpaper(
		QPainter &p,
		not_null<MainWidget*> main,
		not_null<Window::SessionController*> controller,
		QPoint origin,
		QRect area) {
	const auto insets = Ui::PhoneInsets();
	const auto fill = QSize(
		main->width() + insets.left() + insets.right(),
		main->height());
	const auto shift = origin - QPoint(insets.left(), 0);
	p.save();
	p.setClipRect(area, Qt::IntersectClip);
	p.translate(shift);
	Window::SectionWidget::PaintBackground(
		p,
		controller->currentChatTheme(),
		fill,
		area.translated(-shift));
	p.restore();
}

[[nodiscard]] QPixmap CaptureBody(
		not_null<MainWindow*> window,
		Fn<void(QPainter&)> paint) {
	const auto body = window->bodyWidget();
	const auto ratio = style::DevicePixelRatio();
	auto image = QImage(body->size() * ratio, QImage::Format_RGB32);
	image.setDevicePixelRatio(ratio);
	image.fill(st::windowBg->c);
	{
		auto p = QPainter(&image);
		paint(p);
	}
	image.setDevicePixelRatio(1.);
	return Ui::PixmapFromImage(std::move(image));
}

class Edges final : public Ui::RpWidget {
public:
	Edges(QWidget *parent, not_null<MainWindow*> window);

private:
	void paintEvent(QPaintEvent *e) override;

	[[nodiscard]] QRect mainRect() const;
	void refresh();
	void updateAround();
	void paintTop(QPainter &p, QRect band);
	void paintSides(QPainter &p, QRect inner);

	const not_null<MainWindow*> _window;
	QPointer<QWidget> _scroll;
	std::unique_ptr<QObject> _scrollFilter;
	Ui::ChatTheme *_theme = nullptr;
	rpl::lifetime _themeLifetime;
	bool _refreshScheduled = false;

};

Edges::Edges(QWidget *parent, not_null<MainWindow*> window)
: RpWidget(parent)
, _window(window) {
	setAttribute(Qt::WA_TransparentForMouseEvents);

	window->bodyWidget()->sizeValue(
	) | rpl::on_next([=](QSize size) {
		resize(size);
		lower();
	}, lifetime());

	EdgeChanges().events(
	) | rpl::on_next([=] {
		updateAround();
		if (!std::exchange(_refreshScheduled, true)) {
			crl::on_main(this, [=] {
				_refreshScheduled = false;
				refresh();
				updateAround();
			});
		}
	}, lifetime());

	style::PaletteChanged(
	) | rpl::on_next([=] {
		refresh();
		updateAround();
	}, lifetime());
}

QRect Edges::mainRect() const {
	const auto main = _window->sessionContent();
	return (main && !main->isHidden()) ? main->geometry() : QRect();
}

void Edges::refresh() {
	const auto main = _window->sessionContent();
	const auto section = main ? ShownSection(main) : nullptr;
	const auto cover = main ? ShownCover(main, section) : nullptr;
	TopColorNow() = cover
		? cover->color()
		: (!main && IntroCoverShown)
		? st::introCoverTopBg->c
		: st::windowBg->c;
	const auto wide = section
		&& (Ui::PhoneInsets().left() + Ui::PhoneInsets().right() > 0)
		&& ShowsMessages(main, section);
	const auto scroll = wide ? MessagesScroll(section) : nullptr;
	if (_scroll != scroll) {
		_scroll = scroll;
		_scrollFilter = nullptr;
		if (scroll) {
			_scrollFilter = std::make_unique<QObject>();
			base::install_event_filter(
				_scrollFilter.get(),
				scroll,
				[=](not_null<QEvent*> e) {
					if (e->type() == QEvent::Resize
						|| e->type() == QEvent::Move) {
						updateAround();
					}
					return base::EventFilterResult::Continue;
				});
		}
	}
	const auto theme = scroll
		? _window->sessionController()->currentChatTheme().get()
		: nullptr;
	if (_theme != theme) {
		_theme = theme;
		_themeLifetime.destroy();
		if (theme) {
			theme->repaintBackgroundRequests(
			) | rpl::on_next([=] {
				updateAround();
			}, _themeLifetime);
		}
	}
}

void Edges::updateAround() {
	update(QRegion(rect()) - mainRect());
}

void Edges::paintTop(QPainter &p, QRect band) {
	const auto main = _window->sessionContent();
	const auto section = ShownSection(main);
	if (const auto cover = ShownCover(main, section)) {
		cover->paint(p, band);
		return;
	}
	p.fillRect(band, (section && ShowsMessages(main, section))
		? st::topBarBg
		: dynamic_cast<Info::SectionWidget*>(section)
		? st::infoTopBar.bg
		: st::dialogsBg);
}

void Edges::paintSides(QPainter &p, QRect inner) {
	const auto main = _window->sessionContent();
	const auto section = ShownSection(main);
	const auto fill = [&](int top, int bottom, const style::color &color) {
		p.fillRect(0, top, inner.x(), bottom - top, color);
		const auto right = inner.x() + inner.width();
		p.fillRect(right, top, width() - right, bottom - top, color);
	};
	if (!section || !_scroll) {
		fill(inner.y(), height(), dynamic_cast<Info::SectionWidget*>(section)
			? st::profileBg
			: st::dialogsBg);
		return;
	}
	const auto top = _scroll->mapTo(parentWidget(), QPoint()).y();
	const auto bottom = top + _scroll->height();
	fill(inner.y(), top, st::topBarBg);
	fill(bottom, height(), st::historyComposeAreaBg);
	const auto right = inner.x() + inner.width();
	const auto paint = [&](int left, int till) {
		if (left < till) {
			PaintWallpaper(
				p,
				main,
				_window->sessionController(),
				inner.topLeft(),
				QRect(left, top, till - left, bottom - top));
		}
	};
	paint(0, inner.x());
	paint(right, width());
	const auto list = Band.list.data();
	if (list && Band.height > 0 && _scroll->isAncestorOf(list)) {
		const auto y = list->mapTo(parentWidget(), QPoint(0, Band.top)).y();
		const auto st = _window->sessionController()->chatStyle();
		const auto line = st::lineWidth;
		const auto side = [&](int left, int till) {
			p.fillRect(
				left,
				y,
				till - left,
				Band.height - line,
				st->historyUnreadBarBg());
			p.fillRect(
				left,
				y + Band.height - line,
				till - left,
				line,
				st->historyUnreadBarBorder());
		};
		p.save();
		p.setClipRect(0, top, width(), bottom - top, Qt::IntersectClip);
		side(0, inner.x());
		side(right, width());
		p.restore();
	}
}

void Edges::paintEvent(QPaintEvent *e) {
	auto p = QPainter(this);
	const auto inner = mainRect();
	if (inner.isEmpty()) {
		p.fillRect(e->rect(), st::windowBg);
		if (IntroCoverShown) {
			p.fillRect(
				0,
				0,
				width(),
				Ui::PhoneInsets().top(),
				st::introCoverTopBg);
		}
		return;
	}
	const auto below = inner.y() + inner.height();
	p.fillRect(
		0,
		below,
		width(),
		height() - below,
		st::historyComposeAreaBg);
	paintTop(p, QRect(0, 0, width(), inner.y()));
	if (inner.width() < width()) {
		paintSides(p, inner);
	}
	const auto session = _window->sessionController();
	if (const auto filters = session ? session->filtersWidth() : 0) {
		const auto left = Ui::PhoneInsets().left() + filters;
		p.fillRect(0, 0, left, height(), st::windowFiltersButton.textBg);
	}
}

} // namespace

void SetupWindow(not_null<MainWindow*> window) {
	if (!Enabled()) {
		return;
	}
	struct State {
		int keyboard = 0;
		Ui::Animations::Simple animation;
	};
	const auto state = window->lifetime().make_state<State>();
	const auto apply = [=] {
		const auto keyboard = qRound(state->animation.value(state->keyboard));
		auto insets = Safe;
		insets.setBottom(std::max(Safe.bottom(), keyboard));
		Ui::SetPhoneInsets(insets, std::max(Safe.bottom() - keyboard, 0));
		static_cast<Window::MainWindow*>(window.get())
			->updateControlsGeometry();
	};
	Ui::CreateChild<Edges>(window->bodyWidget(), window)->show();
	RegisterDrag(window->bodyWidget(), [=](DragRequest request) {
		return request.toRight ? std::nullopt : DragMenu(window, false);
	});

	base::qt_signal_producer(
		static_cast<QApplication*>(QCoreApplication::instance()),
		&QApplication::focusChanged
	) | rpl::on_next([=](QWidget *was, QWidget *now) {
		if (!now && window->isActiveWindow() && !window->focusWidget()) {
			window->setFocus();
		}
	}, window->lifetime());

	SafeAreaValue(window) | rpl::on_next([=](QMargins safe) {
		const auto sideways = (safe.left() + safe.right() > 0);
		safe.setTop(sideways ? 0 : (safe.top() * 4 / 5));
		Safe = safe;
		apply();
	}, window->lifetime());

	KeyboardValue(
		window
	) | rpl::distinct_until_changed(
	) | rpl::on_next([=](int height) {
		const auto was = state->animation.value(state->keyboard);
		state->keyboard = height;
		state->animation.stop();
		if (std::abs(height - was) > kKeyboardJump) {
			state->animation.start(
				apply,
				was,
				height,
				kKeyboardDuration,
				anim::easeOutCubic);
		}
		apply();
	}, window->lifetime());
}

QRect ContentRect(not_null<QWidget*> body) {
	if (!Enabled()) {
		return body->rect();
	}
	Ui::SetPhoneViewport(body->size());
	return body->rect().marginsRemoved(Ui::PhoneInsets());
}

QRect SessionRect(not_null<QWidget*> body) {
	return ContentRect(body).marginsAdded({ 0, 0, 0, Ui::PhoneEdge() });
}

QRect WideRect(not_null<QWidget*> body) {
	const auto inner = ContentRect(body);
	return QRect(0, inner.y(), body->width(), inner.height());
}

QRect LockRect(not_null<QWidget*> body) {
	const auto covered = Ui::PhoneInsets().bottom() - Ui::PhoneEdge();
	return body->rect().marginsRemoved({ 0, 0, 0, covered });
}

int SectionHeight(not_null<QWidget*> section, int height) {
	return dynamic_cast<Info::SectionWidget*>(section.get())
		? height
		: (height - Ui::PhoneBarSkip());
}

void PaintBottomEdge(QPainter &p, not_null<MainWidget*> main) {
	const auto skip = Ui::PhoneBarSkip();
	const auto section = skip ? ShownSection(main) : nullptr;
	if (!section || !ShowsMessages(main, section)) {
		return;
	}
	const auto band = QRect(0, main->height() - skip, main->width(), skip);
	const auto scroll = MessagesScroll(section);
	const auto bottom = scroll
		? (scroll->mapTo(main, QPoint()).y() + scroll->height())
		: 0;
	if (bottom == band.y()) {
		PaintWallpaper(p, main, section->controller(), {}, band);
	} else {
		p.fillRect(band, st::historyComposeAreaBg);
	}
}

QPixmap CaptureWindow(not_null<MainWindow*> window) {
	const auto body = window->bodyWidget();
	return CaptureBody(window, [&](QPainter &p) {
		for (const auto child : body->children()) {
			const auto widget = qobject_cast<QWidget*>(child);
			if (widget
				&& !widget->isHidden()
				&& !widget->isWindow()
				&& !dynamic_cast<Ui::LayerStackWidget*>(widget)) {
				Ui::RenderWidget(p, widget, widget->pos());
			}
		}
	});
}

QPixmap CaptureList(
		not_null<MainWindow*> window,
		not_null<QWidget*> list) {
	const auto main = not_null(window->sessionContent());
	const auto body = window->bodyWidget();
	const auto columns = window->sessionController()->filtersWidth();
	Ui::SendPendingMoveResizeEvents(list);
	return CaptureBody(window, [&](QPainter &p) {
		if (columns) {
			for (const auto child : body->children()) {
				const auto widget = qobject_cast<QWidget*>(child);
				if (widget
					&& (widget != main)
					&& !widget->isHidden()
					&& !widget->isWindow()
					&& !dynamic_cast<Ui::LayerStackWidget*>(widget)) {
					Ui::RenderWidget(p, widget, widget->pos());
				}
			}
			const auto left = Ui::PhoneInsets().left() + columns;
			p.fillRect(
				body->rect().marginsRemoved({ left, 0, 0, 0 }),
				st::dialogsBg);
		} else {
			p.fillRect(body->rect(), st::dialogsBg);
		}
		for (const auto child : main->children()) {
			const auto widget = qobject_cast<QWidget*>(child);
			if (widget
				&& !widget->isHidden()
				&& (widget->y() < list->y())
				&& !dynamic_cast<Window::AbstractSectionWidget*>(widget)) {
				Ui::RenderWidget(p, widget, main->pos() + widget->pos());
			}
		}
		Ui::RenderWidget(p, list, main->pos() + list->pos());
	});
}

QPixmap CaptureMenu(not_null<MainWindow*> window) {
	const auto body = window->bodyWidget();
	for (const auto child : body->children()) {
		const auto stack = dynamic_cast<Ui::LayerStackWidget*>(child);
		if (!stack) {
			continue;
		}
		for (const auto layer : stack->children()) {
			const auto menu = dynamic_cast<Window::MainMenu*>(layer);
			if (!menu) {
				continue;
			}
			Ui::SendPendingMoveResizeEvents(menu);
			const auto ratio = style::DevicePixelRatio();
			auto result = QPixmap(QSize(
				menu->x() + menu->width(),
				body->height()) * ratio);
			result.setDevicePixelRatio(ratio);
			result.fill(st::mainMenuBg->c);
			auto p = QPainter(&result);
			Ui::RenderWidget(p, menu, menu->pos());
			return result;
		}
	}
	return QPixmap();
}

void SetSideBand(not_null<QWidget*> list, int top, int height) {
	const auto insets = Ui::PhoneInsets();
	if (!Enabled() || (insets.left() + insets.right() <= 0)) {
		return;
	}
	const auto y = height ? list->mapTo(list->window(), QPoint(0, top)).y() : 0;
	static auto shown = std::pair<int, int>();
	const auto now = std::pair(y, height);
	const auto changed = (Band.list != list) || (shown != now);
	Band = { list.get(), top, height };
	shown = now;
	if (changed) {
		EdgesChanged();
	}
}

void RegisterCover(
		not_null<QWidget*> widget,
		Fn<void(QPainter&, QRect)> paint,
		Fn<QColor()> color) {
	if (!Enabled()) {
		return;
	}
	Covers.erase(ranges::remove_if(Covers, [](const Cover &cover) {
		return !cover.widget;
	}), end(Covers));
	Covers.push_back({ widget.get(), std::move(paint), std::move(color) });
}

void SetIntroCoverShown(bool shown) {
	if (std::exchange(IntroCoverShown, shown) != shown) {
		EdgesChanged();
	}
}

rpl::producer<QColor> TopColorValue() {
	return TopColorNow().value();
}

void EdgesChanged() {
	EdgeChanges().fire({});
}

QMargins SafeInsets() {
	return Safe;
}

} // namespace Tele::Mobile
