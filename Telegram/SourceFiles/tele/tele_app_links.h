#pragma once

namespace Tele {

struct AppLinkSite {
	QString id;
	QString name;
	QString url;
};

struct AppLinkService {
	QString id;
	QString name;
	QString scheme;
	std::vector<AppLinkSite> sites;
};

struct AppLinkHandler {
	QString id;
	QString name;
};

enum class AppLinkMode {
	Browser,
	Default,
	App,
	Custom,
	Site,
};

struct AppLinkChoice {
	AppLinkMode mode = AppLinkMode::Browser;
	QString app;
	QString path;
	QString command;
};

[[nodiscard]] const std::vector<AppLinkService> &AppLinkServices();
[[nodiscard]] bool AppLinkHasDefault(const QString &scheme);
[[nodiscard]] QString AppLinkDefaultName(const QString &scheme);
[[nodiscard]] std::vector<AppLinkHandler> AppLinkHandlers(
	const AppLinkService &service);
[[nodiscard]] QString AppLinkDefaultCommand();
[[nodiscard]] AppLinkChoice ParseAppLinkChoice(const QString &value);
[[nodiscard]] QString SerializeAppLinkChoice(const AppLinkChoice &choice);
[[nodiscard]] AppLinkChoice AppLinkChoiceFor(const QString &service);
[[nodiscard]] QString AppLinkChoiceLabel(
	const AppLinkService &service,
	const AppLinkChoice &choice);
void SetAppLinkChoice(const QString &service, const AppLinkChoice &choice);
[[nodiscard]] rpl::producer<> AppLinksChanges();
[[nodiscard]] rpl::producer<int> AppLinksCountValue();

[[nodiscard]] bool OpenInApp(const QString &url);
[[nodiscard]] bool OpenMapsInApp(
	const QString &lat,
	const QString &lon,
	const QString &title,
	const QString &url);

} // namespace Tele
