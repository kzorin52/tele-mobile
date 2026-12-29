/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "platform/mobile/lifecycle_mobile.h"

#include "platform/mobile/helpers_mobile.h"
#include "platform/mobile/start_url_mobile.h"
#include "platform/mobile/unsent_drafts_mobile.h"

#include "api/api_updates.h"
#include "apiwrap.h"
#include "base/options.h"
#include "base/qt_signal_producer.h"
#include "base/timer.h"
#include "calls/calls_instance.h"
#include "chat_helpers/stickers_emoji_image_loader.h"
#include "core/application.h"
#include "core/core_settings.h"
#include "core/sandbox.h"
#include "data/data_download_manager.h"
#include "data/data_histories.h"
#include "data/data_session.h"
#include "lottie/lottie_common.h"
#include "main/main_account.h"
#include "main/main_domain.h"
#include "main/main_session.h"
#include "media/audio/media_audio.h"
#include "media/audio/media_audio_capture.h"
#include "media/player/media_player_instance.h"
#include "mtproto/mtp_instance.h"
#include "platform/platform_integration.h"
#include "storage/localstorage.h"
#include "storage/storage_account.h"
#include "storage/storage_domain.h"
#include "tele/tele_lowercase.h"
#include "ui/boxes/confirm_box.h"
#include "ui/cached_shapes.h"
#include "ui/text/text.h"
#include "ui/text/text_shaper.h"
#include "ui/widgets/scroll_layer.h"
#include "wallet/wallet_session.h"
#include "wallet/wallet_vault.h"
#include "window/window_controller.h"
#include "window/window_saved_windows.h"
#include "styles/palette.h"

#include <QtGui/QGuiApplication>
#include <QtGui/QPixmapCache>
#include <QtGui/QStyleHints>

namespace Platform {
namespace {

constexpr auto kFinishDelay = 5 * crl::time(1000);
constexpr auto kTickInterval = crl::time(1000);
constexpr auto kSystemViewInterval = 5 * crl::time(1000);
constexpr auto kKeepWalletKey = 5 * crl::time(1000);

[[nodiscard]] bool AudioActive() {
	if (Core::App().calls().inCall() || Core::App().calls().inGroupCall()) {
		return true;
	}
	const auto capture = ::Media::Capture::instance();
	if (capture && capture->started()) {
		return true;
	}
	const auto active = [](AudioMsgId::Type type) {
		const auto state = ::Media::Player::instance()->getState(type);
		return ::Media::Player::IsActive(state.state);
	};
	const auto video = ::Media::Player::mixer()->currentState(
		AudioMsgId::Type::Video);
	return active(AudioMsgId::Type::Song)
		|| active(AudioMsgId::Type::Voice)
		|| ::Media::Player::IsActive(video.state);
}

[[nodiscard]] bool TransfersInProgress() {
	auto result = Core::App().downloadManager().loadingInProgress();
	EnumerateSessions([&](not_null<Main::Session*> session) {
		result = result
			|| session->uploadsInProgress()
			|| session->api().sendingAlbums()
			|| session->data().histories().hasUnconfirmedMessages()
			|| session->wallet().operationInProgress();
	});
	return result;
}

void ForgetWalletKey() {
	auto busy = false;
	EnumerateSessions([&](not_null<Main::Session*> session) {
		busy = busy || session->wallet().operationInProgress();
	});
	if (!busy) {
		Core::App().domain().walletKeyring().clear();
	}
}

void GoOffline() {
	Core::App().enumerateWindows([](not_null<Window::Controller*> window) {
		window->updateIsActive();
	});
	EnumerateSessions([](not_null<Main::Session*> session) {
		session->updates().updateOnline();
	});
}

void SaveDrafts() {
	EnumerateSessions([](not_null<Main::Session*> session) {
		session->api().saveCurrentDraftToCloud();
	});
}

void SaveEverything() {
	auto &app = Core::App();
	EnumerateSessions([](not_null<Main::Session*> session) {
		session->saveSettingsNowIfNeeded();
	});
	if (const auto windows = app.savedWindows()) {
		windows->writeNow();
	}
	app.saveSettings();
	base::options::flush();
	for (const auto &[index, account] : app.domain().accounts()) {
		account->local().writePendingNow();
	}
	Local::sync();
}

void ReleaseMemory() {
	EnumerateSessions([](not_null<Main::Session*> session) {
		session->data().unloadHeavyViewParts();
	});
	Ui::Text::DefaultSpoilerCache()->reset();
	Ui::Text::ClearShapedLines();
	Ui::ClearCachedShapes();
	Ui::ScrollLayer::ReleaseMemory();
	QPixmapCache::clear();
	Lottie::ReleaseLoopFrames();
	Core::App().emojiImages().clear();
	ReleaseSystemMemory();
}

void CountSystemViewUse() {
	if (SystemViewShown()) {
		Core::App().updateNonIdle();
	}
}

class Lifecycle;
Lifecycle *Current = nullptr;

class Lifecycle final {
public:
	Lifecycle();
	Lifecycle(const Lifecycle &) = delete;
	Lifecycle &operator=(const Lifecycle &) = delete;
	~Lifecycle();

