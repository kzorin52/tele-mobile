#pragma once

namespace Window {
struct CounterLayerArgs;
} // namespace Window

namespace Tele {

enum class IconSlot {
	App,
	Tray,
};

struct IconPreset {
	QString dark;
	QString light;
	QString variant;
};

[[nodiscard]] const QImage *CustomAppLogo();
[[nodiscard]] const QImage *CustomAppLogoNoMargin();
[[nodiscard]] const QImage *CustomTrayLogo();
[[nodiscard]] bool HasCustomTrayIcon();
[[nodiscard]] const QImage &TrayLogo(const QImage &fallback);
void ValidateLogoCaches(
	base::flat_map<int, QImage> &logo,
	base::flat_map<int, QImage> &noMargin);
#ifdef Q_OS_WIN
[[nodiscard]] QPixmap TrayIconWithCounter(
	Window::CounterLayerArgs &&args,
	bool smallIcon,
	bool monochrome,
	bool supportMode);
#endif // Q_OS_WIN

[[nodiscard]] bool SetCustomIcon(
	IconSlot slot,
	const QString &path,
	const QByteArray &content);
void SetTraySameAsApp();
void ResetIcon(IconSlot slot);
[[nodiscard]] QByteArray CustomIconContent(IconSlot slot);

[[nodiscard]] std::optional<IconPreset> ParseIconPreset(const QString &value);
[[nodiscard]] QString SerializeIconPreset(const IconPreset &preset);
[[nodiscard]] IconPreset CurrentIconPreset();
[[nodiscard]] std::vector<QString> IconPresetNames();
[[nodiscard]] std::vector<QString> IconPresetVariants();
[[nodiscard]] QImage IconPresetImage(
	const QString &name,
	const QString &variant);
void SetIconPreset(const IconPreset &preset);

bool UnlockExpedition33();
void StartAppIcons(rpl::lifetime &lifetime);

} // namespace Tele
