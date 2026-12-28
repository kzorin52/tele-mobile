/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "platform/ios/overlay_widget_ios.h"

#include "ui/platform/ios/ui_window_insets_ios.h"
#include "ui/widgets/rp_window.h"
#include "ui/abstract_button.h"
#include "ui/painter.h"
#include "styles/style_media_view.h"
#include "styles/style_widgets.h"

namespace Platform {

IosOverlayWidgetHelper::IosOverlayWidgetHelper(
	not_null<Ui::RpWindow*> window)
: _window(window)
, _close(window.get()) {
	setupCloseButton();
}

IosOverlayWidgetHelper::~IosOverlayWidgetHelper() = default;

void IosOverlayWidgetHelper::setupCloseButton() {
	const auto raw = _close.data();
	const auto side = st::mediaviewTitleButton.width;
	raw->resize(side, side);
	raw->setClickedCallback([=] { _window->close(); });

	raw->paintRequest() | rpl::on_next([=] {
		auto p = QPainter(raw);
		p.setOpacity(_controlsOpacity);
		st::mediaviewTitleClose.paintInCenter(p, raw->rect());
	}, raw->lifetime());

	Ui::Platform::SafeAreaInsetsValue(
		_window
	) | rpl::on_next([=](const QMargins &insets) {
		raw->move(insets.left(), insets.top());
	}, raw->lifetime());
}

void IosOverlayWidgetHelper::orderWidgets() {
	_close->raise();
}

bool IosOverlayWidgetHelper::skipTitleHitTest(QPoint position) {
	return !_close->isHidden() && _close->geometry().contains(position);
}

rpl::producer<bool> IosOverlayWidgetHelper::controlsSideRightValue() {
	return rpl::single(false);
}

void IosOverlayWidgetHelper::afterShow(bool fullscreen) {
	_close->raise();
	_close->show();
}

void IosOverlayWidgetHelper::minimize(not_null<Ui::RpWindow*> window) {
}

void IosOverlayWidgetHelper::clearState() {
	_close->clearState();
}

void IosOverlayWidgetHelper::setControlsOpacity(float64 opacity) {
	if (_controlsOpacity == opacity) {
		return;
	}
	_controlsOpacity = opacity;
	_close->setAttribute(Qt::WA_TransparentForMouseEvents, opacity == 0.);
	_close->update();
}

rpl::producer<int> IosOverlayWidgetHelper::topNotchSkipValue() {
	return Ui::Platform::SafeAreaInsetsValue(
		_window
	) | rpl::map([](const QMargins &insets) {
		return insets.top();
	}) | rpl::distinct_until_changed();
}

std::unique_ptr<OverlayWidgetHelper> CreateOverlayWidgetHelper(
		not_null<Ui::RpWindow*> window,
		Fn<void(bool)> maximize) {
	return std::make_unique<IosOverlayWidgetHelper>(window);
}

} // namespace Platform
