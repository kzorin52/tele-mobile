#include "tele/mobile/mobile_banner.h"

#include "base/event_filter.h"
#include "base/unique_qptr.h"
#include "core/application.h"
#include "mainwindow.h"
#include "tele/mobile/mobile_window.h"
#include "ui/painter.h"
#include "ui/rp_widget.h"
#include "ui/widgets/shadow.h"
#include "window/window_controller.h"
#include "styles/style_layers.h"
#include "styles/style_window.h"

#include <QtGui/QGuiApplication>
#include <QtGui/QStyleHints>

namespace Tele::Mobile {
namespace {

void SetupShadow(not_null<Ui::RpWidget*> widget) {
	const auto window = Core::App().activePrimaryWindow();
	if (!window) {
		return;
	}
	const auto &st = st::boxRoundShadow;
	const auto parent = window->widget();
	const auto state = widget->lifetime().make_state<
		base::unique_qptr<Ui::RpWidget>
	>(base::make_unique_q<Ui::RpWidget>(parent.get()));
	const auto view = state->get();
	view->setAttribute(Qt::WA_TransparentForMouseEvents);
	view->paintRequest() | rpl::on_next([=, &st] {
		auto p = QPainter(view);
		p.setOpacity(widget->windowOpacity());
		Ui::Shadow::paint(
			p,
			view->rect().marginsRemoved(st.extend),
			view->width(),
			st);
	}, view->lifetime());
	const auto follow = [=, &st] {
		if (const auto view = state->get()) {
			view->setGeometry(QRect(
				parent->mapFromGlobal(widget->pos()),
				widget->size()).marginsAdded(st.extend));
			view->update();
		}
	};
	follow();
	view->show();
	view->raise();
	base::install_event_filter(widget, [=](not_null<QEvent*> e) {
		const auto type = e->type();
		if (type == QEvent::Move
			|| type == QEvent::Resize
			|| type == QEvent::Paint) {
			follow();
		}
		return base::EventFilterResult::Continue;
	});
}

} // namespace

QRect BannerGeometry(QRect screen, int height) {
	screen = screen.marginsRemoved(SafeInsets());
	const auto width = std::min(
		screen.width() - 2 * st::notifyDeltaX,
		st::notifyWidth * 3 / 2);
	return QRect(
		screen.x() + (screen.width() - width) / 2,
		screen.y(),
		width,
		height);
}

void SetupBanner(
		not_null<Ui::RpWidget*> widget,
		Fn<void()> open,
		Fn<void()> dismiss) {
	widget->setAttribute(Qt::WA_ShowWithoutActivating);
	SetupShadow(widget);

	struct State {
		QPoint start;
		bool pressed = false;
	};
	const auto state = widget->lifetime().make_state<State>();
	base::install_event_filter(widget, [=](not_null<QEvent*> e) {
		using Result = base::EventFilterResult;
		const auto type = e->type();
		if (type == QEvent::Enter || type == QEvent::Leave) {
			return Result::Cancel;
		} else if (type == QEvent::MouseButtonPress) {
			state->start = static_cast<QMouseEvent*>(e.get())->globalPos();
			state->pressed = true;
			return Result::Cancel;
		} else if (type != QEvent::MouseMove
			&& type != QEvent::MouseButtonRelease) {
			return Result::Continue;
		} else if (!state->pressed) {
			return Result::Cancel;
		}
		const auto delta = static_cast<QMouseEvent*>(e.get())->globalPos()
			- state->start;
		const auto distance = QGuiApplication::styleHints()->startDragDistance();
		const auto released = (type == QEvent::MouseButtonRelease);
		if (delta.y() < -distance) {
			state->pressed = false;
			dismiss();
		} else if (released) {
			state->pressed = false;
			if (delta.manhattanLength() < distance) {
				open();
			}
		}
		return Result::Cancel;
	});
}

} // namespace Tele::Mobile
