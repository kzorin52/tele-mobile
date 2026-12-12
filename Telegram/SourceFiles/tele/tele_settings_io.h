#pragma once

#include "base/flags.h"

class QJsonValue;

namespace Tele {

enum class SettingsGroup : uchar {
	Settings = (1 << 0),
	People = (1 << 1),
	Device = (1 << 2),
	Telegram = (1 << 3),
};
inline constexpr bool is_flag_type(SettingsGroup) { return true; }
using SettingsGroups = base::flags<SettingsGroup>;

struct SettingsIssue {
	QString key;
	QString reason;
	QString shown;
};

struct SettingsImportEntry {
	QString id;
	SettingsGroup group = SettingsGroup::Settings;
	bool flag = false;
	QString text;
	QByteArray image;
	base::flat_map<QString, QByteArray> files;
};

enum class TelegramSettingsState : uchar {
	None,
	Ready,
	Newer,
	Unreadable,
};

struct SettingsImport {
	QString error;
	QString tele;
	qint64 exported = 0;
	int version = 0;
	bool newer = false;
	std::vector<SettingsImportEntry> entries;
	std::vector<SettingsIssue> skipped;
	int unknown = 0;
	QByteArray telegram;
	int telegramVersion = 0;
	TelegramSettingsState telegramState = TelegramSettingsState::None;
};

struct SettingsChanges {
	int count = 0;
	bool restart = false;
	bool telegram = false;
};

[[nodiscard]] QByteArray ExportSettings(SettingsGroups groups);
[[nodiscard]] SettingsImport ParseSettings(const QByteArray &data);
[[nodiscard]] int CountImportEntries(
	const SettingsImport &data,
	SettingsGroup group);
[[nodiscard]] SettingsChanges CountSettingsChanges(
	const SettingsImport &data,
	SettingsGroups groups);
SettingsChanges ApplySettings(
	const SettingsImport &data,
	SettingsGroups groups);
[[nodiscard]] QString SettingName(const QString &id);
[[nodiscard]] std::vector<QString> SettingIds();

struct SettingInfo {
	QString id;
	QString name;
	QString description;
	QString kind;
	QStringList choices;
	QString text;
	bool flag = false;
	bool restartRequired = false;
	SettingsGroup group = SettingsGroup::Settings;
};

[[nodiscard]] std::vector<SettingInfo> SettingsList();
[[nodiscard]] std::optional<SettingInfo> FindSetting(const QString &id);
[[nodiscard]] QString ChangeSetting(
	const QString &id,
	const QJsonValue &value,
	bool &restart);
[[nodiscard]] rpl::producer<QString> SettingChanges();

} // namespace Tele
