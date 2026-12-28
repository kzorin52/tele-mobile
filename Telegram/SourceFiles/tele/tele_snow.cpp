#include "tele/tele_snow.h"

#include "base/random.h"
#include "base/timer.h"
#include "tele/tele_options.h"
#include "ui/chat/chat_theme.h"
#include "ui/painter.h"
#include "ui/power_saving.h"
#include "ui/rp_widget.h"
#include "window/themes/window_theme.h"

#include <QtGui/QWindow>

#include <random>

namespace Tele {
namespace {

constexpr auto kFrameDelay = crl::time(33);
constexpr auto kMaxStep = crl::time(100);
constexpr auto kAreaPerFlake = 110;
constexpr auto kMinFlakes = 12;
constexpr auto kMaxFlakes = 64;
constexpr auto kSizesPerLayer = 2;
constexpr auto kRotations = 3;
constexpr auto kBranchesFrom = 8;

struct Layer {
	int sizes[kSizesPerLayer] = { 0 };
	float64 opacity = 0.;
	float64 speedMin = 0.;
	float64 speedMax = 0.;
	float64 sway = 0.;
	float64 share = 0.;
};

constexpr Layer kLayers[] = {
	{ { 4, 5 }, 0.45, 14., 22., 4., 0.40 },
	{ { 6, 8 }, 0.70, 24., 34., 7., 0.35 },
	{ { 10, 12 }, 0.90, 36., 50., 10., 0.25 },
};
constexpr auto kLayerCount = int(std::size(kLayers));
constexpr auto kSpriteCount = kLayerCount * kSizesPerLayer * kRotations;

struct Sprites {
	std::array<std::vector<QImage>, 2> images;
	std::vector<int> sides;
	int scale = 0;
	int ratio = 0;
};

[[nodiscard]] int SpriteLayer(int sprite) {
	return sprite / (kSizesPerLayer * kRotations);
}

[[nodiscard]] int SpriteBaseSize(int sprite) {
	const auto layer = SpriteLayer(sprite);
	const auto size = (sprite / kRotations) % kSizesPerLayer;
	return kLayers[layer].sizes[size];
}

[[nodiscard]] float64 StrokeWidth(int size) {
	return std::max(size / 13., 0.8);
}

[[nodiscard]] int Padding(int size) {
	return int(std::ceil(StrokeWidth(size))) + 1;
}

[[nodiscard]] QImage RenderFlake(
		int base,
		float64 rotation,
		QColor color) {
	const auto ratio = style::DevicePixelRatio();
	const auto size = style::ConvertScale(base);
	const auto pad = Padding(size);
	const auto side = size + 2 * pad;
	auto result = QImage(
		QSize(side, side) * ratio,
		QImage::Format_ARGB32_Premultiplied);
	result.setDevicePixelRatio(ratio);
	result.fill(Qt::transparent);

	const auto radius = size / 2.;
	auto path = QPainterPath();
	for (auto i = 0; i != 6; ++i) {
		const auto angle = i * M_PI / 3.;
		const auto dx = std::cos(angle);
		const auto dy = std::sin(angle);
		path.moveTo(0., 0.);
		path.lineTo(dx * radius, dy * radius);
		if (base < kBranchesFrom) {
			continue;
		}
		const auto at = radius * 0.6;
		const auto length = radius * 0.3;
		for (const auto direction : { -1., 1. }) {
			const auto branch = angle + direction * M_PI / 3.;
			path.moveTo(dx * at, dy * at);
			path.lineTo(
				dx * at + std::cos(branch) * length,
				dy * at + std::sin(branch) * length);
		}
	}

	auto p = QPainter(&result);
	auto hq = PainterHighQualityEnabler(p);
	p.translate(side / 2., side / 2.);
	p.rotate(rotation);
	const auto width = StrokeWidth(size);
	auto glow = color;
	glow.setAlphaF(color.alphaF() * 0.25);
	p.strokePath(path, QPen(glow, width * 2., Qt::SolidLine, Qt::RoundCap));
	p.strokePath(path, QPen(color, width, Qt::SolidLine, Qt::RoundCap));
	return result;
}

Sprites &CachedSprites() {
	static auto result = Sprites();
	const auto scale = style::Scale();
	const auto ratio = style::DevicePixelRatio();
	if (result.scale != scale || result.ratio != ratio) {
		result = Sprites{ .scale = scale, .ratio = ratio };
		result.sides.reserve(kSpriteCount);
		for (auto i = 0; i != kSpriteCount; ++i) {
			const auto size = style::ConvertScale(SpriteBaseSize(i));
			result.sides.push_back(size + 2 * Padding(size));
		}
	}
	return result;
}

const std::vector<QImage> &SpriteImages(bool dark) {
	auto &sprites = CachedSprites();
	auto &images = sprites.images[dark ? 1 : 0];
	if (images.empty()) {
		images.reserve(kSpriteCount);
		for (auto i = 0; i != kSpriteCount; ++i) {
			auto color = dark ? QColor(255, 255, 255) : QColor(135, 160, 192);
			const auto opacity = kLayers[SpriteLayer(i)].opacity;
			color.setAlphaF(dark ? opacity : std::min(opacity * 1.3, 1.));
			const auto rotation = (i % kRotations) * 60. / kRotations;
			images.push_back(RenderFlake(SpriteBaseSize(i), rotation, color));
		}
	}
	return images;
}

[[nodiscard]] bool IsDarkColor(QColor color) {
	return (color.red() * 299 + color.green() * 587 + color.blue() * 114)
		< 128 * 1000;
}

[[nodiscard]] std::optional<bool> IsDarkBackground(
		const Ui::ChatThemeBackground &background) {
	if (background.colorForFill) {
		return IsDarkColor(*background.colorForFill);
	} else if (background.isPattern && background.patternOpacity < 0.) {
		return true;
	} else if (!background.colors.empty()) {
		return IsDarkColor(Ui::CountAverageColor(background.colors));
	} else if (!background.prepared.isNull()) {
		return IsDarkColor(Ui::CountAverageColor(background.prepared));
	}
	return std::nullopt;
}

[[nodiscard]] bool SavingPower() {
	return PowerSaving::On(PowerSaving::kChatBackground)
		|| PowerSaving::On(PowerSaving::kAnimations);
}

class Snow final {
public:
	Snow(
		not_null<Ui::RpWidget*> widget,
		Fn<QRect()> area,
		Fn<Ui::ChatTheme*()> theme);
	~Snow();

