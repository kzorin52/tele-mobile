/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "platform/ios/main_window_ios.h"

#include "base/qt_signal_producer.h"
#include "tele/mobile/mobile_window.h"
#include "styles/palette.h"

#include <QtGui/QGuiApplication>
#include <QtGui/QScreen>

#include <UIKit/UIKit.h>

namespace Platform {
namespace {

constexpr auto kDarkTopGray = 140;

} // namespace

MainWindow::MainWindow(not_null<Window::Controller*> controller)
: Window::MainWindow(controller) {
}

MainWindow::~MainWindow() = default;

void MainWindow::updateWindowIcon() {
}

void MainWindow::initHook() {
	Tele::Mobile::TopColorValue(
	) | rpl::on_next([=](QColor color) {
		_topColor = color;
		updateInterfaceStyle();
	}, lifetime());
	rpl::merge(
		style::PaletteChanged(),
		windowActiveValue() | rpl::to_empty,
		base::qt_signal_producer(
			qGuiApp,
			&QGuiApplication::applicationStateChanged
		) | rpl::to_empty
	) | rpl::on_next([=] {
		updateInterfaceStyle();
	}, lifetime());
}

bool MainWindow::initGeometryFromSystem() {
	return true;
}

void MainWindow::closeWithoutDestroy() {
}

void MainWindow::updateInterfaceStyle() {
	const auto view = reinterpret_cast<UIView*>(internalWinId());
	UIViewController *root = view.window.rootViewController;
	const auto style = (qGray(_topColor.rgb()) < kDarkTopGray)
		? UIUserInterfaceStyleDark
		: UIUserInterfaceStyleLight;
	if (root && root.overrideUserInterfaceStyle != style) {
		root.overrideUserInterfaceStyle = style;
		[root setNeedsStatusBarAppearanceUpdate];
	}
}

int32 ScreenNameChecksum(const QString &name) {
	return Window::DefaultScreenNameChecksum(name);
}

int32 ScreenNameChecksum(const QScreen *screen) {
	return ScreenNameChecksum(screen->name());
}

QString ScreenDisplayLabel(const QScreen *screen) {
	return screen ? screen->name() : QString();
}

} // namespace Platform
