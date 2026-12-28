/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "platform/ios/lifecycle_ios.h"

#include "api/api_updates.h"
#include "apiwrap.h"
#include "base/options.h"
#include "base/platform/ios/base_utilities_ios.h"
#include "base/qt_signal_producer.h"
#include "base/timer.h"
#include "core/application.h"
#include "core/core_settings.h"
#include "core/sandbox.h"
#include "data/data_download_manager.h"
#include "data/data_session.h"
#include "main/main_account.h"
#include "main/main_domain.h"
#include "main/main_session.h"
#include "media/audio/media_audio.h"
#include "media/audio/media_audio_capture.h"
#include "media/player/media_player_instance.h"
#include "mtproto/mtp_instance.h"
#include "storage/localstorage.h"
#include "storage/storage_account.h"
#include "storage/storage_domain.h"
#include "tele/tele_lowercase.h"
#include "ui/boxes/confirm_box.h"
#include "ui/text/text.h"
#include "window/window_controller.h"
#include "window/window_saved_windows.h"
#include "styles/palette.h"

#include <QtGui/QGuiApplication>
#include <QtGui/QPixmapCache>
#include <QtGui/QStyleHints>

#include <UIKit/UIKit.h>
#include <malloc/malloc.h>

namespace Platform {
namespace {

constexpr auto kFinishDelay = 5 * crl::time(1000);
constexpr auto kTickInterval = crl::time(1000);

template <typename Callback>
void EnterFromSystem(Callback &&callback) {
	Core::Sandbox::Instance().customEnterFromEventLoop(
		std::forward<Callback>(callback));
}

template <typename Callback>
void EnumerateSessions(Callback &&callback) {
	for (const auto &[index, account] : Core::App().domain().accounts()) {
		if (const auto session = account->maybeSession()) {
			callback(not_null(session));
		}
	}
}

[[nodiscard]] bool AudioActive() {
	const auto capture = ::Media::Capture::instance();
	if (capture && capture->started()) {
		return true;
	}
	const auto active = [](AudioMsgId::Type type) {
		const auto state = ::Media::Player::instance()->getState(type);
		return ::Media::Player::IsActive(state.state);
	};
	return active(AudioMsgId::Type::Song)
		|| active(AudioMsgId::Type::Voice);
}

[[nodiscard]] bool TransfersInProgress() {
	auto result = Core::App().downloadManager().loadingInProgress();
	EnumerateSessions([&](not_null<Main::Session*> session) {
		result = result || session->uploadsInProgress();
	});
	return result;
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
	QPixmapCache::clear();
	Core::App().clearEmojiSourceImages();
	crl::async([] {
		malloc_zone_pressure_relief(nullptr, 0);
	});
}

class Lifecycle final {
public:
	Lifecycle();
	Lifecycle(const Lifecycle &) = delete;
	Lifecycle &operator=(const Lifecycle &) = delete;
	~Lifecycle();

	void stateChanged(Qt::ApplicationState state);

private:
	void enterBackground();
	void leaveBackground();
	void refreshCover(bool active);
	void tick();
	void startFinishing();
	void finish();
	void endTask();
	void suspendConnections();
	void restoreConnections();