	void paint(QRect clip);

private:
	struct Flake {
		float64 x = 0.;
		float64 y = 0.;
		float64 speed = 0.;
		float64 sway = 0.;
		float64 swaySpeed = 0.;
		float64 phase = 0.;
		int sprite = 0;
		QRect rect;
	};

	[[nodiscard]] bool canRun() const;
	[[nodiscard]] bool darkBackground();
	[[nodiscard]] float64 random(float64 from, float64 till);
	[[nodiscard]] QRect flakeRect(const Flake &flake, QRect area) const;
	void reset(QRect area);
	void respawn(Flake &flake, QRect area, bool anywhere);
	void tick();

	const not_null<Ui::RpWidget*> _widget;
	const Fn<QRect()> _area;
	const Fn<Ui::ChatTheme*()> _theme;
	std::vector<Flake> _flakes;
	std::mt19937 _random;
	base::Timer _timer;
	QRect _lastArea;
	crl::time _lastTick = 0;
	float64 _time = 0.;
	Ui::ChatTheme *_darkTheme = nullptr;
	QString _darkKey;
	qint64 _darkImage = 0;
	std::vector<QColor> _darkColors;
	bool _dark = false;
	rpl::lifetime _lifetime;

};

base::flat_map<not_null<QWidget*>, not_null<Snow*>> Active;

Snow::Snow(
	not_null<Ui::RpWidget*> widget,
	Fn<QRect()> area,
	Fn<Ui::ChatTheme*()> theme)
: _widget(widget)
, _area(std::move(area))
, _theme(std::move(theme))
, _random(base::RandomValue<uint32>())
, _timer([=] { tick(); }) {
	Active.emplace(_widget, this);
	PowerSaving::Changes() | rpl::on_next([=] {
		_widget->update(_area());
	}, _lifetime);
}

Snow::~Snow() {
	Active.remove(_widget);
}

bool Snow::canRun() const {
	if (SavingPower() || !_widget->isVisible()) {
		return false;
	}
	const auto handle = _widget->window()->windowHandle();
	return handle
		&& handle->isExposed()
		&& !(handle->windowStates() & Qt::WindowMinimized);
}

bool Snow::darkBackground() {
	const auto theme = _theme ? _theme() : nullptr;
	if (!theme) {
		return Window::Theme::IsNightMode();
	}
	const auto &background = theme->background();
	const auto image = background.prepared.cacheKey();
	if (_darkTheme == theme
		&& _darkKey == background.key
		&& _darkImage == image
		&& _darkColors == background.colors) {
		return _dark;
	}
	const auto dark = IsDarkBackground(background);
	if (!dark) {
		return Window::Theme::IsNightMode();
	}
	_darkTheme = theme;
	_darkKey = background.key;
	_darkImage = image;
	_darkColors = background.colors;
	_dark = *dark;
	return _dark;
}

float64 Snow::random(float64 from, float64 till) {
	return std::uniform_real_distribution<float64>(from, till)(_random);
}

QRect Snow::flakeRect(const Flake &flake, QRect area) const {
	const auto side = CachedSprites().sides[flake.sprite];
	const auto x = flake.x * area.width()
		+ std::sin(flake.phase + _time * flake.swaySpeed) * flake.sway;
	return QRect(
		area.x() + int(std::floor(x - side / 2.)),
		area.y() + int(std::floor(flake.y - side / 2.)),
		side,
		side);
}

void Snow::respawn(Flake &flake, QRect area, bool anywhere) {
	const auto &layer = kLayers[SpriteLayer(flake.sprite)];
	const auto scale = style::Scale() / 100.;
	const auto side = CachedSprites().sides[flake.sprite];
	flake.x = random(0., 1.);
	flake.y = anywhere ? random(-side, area.height() + side) : -side;
	flake.speed = random(layer.speedMin, layer.speedMax) * scale;
	flake.sway = layer.sway * random(0.6, 1.2) * scale;
	flake.swaySpeed = random(0.5, 1.1);
	flake.phase = random(0., 2 * M_PI);
}

void Snow::reset(QRect area) {
	const auto step = style::ConvertScale(kAreaPerFlake);
	const auto count = std::clamp(
		(area.width() * area.height()) / (step * step),
		kMinFlakes,
		kMaxFlakes);
	if (int(_flakes.size()) != count) {
		_flakes.resize(count);
		auto index = 0;
		for (auto layer = 0; layer != kLayerCount; ++layer) {
			const auto till = (layer + 1 == kLayerCount)
				? count
				: index + int(std::round(count * kLayers[layer].share));
			for (; index < std::min(till, count); ++index) {
				const auto size = int(random(0., kSizesPerLayer))
					% kSizesPerLayer;
				const auto rotation = int(random(0., kRotations))
					% kRotations;
				auto &flake = _flakes[index];
				flake.sprite = (layer * kSizesPerLayer + size) * kRotations
					+ rotation;
				respawn(flake, area, true);
			}
		}
	}
	for (auto &flake : _flakes) {
		if (flake.y > area.height() + flake.rect.height()) {
			respawn(flake, area, true);
		}
		flake.rect = flakeRect(flake, area);
	}
	_lastArea = area;
}

void Snow::tick() {
	const auto area = _area();
	if (!canRun() || area.isEmpty()) {
		_timer.cancel();
		return;
	}
	const auto now = crl::now();
	const auto step = std::min(now - _lastTick, kMaxStep) / 1000.;
	_lastTick = now;
	_time += step;
	if (area != _lastArea) {
		reset(area);
		_widget->update(area);
		return;
	}
	const auto &sides = CachedSprites().sides;
	for (auto &flake : _flakes) {
		const auto side = sides[flake.sprite];
		flake.y += flake.speed * step;
		if (flake.y - side / 2. > area.height()) {
			respawn(flake, area, false);
		}
		const auto was = flake.rect;
		flake.rect = flakeRect(flake, area);
		if (flake.rect != was) {
			_widget->update(was.united(flake.rect));
		}
	}
}

void Snow::paint(QRect clip) {
	if (SavingPower()) {
		return;
	}
	const auto area = _area();
	if (area.isEmpty()) {
		return;
	}
	if (!_timer.isActive() && canRun()) {
		_lastTick = crl::now();
		_timer.callEach(kFrameDelay);
	}
	if (area != _lastArea) {
		reset(area);
	}
	const auto visible = clip.intersected(area);
	if (visible.isEmpty()) {
		return;
	}
	const auto &images = SpriteImages(darkBackground());
	auto p = QPainter(_widget);
	p.setClipRect(visible);
	for (const auto &flake : _flakes) {
		if (flake.rect.intersects(visible)) {
			p.drawImage(flake.rect.topLeft(), images[flake.sprite]);
		}
	}
}

} // namespace

void SetupSnow(SnowDescriptor &&descriptor) {
	const auto widget = descriptor.widget;
	const auto area = std::move(descriptor.area);
	const auto theme = std::move(descriptor.theme);
	const auto state = widget->lifetime().make_state<std::unique_ptr<Snow>>();
	SnowValue() | rpl::on_next([=](bool on) {
		if (on == (*state != nullptr)) {
			return;
		}
		*state = on ? std::make_unique<Snow>(widget, area, theme) : nullptr;
		widget->update(area());
	}, widget->lifetime());
}

void PaintSnow(not_null<QWidget*> widget, QRect clip) {
	if (Active.empty()) {
		return;
	}
	const auto i = Active.find(widget);
	if (i != end(Active)) {
		i->second->paint(clip);
	}
}

bool SnowShown(not_null<QWidget*> widget) {
	return Active.contains(widget);
}

} // namespace Tele
