#include "tele/mobile/webview_setup_mobile.h"

#include "core/application.h"
#include "core/core_settings.h"
#include "platform/mobile/start_url_mobile.h"
#include "webview/webview_interface.h"

namespace Tele::Mobile {

void SetupWebviews() {
	Webview::SetProxyProvider([]() -> Webview::ProxySettings {
		using Type = MTP::ProxyData::Type;
		const auto &settings = Core::App().settings().proxy();
		const auto proxy = settings.isEnabled()
			? settings.selected()
			: MTP::ProxyData();
		if (proxy.type != Type::Socks5 && proxy.type != Type::Http) {
			return {};
		}
		return {
			.type = (proxy.type == Type::Socks5)
				? Webview::ProxyType::Socks5
				: Webview::ProxyType::Http,
			.host = proxy.host.toStdString(),
			.user = proxy.user.toStdString(),
			.password = proxy.password.toStdString(),
			.port = int(proxy.port),
		};
	});
	Webview::SetExternalUrlFilter([](const QUrl &url) {
		return !Platform::IsStartUrlScheme(url.scheme());
	});
	Webview::SetActivityHandler([] {
		Core::App().updateNonIdle();
	});
}

} // namespace Tele::Mobile