	void stateChanged(Qt::ApplicationState state);
	void wake(Fn<void()> done, crl::time duration);

private:
	void enterBackground();
	void leaveBackground();
	void refreshCover(bool active);
	void tick();
	void startFinishing();
	void finish();
	void finishWakes();
	void suspendConnections();
	void restoreConnections();

	base::Timer _timer;
	base::Timer _systemViewTimer;
	std::unique_ptr<BackgroundTask> _task;
	std::vector<Fn<void()>> _wakes;
	UnsentDrafts _unsent;
	crl::time _finishAt = 0;
	crl::time _backgroundSince = 0;
	bool _background = false;
	bool _suspended = false;
	rpl::lifetime _lifetime;

};

Lifecycle::Lifecycle()
: _timer([=] { tick(); })
, _systemViewTimer(CountSystemViewUse) {
	Current = this;
	WatchMemoryWarnings([] {
		LOG(("App Info: Memory warning, dropping caches."));
		EnterFromSystem([] { ReleaseMemory(); });
	}, _lifetime);
	WatchDeviceLock([](bool locked) {
		EnterFromSystem([&] { Core::App().setScreenIsLocked(locked); });
	}, _lifetime);
	WatchNetwork([] {
		EnterFromSystem([] {
			Core::App().platformIntegration().requestConnectionCheck();
		});
	}, _lifetime);
	Core::App().passcodeLockChanges(
	) | rpl::filter(rpl::mappers::_1) | rpl::on_next([] {
		CloseSystemViews();
	}, _lifetime);
	if (QGuiApplication::applicationState() == Qt::ApplicationActive) {
		_systemViewTimer.callEach(kSystemViewInterval);
	}
}

Lifecycle::~Lifecycle() {
	Current = nullptr;
	HideSwitcherCover();
}

void Lifecycle::stateChanged(Qt::ApplicationState state) {
	refreshCover(state == Qt::ApplicationActive);
	if (state != Qt::ApplicationActive && _systemViewTimer.isActive()) {
		_systemViewTimer.cancel();
		CountSystemViewUse();
	}
	if (state == Qt::ApplicationActive) {
		Core::App().settings().setSystemDarkMode(
			QGuiApplication::styleHints()->colorScheme()
				== Qt::ColorScheme::Dark);
	}
	if (state == Qt::ApplicationSuspended) {
		enterBackground();
	} else {
		leaveBackground();
	}
	if (state == Qt::ApplicationActive) {
		_systemViewTimer.callEach(kSystemViewInterval);
	}
}

void Lifecycle::refreshCover(bool active) {
	if (active) {
		HideSwitcherCover();
		return;
	}
	const auto &app = Core::App();
	const auto window = app.activePrimaryWindow();
	if (!window
		|| (!SecretWindowShown()
			&& (app.passcodeLocked()
				|| !app.domain().local().hasLocalPasscode()))) {
		return;
	}
	ShowSwitcherCover(window->widget(), st::windowBg->c);
}

void Lifecycle::enterBackground() {
	if (_background) {
		return;
	}
	_background = true;
	const auto started = _backgroundSince = crl::now();
	startFinishing();
	GoOffline();
	Core::App().domain().walletKeyring().endRetention();
	SaveDrafts();
	_unsent.keep();
	SaveEverything();
	Ui::ScrollLayer::ReleaseMemory();
	_timer.callEach(kTickInterval);
	LOG(("App Info: Entered background in %1 ms."
		).arg(crl::now() - started));
}

void Lifecycle::leaveBackground() {
	if (!_background) {
		return;
	}
	_background = false;
	_timer.cancel();
	const auto alive = (_task != nullptr);
	_task = nullptr;
	finishWakes();
	LOG(("App Info: Leaving background, connections alive: %1."
		).arg(Logs::b(alive)));
	_unsent.forget();
	Core::App().checkLocalTime();
	if (_backgroundSince
		&& (crl::now() - base::take(_backgroundSince) > kKeepWalletKey)) {
		ForgetWalletKey();
	}
	if (!alive) {
		restoreConnections();
	} else {
		Core::App().platformIntegration().requestConnectionCheck();
	}
	Core::App().checkAutoLock();
}

void Lifecycle::tick() {
	if (!_background) {
		return;
	} else if (_task) {
		if (crl::now() >= _finishAt && !TransfersInProgress()) {
			finish();
		}
	} else if (AudioActive()) {
		if (_suspended) {
			restoreConnections();
		}
	} else if (!_suspended) {
		startFinishing();
		if (!_task) {
			finish();
		}
	}
}

void Lifecycle::startFinishing() {
	_finishAt = crl::now() + kFinishDelay;
	_task = StartBackgroundTask([=] {
		EnterFromSystem([&] { finish(); });
	});
	if (!_task) {
		LOG(("App Error: Could not begin a background task."));
	}
}

void Lifecycle::finish() {
	_unsent.keep();
	SaveEverything();
	ForgetWalletKey();
	const auto audio = AudioActive();
	LOG(("App Info: Background work finished, audio: %1."
		).arg(Logs::b(audio)));
	if (!audio) {
		suspendConnections();
	}
	finishWakes();
	_task = nullptr;
}

void Lifecycle::finishWakes() {
	for (const auto &done : base::take(_wakes)) {
		done();
	}
}

void Lifecycle::wake(Fn<void()> done, crl::time duration) {
	if (QGuiApplication::applicationState() != Qt::ApplicationSuspended) {
		if (done) {
			done();
		}
		return;
	}
	_background = true;
	if (!_task) {
		startFinishing();
	}
	_finishAt = std::max(_finishAt, crl::now() + duration);
	_timer.callEach(kTickInterval);
	if (_suspended) {
		restoreConnections();
	}
	if (done) {
		_wakes.push_back(std::move(done));
	}
}

void Lifecycle::suspendConnections() {
	_suspended = true;
	for (const auto &[index, account] : Core::App().domain().accounts()) {
		account->mtp().suspend();
	}
}

void Lifecycle::restoreConnections() {
	_suspended = false;
	for (const auto &[index, account] : Core::App().domain().accounts()) {
		account->mtp().restart();
	}
	Core::App().proxyRotationSettingsChanged();
	EnumerateSessions([](not_null<Main::Session*> session) {
		session->updates().getDifference();
	});
}

} // namespace

void StartLifecycle(rpl::lifetime &lifetime) {
	TakeEarlyStartUrls();
	const auto lifecycle = lifetime.make_state<Lifecycle>();
	base::qt_signal_producer(
		qGuiApp,
		&QGuiApplication::applicationStateChanged
	) | rpl::on_next([=](Qt::ApplicationState state) {
		EnterFromSystem([&] { lifecycle->stateChanged(state); });
	}, lifetime);
}

void WakeInBackground(Fn<void()> done, crl::time duration) {
	if (Current) {
		Current->wake(std::move(done), duration);
	} else if (done) {
		done();
	}
}

void ExplainRestart() {
	if (!Core::IsAppLaunched()) {
		return;
	}
	SaveDrafts();
	SaveEverything();
	crl::on_main([] {
		const auto window = Core::IsAppLaunched()
			? Core::App().activePrimaryWindow()
			: nullptr;
		if (window) {
			window->show(Ui::MakeInformBox(Tele::Lower(
				u"This needs a restart. Swipe tele away in the app "
				"switcher and open it again."_q)));
		}
	});
}

} // namespace Platform
