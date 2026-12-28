#include "tele/tele_app_icons.h"

#include "core/application.h"
#include "core/core_settings.h"
#include "mainwindow.h"
#include "platform/platform_app_icon.h"
#include "tele/tele_build.h"
#include "tele/tele_options.h"
#include "tray.h"
#include "ui/image/image_prepare.h"
#include "ui/style/style_core.h"
#include "ui/ui_utility.h"
#include "window/main_window.h"
#include "window/themes/window_theme.h"
#include "window/window_controller.h"

#ifdef Q_OS_WIN
#include "platform/win/tray_win.h"
#elif !defined Q_OS_MAC && !defined DESKTOP_APP_MOBILE // Q_OS_WIN
#include "platform/linux/specific_linux.h"
#endif // Q_OS_WIN || !Q_OS_MAC

namespace Tele {
namespace {

constexpr auto kIconSide = 256;
constexpr auto kPresetPrefix = "preset:";

constexpr auto kPresetNames = std::array{
	"v1",
	"v2",
	"midnight",
	"aurora",
	"sunset",
	"paper",
	"space",
	"sky",
	"ios18-dark",
	"ios18-tinted",
	"ios6",
	"winter",
	"terminal",
	"ascii",
	"blocks-sky",
	"geometry-dash",
	"graphite",
	"fluent",
	"neon",
	"adwaita",
	"pixel",
	"holo",
	"sunny",
	"sleepy",
	"sticker",
	"plush",
	"origami",
	"sakura",
	"lcd",
	"blueprint",
	"expedition-33",
};

constexpr auto kPresetVariants = std::array{
	"round",
	"round-glass",
	"squircle",
	"squircle-glass",
};

struct PresetLogos {
	QString path;
	QImage logo;
	QImage noMargin;
};

struct LoadedIcon {
	QImage image;
	bool ready = false;
};

int Generation = 0;
std::optional<bool> Expedition33Unlocked;

[[nodiscard]] QString Expedition33Path() {
	return cWorkingDir() + u"tdata/tele_expedition_33"_q;
}

[[nodiscard]] bool HasExpedition33() {
	if (!Expedition33Unlocked && !cWorkingDir().isEmpty()) {
		Expedition33Unlocked = QFileInfo(Expedition33Path()).isFile();
	}
	return Expedition33Unlocked.value_or(false);
}

[[nodiscard]] QString IconPath(IconSlot slot) {
	return cWorkingDir() + ((slot == IconSlot::App)
		? u"tdata/tele_app_icon.png"_q
		: u"tdata/tele_tray_icon.png"_q);
}

[[nodiscard]] LoadedIcon &Loaded(IconSlot slot) {
	static auto app = LoadedIcon();
	static auto tray = LoadedIcon();
	return (slot == IconSlot::App) ? app : tray;
}

[[nodiscard]] const QImage *Load(IconSlot slot) {
	auto &loaded = Loaded(slot);
	if (!loaded.ready) {
		loaded.ready = true;
		auto image = QImage(IconPath(slot));
		loaded.image = image.isNull()
			? QImage()
			: std::move(image).convertToFormat(
				QImage::Format_ARGB32_Premultiplied);
	}
	return loaded.image.isNull() ? nullptr : &loaded.image;
}

[[nodiscard]] const QImage &DefaultLogoNoMargin() {
	static const auto result = QImage(
		u":/gui/art/logo_256_no_margin.png"_q);
	return result;
}

[[nodiscard]] QString PresetPath(
		const QString &name,
		const QString &variant) {
	return u":/tele/icons/%1/%2.webp"_q.arg(name, variant);
}

[[nodiscard]] QString ResolvedPresetPath(
		const QString &name,
		const QString &variant) {
	const auto path = PresetPath(name, variant);
	if (QFile::exists(path)) {
		return path;
	}
	const auto fallback = PresetPath(name, u"squircle"_q);
	return QFile::exists(fallback) ? fallback : QString();
}

[[nodiscard]] QImage CropToPlate(const QImage &image) {
	auto left = image.width();
	auto top = image.height();
	auto right = -1;
	auto bottom = -1;
	for (auto y = 0; y != image.height(); ++y) {
		const auto line = reinterpret_cast<const QRgb*>(
			image.constScanLine(y));
		for (auto x = 0; x != image.width(); ++x) {
			if (qAlpha(line[x]) > 128) {
				left = std::min(left, x);
				right = std::max(right, x);
				top = std::min(top, y);
				bottom = std::max(bottom, y);
			}
		}
	}
	if (right < left || bottom < top) {
		return image;
	}
	const auto side = std::max(right - left, bottom - top) + 1;
	const auto x = (left + right + 1 - side) / 2;
	const auto y = (top + bottom + 1 - side) / 2;
	return image.copy(x, y, side, side);
}

[[nodiscard]] const PresetLogos *PresetLogo() {
	const auto preset = ParseIconPreset(AppIcon());
	if (!preset) {
		return nullptr;
	}
	const auto name = Window::Theme::IsNightMode()
		? preset->dark
		: preset->light;
	const auto path = ResolvedPresetPath(name, preset->variant);
	if (path.isEmpty()) {
		return nullptr;
	}
	static auto logos = PresetLogos();
	if (logos.path != path) {
		logos.path = path;
		logos.logo = QImage(path).convertToFormat(
			QImage::Format_ARGB32_Premultiplied);
		logos.noMargin = CropToPlate(logos.logo);
	}
	return logos.logo.isNull() ? nullptr : &logos;
}

void Forget(IconSlot slot) {
	QFile::remove(IconPath(slot));
	Loaded(slot) = LoadedIcon();
}

void TurnOffMonochromeTray() {
	auto &settings = Core::App().settings();
	if (settings.trayIconMonochrome()) {
		settings.setTrayIconMonochrome(false);
		Core::App().saveSettingsDelayed();
	}
}

void Apply() {
	++Generation;
	if (!Core::IsAppLaunched()) {
		return;
	}
#ifdef DESKTOP_APP_MOBILE
	const auto preset = ParseIconPreset(AppIcon());
	const auto name = preset ? preset->light : QString();
	if (Platform::CurrentAppIconName() != name) {
		Platform::SetAppIconName(name);
	}
#endif // DESKTOP_APP_MOBILE
	Core::App().refreshApplicationIcon();
	Core::App().enumerateWindows([](not_null<Window::Controller*> window) {
		window->widget()->updateWindowIcon();
	});
	Core::App().tray().updateIconCounters();
#if !defined Q_OS_WIN && !defined Q_OS_MAC && !defined DESKTOP_APP_MOBILE
	Platform::WriteLauncherIcon();
#endif // !Q_OS_WIN && !Q_OS_MAC
}

} // namespace

const QImage *CustomAppLogo() {
	if (AppIcon() == u"custom"_q) {
		return Load(IconSlot::App);
	}
	const auto preset = PresetLogo();
	return preset ? &preset->logo : nullptr;
}

const QImage *CustomAppLogoNoMargin() {
	if (AppIcon() == u"custom"_q) {
		return Load(IconSlot::App);
	}
	const auto preset = PresetLogo();
	return preset ? &preset->noMargin : nullptr;
}

const QImage *CustomTrayLogo() {
	const auto tray = TrayIcon();
	if (tray == u"custom"_q) {
		return Load(IconSlot::Tray);
	} else if (tray == u"default"_q && CustomAppLogo()) {
		return &DefaultLogoNoMargin();
	}
	return nullptr;
}

bool HasCustomTrayIcon() {
	return CustomTrayLogo() || CustomAppLogo();
}

const QImage &TrayLogo(const QImage &fallback) {
	const auto custom = CustomTrayLogo();
	return custom ? *custom : fallback;
}

void ValidateLogoCaches(
		base::flat_map<int, QImage> &logo,
		base::flat_map<int, QImage> &noMargin) {
	static auto seen = 0;
	if (seen != Generation) {
		seen = Generation;
		logo.clear();
		noMargin.clear();
	}
}

#ifdef Q_OS_WIN
QPixmap TrayIconWithCounter(
		Window::CounterLayerArgs &&args,
		bool smallIcon,
		bool monochrome,
		bool supportMode) {
	const auto custom = CustomTrayLogo();
	if (!custom || (monochrome && Platform::IsDarkTaskbar().has_value())) {
		return Platform::Tray::IconWithCounter(
			std::move(args),
			smallIcon,
			monochrome,
			supportMode);
	}
	static auto cache = base::flat_map<int, QImage>();
	static auto seen = 0;
	if (seen != Generation) {
		seen = Generation;
		cache.clear();
	}
	const auto size = int(args.size);
	auto i = cache.find(size);
	if (i == cache.end()) {
		i = cache.emplace(
			size,
			custom->scaledToWidth(size, Qt::SmoothTransformation)).first;
	}
	auto result = i->second;
	if (supportMode) {
		Window::ConvertIconToBlack(result);
	}
	if (args.count) {
		result = Window::WithSmallCounter(std::move(result), std::move(args));
	}
	return Ui::PixmapFromImage(std::move(result));
}
#endif // Q_OS_WIN

bool SetCustomIcon(
		IconSlot slot,
		const QString &path,
		const QByteArray &content) {
	auto image = Images::Read({
		.path = path,
		.content = content,
	}).image;
	if (image.isNull() || image.width() <= 0 || image.height() <= 0) {
		return false;
	}
	const auto side = std::min(image.width(), image.height());
	image = image.copy(
		(image.width() - side) / 2,
		(image.height() - side) / 2,
		side,
		side
	).scaled(
		kIconSide,
		kIconSide,
		Qt::IgnoreAspectRatio,
		Qt::SmoothTransformation
	).convertToFormat(QImage::Format_ARGB32);
	image.setDevicePixelRatio(1.);
	const auto target = IconPath(slot);
	QDir().mkpath(QFileInfo(target).absolutePath());
	if (!image.save(target, "PNG")) {
		return false;
	}
	Loaded(slot) = LoadedIcon();
	if (slot == IconSlot::App) {
		SetAppIcon(u"custom"_q);
	} else {
		SetTrayIcon(u"custom"_q);
		TurnOffMonochromeTray();
	}
	Apply();
	return true;
}

void SetTraySameAsApp() {
	Forget(IconSlot::Tray);
	SetTrayIcon(QString());
	if (!AppIcon().isEmpty()) {
		TurnOffMonochromeTray();
	}
	Apply();
}

void ResetIcon(IconSlot slot) {
	Forget(slot);
	if (slot == IconSlot::App) {
		SetAppIcon(QString());
	} else {
		SetTrayIcon(u"default"_q);
	}
	Apply();
}

QByteArray CustomIconContent(IconSlot slot) {
	auto file = QFile(IconPath(slot));
	return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

std::optional<IconPreset> ParseIconPreset(const QString &value) {
	if (!value.startsWith(QLatin1String(kPresetPrefix))) {
		return std::nullopt;
	}
	const auto parts = value.mid(
		QLatin1String(kPresetPrefix).size()).split(QChar(','));
	if (parts.size() != 3) {
		return std::nullopt;
	}
	const auto names = IconPresetNames();
	const auto known = [&](const QString &name) {
		return ranges::contains(names, name);
	};
	if (!known(parts[0])
		|| !known(parts[1])
		|| !ranges::contains(kPresetVariants, parts[2].toStdString())) {
		return std::nullopt;
	}
	return IconPreset{
		.dark = parts[0],
		.light = parts[1],
		.variant = parts[2],
	};
}

QString SerializeIconPreset(const IconPreset &preset) {
	return QLatin1String(kPresetPrefix)
		+ preset.dark
		+ QChar(',')
		+ preset.light
		+ QChar(',')
		+ preset.variant;
}

IconPreset CurrentIconPreset() {
	if (const auto preset = ParseIconPreset(AppIcon())) {
		return *preset;
	}
	const auto variants = IconPresetVariants();
#ifdef Q_OS_MAC
	const auto wanted = u"squircle-glass"_q;
#else // Q_OS_MAC
	const auto wanted = u"round"_q;
#endif // Q_OS_MAC
	return {
		.dark = u"v1"_q,
		.light = u"v2"_q,
		.variant = (ranges::contains(variants, wanted)
			|| variants.empty())
			? wanted
			: variants.front(),
	};
}

std::vector<QString> IconPresetNames() {
	auto result = std::vector<QString>();
	for (const auto preset : kPresetNames) {
		const auto name = QString::fromLatin1(preset);
		if (name == u"expedition-33"_q
			&& BuildNumber() != 33
			&& !HasExpedition33()) {
			continue;
		}
		if (!ResolvedPresetPath(name, u"squircle"_q).isEmpty()) {
			result.push_back(name);
		}
	}
	return result;
}

std::vector<QString> IconPresetVariants() {
	auto result = std::vector<QString>();
	for (const auto variant : kPresetVariants) {
		const auto name = QString::fromLatin1(variant);
		if (QFile::exists(PresetPath(u"v1"_q, name))) {
			result.push_back(name);
		}
	}
	return result;
}

QImage IconPresetImage(const QString &name, const QString &variant) {
	const auto path = ResolvedPresetPath(name, variant);
	return path.isEmpty()
		? QImage()
		: QImage(path).convertToFormat(QImage::Format_ARGB32_Premultiplied);
}

void SetIconPreset(const IconPreset &preset) {
	Forget(IconSlot::App);
	SetAppIcon(SerializeIconPreset(preset));
	Apply();
}

bool UnlockExpedition33() {
	if (cWorkingDir().isEmpty() || HasExpedition33()) {
		return false;
	}
	auto marker = QFile(Expedition33Path());
	if (!marker.open(QIODevice::WriteOnly | QIODevice::NewOnly)) {
		return false;
	}
	Expedition33Unlocked = true;
	return true;
}

void StartAppIcons(rpl::lifetime &lifetime) {
	if (BuildNumber() == 33) {
		UnlockExpedition33();
	}
	style::PaletteChanged(
	) | rpl::map([] {
		return Window::Theme::IsNightMode();
	}) | rpl::distinct_until_changed(
	) | rpl::filter([] {
		const auto preset = ParseIconPreset(AppIcon());
		return preset && (preset->dark != preset->light);
	}) | rpl::on_next([] {
		Apply();
	}, lifetime);
}

} // namespace Tele
