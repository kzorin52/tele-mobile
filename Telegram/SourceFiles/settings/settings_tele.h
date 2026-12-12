#pragma once

#include "settings/settings_type.h"

namespace Main {
class Session;
} // namespace Main

namespace Settings::Builder {
class SectionBuilder;
} // namespace Settings::Builder

namespace Settings {

struct TeleSettingsPage {
	QString path;
	QString title;
	const style::icon *icon = nullptr;
	Type id;
};

[[nodiscard]] std::vector<std::pair<QString, Type>> TeleSettingsPaths();
[[nodiscard]] std::vector<TeleSettingsPage> TeleSettingsPages();
[[nodiscard]] std::vector<QString> TeleCategoryIds();
[[nodiscard]] Type TeleNewSectionId();
using TeleWhereLink = Fn<QString(
	const std::vector<QString> &options,
	const QString &where)>;
[[nodiscard]] TeleWhereLink TeleWhereLinks(
	not_null<::Main::Session*> session);
void AddTeleSectionButton(Builder::SectionBuilder &builder);
void AddScriptSettingsButtons(Builder::SectionBuilder &builder);

} // namespace Settings
