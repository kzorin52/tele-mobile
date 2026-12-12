#include "tele/tele_screen_capture.h"

#include "platform/platform_specific.h"
#include "tele/tele_options.h"

#include <QtWidgets/QApplication>

namespace Tele {
namespace {

constexpr auto kRequested = "teleScreenCaptureExcluded";

void Apply(not_null<QWidget*> widget) {
	Platform::SetWindowScreenshotProtection(
		widget,
		widget->property(kRequested).toBool());
}

class WindowFilter final : public QObject {
protected:
	bool eventFilter(QObject *watched, QEvent *event) override;

};

bool WindowFilter::eventFilter(QObject *watched, QEvent *event) {
	const auto type = event->type();
	if (type == QEvent::WinIdChange || type == QEvent::Show) {
		if (const auto widget = qobject_cast<QWidget*>(watched)) {
			if (widget->isWindow()) {
				Apply(widget);
			}
		}
	}
	return QObject::eventFilter(watched, event);
}

} // namespace

bool ScreenCaptureExcluded(not_null<QWidget*> window, bool requested) {
	window->setProperty(kRequested, requested);
	return StreamerMode() || (requested && !AllowScreenCapture());
}

void WatchScreenCapture(rpl::lifetime &lifetime) {
	rpl::merge(
		AllowScreenCaptureChanges(),
		StreamerModeValue() | rpl::skip(1) | rpl::to_empty
	) | rpl::on_next([] {
		for (const auto widget : QApplication::topLevelWidgets()) {
			Apply(widget);
		}
	}, lifetime);
	if (!Platform::ScreenshotProtectionSupported()) {
		return;
	}
	const auto filter = lifetime.make_state<std::unique_ptr<QObject>>();
	StreamerModeValue(
	) | rpl::on_next([=](bool enabled) {
		if (!enabled) {
			*filter = nullptr;
		} else if (!*filter) {
			*filter = std::make_unique<WindowFilter>();
			qApp->installEventFilter(filter->get());
		}
	}, lifetime);
}

} // namespace Tele
