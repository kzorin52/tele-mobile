/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "platform/platform_specific.h"

#include "base/qt_signal_producer.h"
#include "platform/mobile/lifecycle_mobile.h"
#include "tele/tele_screen_capture.h"
#include "wallet/wallet_device_mobile.h"
#include "window/main_window.h"

#include <QtGui/QGuiApplication>

namespace Platform {
namespace {

std::vector<QPointer<QWidget>> SecretWindows;

} // namespace

void start() {
	Wallet::RegisterDeviceLockProtection();
}

void finish() {
}

QString SingleInstanceLocalServerName(const QString &hash) {
	return hash + '-' + cGUIDStr();
}

bool LocalSocketPeerAllowed(qintptr descriptor) {
	return false;
}

rpl::producer<bool> ApplicationHiddenValue() {
	return rpl::single(
		QGuiApplication::applicationState()
	) | rpl::then(base::qt_signal_producer(
		qGuiApp,
		&QGuiApplication::applicationStateChanged
	)) | rpl::map([](Qt::ApplicationState state) {
		return (state == Qt::ApplicationSuspended)
			|| (state == Qt::ApplicationHidden);
	}) | rpl::distinct_until_changed();
}

QImage DefaultApplicationIcon() {
	return Window::Logo();
}

void SetWindowScreenshotProtection(
		not_null<QWidget*> window,
		bool enabled) {
	const auto excluded = ::Tele::ScreenCaptureExcluded(window, enabled);
	SecretWindows.erase(
		ranges::remove_if(SecretWindows, [&](const auto &entry) {
			return !entry || (entry == window.get());
		}),
		end(SecretWindows));
	if (enabled || excluded) {
		SecretWindows.push_back(window.get());
	}
}

bool SecretWindowShown() {
	return ranges::any_of(SecretWindows, [](const auto &window) {
		return window && window->isVisible();
	});
}

} // namespace Platform
