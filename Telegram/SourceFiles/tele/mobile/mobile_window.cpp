#include "tele/mobile/mobile_window.h"

#include "base/event_filter.h"
#include "base/qt_signal_producer.h"
#include "base/timer.h"
#include "info/info_section_widget.h"
#include "mainwidget.h"
#include "mainwindow.h"
#include "tele/mobile/mobile_mode.h"
#include "ui/effects/animations.h"
#include "ui/ui_phone_mode.h"
#include "ui/ui_utility.h"
#include "window/window_session_controller.h"

#ifdef Q_OS_IOS
#include "ui/platform/ios/ui_window_insets_ios.h"
#endif // Q_OS_IOS

#include "styles/palette.h"
#include "styles/style_basic.h"
#include "styles/style_widgets.h"
#include "styles/style_window.h"

#include <QtCore/QCoreApplication>
#include <QtGui/QGuiApplication>
#include <QtGui/QInputMethodQueryEvent>
#include <QtWidgets/QApplication>

namespace Tele::Mobile {
namespace {

constexpr auto kKeyboardDuration = crl::time(250);
constexpr auto kColorDuration = crl::time(120);
constexpr auto kSampleDelay = crl::time(80);
constexpr auto kKeyboardJump = 40;

#ifndef Q_OS_IOS
constexpr auto kFakeKeyboardHeight = 336;
constexpr auto kFakeKeyboardHeightWide = 209;
#endif // Q_OS_IOS

QMargins Safe;

[[nodiscard]] rpl::producer<QMargins> SafeAreaValue(
		not_null<MainWindow*> window) {
#ifdef Q_OS_IOS
	return Ui::Platform::SafeAreaInsetsValue(window);
#else // Q_OS_IOS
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
#endif // Q_OS_IOS
}

[[nodiscard]] rpl::producer<int> KeyboardValue(
		not_null<MainWindow*> window) {
#ifdef Q_OS_IOS
	return Ui::Platform::KeyboardHeightValue();
#else // Q_OS_IOS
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
#endif // Q_OS_IOS
}

class Backdrop final : public Ui::RpWidget {
public:
	Backdrop(QWidget *parent, not_null<MainWindow*> window);

private:
	struct Edge {
		QColor from;
		QColor to;
		Ui::Animations::Simple animation;
	};

	void paintEvent(QPaintEvent *e) override;

	void scheduleSample();
	void sample();
	void updateEdges();
	void change(Edge &edge, QColor color);
	[[nodiscard]] QColor current(const Edge &edge) const;

	const not_null<MainWindow*> _window;
	base::Timer _timer;
	Edge _top;
	Edge _bottom;

};

[[nodiscard]] QColor SamplePixel(not_null<QWidget*> widget, QPoint point) {
	const auto image = Ui::GrabWidgetToImage(
		widget,
		QRect(point, QSize(1, 1)));
	const auto result = image.pixelColor(0, 0);
	return (result.alpha() == 255) ? result : QColor();
}

[[nodiscard]] bool InfoShown(not_null<QWidget*> main) {
	return ranges::any_of(main->children(), [](QObject *child) {
		const auto info = dynamic_cast<Info::SectionWidget*>(child);
		return info && !info->isHidden();
	});
}

Backdrop::Backdrop(QWidget *parent, not_null<MainWindow*> window)
: RpWidget(parent)
, _window(window)
, _timer([=] { sample(); }) {
	_top.from = _top.to = st::windowBg->c;
	_bottom.from = _bottom.to = st::windowBg->c;

	setAttribute(Qt::WA_TransparentForMouseEvents);

	window->bodyWidget()->sizeValue(
	) | rpl::on_next([=](QSize size) {
		resize(size);
		lower();
		scheduleSample();
	}, lifetime());

	rpl::merge(
		style::PaletteChanged(),
		Ui::PhoneInsetsValue() | rpl::to_empty
	) | rpl::on_next([=] {
		update();
		scheduleSample();
	}, lifetime());

	base::install_event_filter(
		this,
		QCoreApplication::instance(),
		[=](not_null<QEvent*> e) {
			const auto type = e->type();
			if (type == QEvent::MouseButtonRelease
				|| type == QEvent::TouchEnd) {
				scheduleSample();
			}
			return base::EventFilterResult::Continue;
		});
}

void Backdrop::scheduleSample() {
	_timer.callOnce(st::slideDuration + kSampleDelay);
}

void Backdrop::updateEdges() {
	const auto main = _window->sessionContent();
	if (!main || main->isHidden()) {
		update();
		return;
	}
	const auto inner = rect().marginsRemoved(Ui::PhoneInsets());
	update(QRegion(rect()) - inner);
}

void Backdrop::sample() {
	updateEdges();
	const auto main = _window->sessionContent();
	if (!main || main->isHidden() || main->size().isEmpty()) {
		change(_top, st::windowBg->c);
		change(_bottom, st::windowBg->c);
		return;
	} else if (main->animatingShow()) {
		scheduleSample();
		return;
	}
	const auto x = main->width() / 2;
	change(_top, SamplePixel(main, { x, 0 }));
	const auto plain = !main->isMainSectionShown() || InfoShown(main);
	change(_bottom, plain
		? st::windowBg->c
		: SamplePixel(main, { x, main->height() - 1 }));
}

void Backdrop::change(Edge &edge, QColor color) {
	if (!color.isValid() || edge.to == color) {
		return;
	}
	edge.from = current(edge);
	edge.to = color;
	edge.animation.stop();
	edge.animation.start([=] { updateEdges(); }, 0., 1., kColorDuration);
}

QColor Backdrop::current(const Edge &edge) const {
	return anim::color(edge.from, edge.to, edge.animation.value(1.));
}

void Backdrop::paintEvent(QPaintEvent *e) {
	auto p = QPainter(this);
	const auto half = height() / 2;
	p.fillRect(0, 0, width(), half, current(_top));
	p.fillRect(0, half, width(), height() - half, current(_bottom));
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
		insets.setBottom(std::max(insets.bottom(), keyboard));
		Ui::SetPhoneInsets(insets);
		static_cast<Window::MainWindow*>(window.get())
			->updateControlsGeometry();
	};
	const auto backdrop = Ui::CreateChild<Backdrop>(
		window->bodyWidget(),
		window);
	backdrop->show();

	base::qt_signal_producer(
		static_cast<QApplication*>(QCoreApplication::instance()),
		&QApplication::focusChanged
	) | rpl::on_next([=](QWidget *was, QWidget *now) {
		if (!now && window->isActiveWindow() && !window->focusWidget()) {
			window->setFocus();
		}
	}, window->lifetime());

	SafeAreaValue(window) | rpl::on_next([=](QMargins safe) {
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

QMargins SafeInsets() {
	return Safe;
}

} // namespace Tele::Mobile
