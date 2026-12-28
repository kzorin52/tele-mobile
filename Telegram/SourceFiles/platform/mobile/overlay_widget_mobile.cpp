/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "platform/mobile/overlay_widget_mobile.h"

#include "ui/platform/ui_platform_window_insets.h"
#include "ui/widgets/rp_window.h"
#include "ui/abstract_button.h"
#include "ui/painter.h"
#include "styles/style_media_view.h"
#include "styles/style_widgets.h"

namespace Platform {

MobileOverlayWidgetHelper::MobileOverlayWidgetHelper(
	not_null<Ui::RpWindow*> window)
: _window(window)
, _close(window.get()) {
	setupCloseButton();
}

MobileOverlayWidgetHelper::~MobileOverlayWidgetHelper() = default;

void MobileOverlayWidgetHelper::setupCloseButton() {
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

void MobileOverlayWidgetHelper::orderWidgets() {
	_close->raise();
}

bool MobileOverlayWidgetHelper::skipTitleHitTest(QPoint position) {
	return !_close->isHidden() && _close->geometry().contains(position);
}

rpl::producer<bool> MobileOverlayWidgetHelper::controlsSideRightValue() {
	return rpl::single(false);
}

void MobileOverlayWidgetHelper::afterShow(bool fullscreen) {
	_close->raise();
	_close->show();
}

void MobileOverlayWidgetHelper::minimize(not_null<Ui::RpWindow*> window) {
}

void MobileOverlayWidgetHelper::clearState() {
	_close->clearState();
}

void MobileOverlayWidgetHelper::setControlsOpacity(float64 opacity) {
	if (_controlsOpacity == opacity) {
		return;
	}
	_controlsOpacity = opacity;
	_close->setAttribute(Qt::WA_TransparentForMouseEvents, opacity == 0.);
	_close->update();
}

rpl::producer<int> MobileOverlayWidgetHelper::topNotchSkipValue() {
	return Ui::Platform::SafeAreaInsetsValue(
		_window
	) | rpl::map([](const QMargins &insets) {
		return insets.top();
	}) | rpl::distinct_until_changed();
}

std::unique_ptr<OverlayWidgetHelper> CreateOverlayWidgetHelper(
		not_null<Ui::RpWindow*> window,
		Fn<void(bool)> maximize) {
	return std::make_unique<MobileOverlayWidgetHelper>(window);
}

} // namespace Platform
