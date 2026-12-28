/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "platform/platform_lifecycle.h"

#include "base/qt_signal_producer.h"
#include "base/timer.h"
#include "platform/mobile/lifecycle_mobile.h"
#include "platform/mobile/push_payload_mobile.h"
#include "platform/platform_mobile_push.h"
#include "platform/platform_system_calls.h"
#include "storage/storage_domain.h"
#include "settings.h"

#include <QtGui/QGuiApplication>

#include <cstdlib>

namespace Platform {
namespace {

constexpr auto kPushTimeout = 10 * crl::time(1000);
constexpr auto kReportTimeout = 2 * crl::time(1000);

void EndProcess() {
	std::_Exit(0);
}

class LockedStart final {
public:
	explicit LockedStart(Fn<void()> failed);

private:
	void failPushedCall(MobilePush::Payload &&payload);
	void check();

	const Fn<void()> _failed;
	base::Timer _timer;
	std::unique_ptr<BackgroundTask> _task;
	bool _finished = false;
	rpl::lifetime _lifetime;

};

LockedStart::LockedStart(Fn<void()> failed)
: _failed(std::move(failed))
, _timer(EndProcess)
, _task(StartBackgroundTask(EndProcess)) {
	_timer.callOnce(kPushTimeout);
	MobilePush::SetPayloadHandler([=](MobilePush::Payload &&payload) {
		failPushedCall(std::move(payload));
	});
	base::qt_signal_producer(
		qGuiApp,
		&QGuiApplication::applicationStateChanged
	) | rpl::on_next([=] {
		check();
	}, _lifetime);
	check();
}

void LockedStart::failPushedCall(MobilePush::Payload &&payload) {
	if (const auto id = ParsePushPayload(payload.data).call.id) {
		SystemCalls::ReportEnded(id, SystemCalls::EndReason::Failed);
	}
	if (payload.done) {
		payload.done();
	}
	if (!_finished) {
		_timer.callOnce(kReportTimeout);
	}
}

void LockedStart::check() {
	if (_finished
		|| QGuiApplication::applicationState() == Qt::ApplicationSuspended) {
		return;
	} else if (!Storage::LocalKeyUnreadable(cDataFile())) {
		EndProcess();
	}
	_finished = true;
	_timer.cancel();
	_task = nullptr;
	_failed();
}

} // namespace

void WaitForUnlockedFiles(Fn<void()> failed) {
	static auto Waiting = LockedStart(std::move(failed));
}

} // namespace Platform