	base::Timer _timer;
	id _memoryObserver = nil;
	UIView *_cover = nil;
	UIBackgroundTaskIdentifier _task = UIBackgroundTaskInvalid;
	crl::time _finishAt = 0;
	bool _background = false;
	bool _suspended = false;

};

Lifecycle::Lifecycle()
: _timer([=] { tick(); }) {
	_memoryObserver = [[[NSNotificationCenter defaultCenter]
		addObserverForName:UIApplicationDidReceiveMemoryWarningNotification
		object:nil
		queue:nil
		usingBlock:^(NSNotification *notification) {
			LOG(("App Info: Memory warning, dropping caches."));
			EnterFromSystem([] { ReleaseMemory(); });
		}] retain];
}

Lifecycle::~Lifecycle() {
	[[NSNotificationCenter defaultCenter] removeObserver:_memoryObserver];
	[_memoryObserver release];
	refreshCover(true);
	endTask();
}

void Lifecycle::stateChanged(Qt::ApplicationState state) {
	refreshCover(state == Qt::ApplicationActive);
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
}

void Lifecycle::refreshCover(bool active) {
	if (active) {
		[_cover removeFromSuperview];
		[std::exchange(_cover, nil) release];
		return;
	}
	const auto &app = Core::App();
	const auto window = app.activePrimaryWindow();
	if (_cover
		|| !window
		|| app.passcodeLocked()
		|| !app.domain().local().hasLocalPasscode()) {
		return;
	}
	UIWindow *parent = reinterpret_cast<UIView*>(
		window->widget()->winId()).window;
	_cover = [[UIView alloc] initWithFrame:parent.bounds];
	_cover.autoresizingMask = UIViewAutoresizingFlexibleWidth
		| UIViewAutoresizingFlexibleHeight;
	const auto color = st::windowBg->c;
	_cover.backgroundColor = [UIColor
		colorWithRed:color.redF()
		green:color.greenF()
		blue:color.blueF()
		alpha:1.];
	[parent addSubview:_cover];
}

void Lifecycle::enterBackground() {
	if (_background) {
		return;
	}
	_background = true;
	const auto started = crl::now();
	startFinishing();
	GoOffline();
	SaveDrafts();
	SaveEverything();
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
	const auto alive = (_task != UIBackgroundTaskInvalid);
	endTask();
	LOG(("App Info: Leaving background, connections alive: %1."
		).arg(Logs::b(alive)));
	Core::App().checkLocalTime();
	if (!alive) {
		restoreConnections();
	}
	Core::App().checkAutoLock();
}

void Lifecycle::tick() {
	if (!_background) {
		return;
	} else if (_task != UIBackgroundTaskInvalid) {
		if (crl::now() >= _finishAt && !TransfersInProgress()) {
			finish();
		}
	} else if (AudioActive()) {
		if (_suspended) {
			restoreConnections();
		}
	} else if (!_suspended) {
		startFinishing();
		if (_task == UIBackgroundTaskInvalid) {
			finish();
		}
	}
}

void Lifecycle::startFinishing() {
	_finishAt = crl::now() + kFinishDelay;
	_task = [[UIApplication sharedApplication]
		beginBackgroundTaskWithName:@"tele.finish"
		expirationHandler:^{
			EnterFromSystem([&] { finish(); });
		}];
	if (_task == UIBackgroundTaskInvalid) {
		LOG(("App Error: Could not begin a background task."));
	}
}

void Lifecycle::finish() {
	SaveEverything();
	const auto audio = AudioActive();
	LOG(("App Info: Background work finished, audio: %1."
		).arg(Logs::b(audio)));
	if (!audio) {
		suspendConnections();
	}
	endTask();
}

void Lifecycle::endTask() {
	if (_task != UIBackgroundTaskInvalid) {
		[[UIApplication sharedApplication]
			endBackgroundTask:std::exchange(_task, UIBackgroundTaskInvalid)];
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

void PrepareWorkingDir(const QString &path) {
	@autoreleasepool {
		NSString *folder = Q2NSString(path);
		NSURL *url = [NSURL fileURLWithPath:folder isDirectory:YES];
		NSError *error = nil;
		if (![url setResourceValue:@YES
				forKey:NSURLIsExcludedFromBackupKey
				error:&error]) {
			LOG(("App Error: Could not exclude '%1' from backup: %2").arg(
				path,
				NS2QString([error localizedDescription])));
		}
		NSDictionary *attributes = @{
			NSFileProtectionKey
				: NSFileProtectionCompleteUntilFirstUserAuthentication
		};
		for (NSString *item in @[
				folder,
				[folder stringByAppendingPathComponent:@"tdata"]]) {
			error = nil;
			if (![[NSFileManager defaultManager]
					setAttributes:attributes
					ofItemAtPath:item
					error:&error]) {
				LOG(("App Error: Could not set protection of '%1': %2").arg(
					NS2QString(item),
					NS2QString([error localizedDescription])));
			}
		}
	}
}

void StartLifecycle(rpl::lifetime &lifetime) {
	const auto lifecycle = lifetime.make_state<Lifecycle>();
	base::qt_signal_producer(
		qGuiApp,
		&QGuiApplication::applicationStateChanged
	) | rpl::on_next([=](Qt::ApplicationState state) {
		EnterFromSystem([&] { lifecycle->stateChanged(state); });
	}, lifetime);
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
				u"This change needs a restart, and an iPhone app can't "
				"restart itself. Open the app switcher, swipe tele away and "
				"open it again."_q)));
		}
	});
}

} // namespace Platform
