#include "tele/tele_demo.h"

#include "base/call_delayed.h"
#include "core/application.h"
#include "core/core_settings.h"
#include "main/main_account.h"
#include "main/main_session.h"
#include "main/main_session_settings.h"
#include "mainwindow.h"
#include "mtproto/mtp_instance.h"
#include "tele/tele_demo_responder.h"
#include "tele/tele_demo_window.h"
#include "tele/tele_settings_io.h"
#include "ui/emoji_config.h"
#include "ui/painter.h"
#include "window/main_window.h"
#include "window/themes/window_theme.h"
#include "window/window_controller.h"

#include <QtCore/QFileInfo>
#include <QtGui/QScreen>
#include <QtNetwork/QNetworkProxy>

namespace Tele::Demo {
namespace {

QString ScenarioPath;
std::unique_ptr<Responder> Engine;
crl::time OnlineAt = 0;

void ApplyLook() {
	if (!Engine) {
		return;
	}
	const auto &scenario = Engine->scenario();
	if (!scenario.theme.isEmpty()) {
		const auto night = (scenario.theme == u"night"_q);
		if (night != Window::Theme::IsNightMode()) {
			Window::Theme::ToggleNightMode();
			Window::Theme::KeepApplied();
		}
	}
	const auto window = Core::App().activePrimaryWindow();
	if (window && scenario.width > 0 && scenario.height > 0) {
		const auto widget = window->widget();
		const auto center = widget->screen()
			? widget->screen()->availableGeometry().center()
			: widget->geometry().center();
		const auto place = [&](QSize size) {
			widget->setGeometry(QRect(
				center - QPoint(size.width() / 2, size.height() / 2),
				size));
		};
		const auto wanted = QSize(scenario.width, scenario.height);
		place(wanted);
		const auto frame = widget->size() - wanted;
		if (frame.width() || frame.height()) {
			place(wanted - frame);
		}
	}
	ShowWindowBehind();
	if (!scenario.rects.isEmpty()) {
		StartRectsDump(Engine.get(), cWorkingDir() + scenario.rects);
	}
}

} // namespace

void SetScenario(const QString &path) {
	const auto used = path.isEmpty()
		? qEnvironmentVariable("TELE_DEMO_SCENARIO")
		: path;
	if (!used.isEmpty()) {
		ScenarioPath = QFileInfo(used).absoluteFilePath();
	}
}

bool Active() {
	return !ScenarioPath.isEmpty();
}

bool Online() {
	return crl::now() >= OnlineAt;
}

void Prepare() {
	if (!Active()) {
		return;
	}
	auto error = QString();
	auto loaded = LoadScenario(ScenarioPath, &error);
	if (!loaded) {
		LOG(("Tele Demo: %1, starting with an empty scenario.").arg(error));
		loaded = Scenario();
		loaded->self.firstName = u"Demo"_q;
	}
	OnlineAt = crl::now() + loaded->offline;
	Engine = std::make_unique<Responder>(std::move(*loaded));
	const auto &scenario = Engine->scenario();
	auto &settings = Core::App().settings();
	settings.setThirdSectionInfoEnabled(scenario.infoPanel);
	if (scenario.scale > 0) {
		cSetConfigScale(scenario.scale);
	}
	InstallInputHooks(scenario.hideCaret
		|| !qEnvironmentVariableIsEmpty("TELE_DEMO_HIDE_CARET"));
	if (!scenario.notifications) {
		settings.setDesktopNotify(false);
		settings.setSoundNotify(false);
		settings.setFlashBounceNotify(false);
	}
	for (auto i = scenario.options.begin(); i != scenario.options.end(); ++i) {
		auto restart = false;
		const auto failed = ChangeSetting(i.key(), i.value(), restart);
		if (!failed.isEmpty()) {
			LOG(("Tele Demo: option %1: %2").arg(i.key(), failed));
		}
	}
	LOG(("Tele Demo: %1, %2 peers, %3 chats, %4 events."
		).arg(ScenarioPath
		).arg(scenario.peers.size()
		).arg(scenario.chats.size()
		).arg(scenario.events.size()));
}

void StartAccount(not_null<Main::Account*> account) {
	if (!Engine) {
		return;
	}
	QNetworkProxy::setApplicationProxy(QNetworkProxy(
		QNetworkProxy::Socks5Proxy,
		u"127.0.0.1"_q,
		9));
	KeepWindowInactive();
	Engine->setMainDc(account->mtp().mainDcId());
	if (!account->sessionExists()) {
		auto settings = std::make_unique<Main::SessionSettings>();
		settings->setDialogsFiltersEnabled(
			!Engine->scenario().folders.empty());
		account->createSession(Engine->selfUser(), std::move(settings));
	}
	Engine->start(&account->session());
	crl::on_main(&Core::App(), [] { ApplyLook(); });
}

QImage ReactionImage(const QString &emoji, int size, int inner) {
	const auto found = Ui::Emoji::Find(emoji);
	if (!found) {
		return QImage();
	}
	const auto large = Ui::Emoji::GetSizeLarge();
	const auto factor = style::DevicePixelRatio();
	auto image = QImage(large, large, QImage::Format_ARGB32_Premultiplied);
	image.setDevicePixelRatio(factor);
	image.fill(Qt::transparent);
	{
		auto p = QPainter(&image);
		Ui::Emoji::Draw(p, found, large, 0, 0);
	}
	const auto skip = (size - inner) * factor / 2;
	auto result = QImage(
		size * factor,
		size * factor,
		QImage::Format_ARGB32_Premultiplied);
	result.fill(Qt::transparent);
	{
		auto p = QPainter(&result);
		p.setRenderHint(QPainter::SmoothPixmapTransform);
		image.setDevicePixelRatio(1.);
		p.drawImage(
			QRect(skip, skip, inner * factor, inner * factor),
			image);
	}
	result.setDevicePixelRatio(factor);
	return result;
}

void Intercept(
		not_null<MTP::Instance*> instance,
		int32 requestId,
		const int32 *data,
		int size) {
	auto buffer = mtpBuffer(data, data + size);
	crl::on_main(instance.get(), [=, buffer = std::move(buffer)]() mutable {
		if (!Engine) {
			LOG(("Tele Demo: request %1 before the scenario.").arg(requestId));
		} else if (Online()) {
			Engine->handle(instance, requestId, std::move(buffer));
		} else {
			const auto wait = OnlineAt - crl::now();
			base::call_delayed(wait, instance.get(), [=] {
				Engine->handle(instance, requestId, buffer);
			});
		}
	});
}

} // namespace Tele::Demo
