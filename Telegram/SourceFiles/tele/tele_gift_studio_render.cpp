#include "tele/tele_gift_studio_render.h"

#include "data/data_star_gift.h"
#include "lang/lang_keys.h"
#include "lang/lang_tag.h"
#include "lottie/details/lottie_instance.h"
#include "lottie/lottie_common.h"
#include "tele/tele_lowercase.h"
#include "ui/effects/animation_value.h"
#include "ui/emoji_config.h"
#include "ui/painter.h"
#include "ui/top_background_gradient.h"
#include "styles/style_chat.h"
#include "styles/style_credits.h"
#include "styles/style_layers.h"

#include <QtGui/QPaintEngine>

#include <climits>

namespace Tele::GiftStudio {
namespace {

constexpr auto kMaxFrames = 1200;
constexpr auto kMaxSide = 4096;
constexpr auto kMaxRings = 400;
constexpr auto kMaxTimeline = 4000;
constexpr auto kRingStart = 0.5;
constexpr auto kRingStep = 0.17;
constexpr auto kRingRatio = 0.6;
constexpr auto kRingSpacing = 0.16;
constexpr auto kDenseStart = 0.33;
constexpr auto kSmall = 0.7;
constexpr auto kLarge = 0.85;
constexpr auto kFaded = 0.2;
constexpr auto kOpaque = 0.3;
constexpr auto kTileSmall = 0.45;
constexpr auto kTileLarge = 0.55;
constexpr auto kButtonAlpha = 0.75;
constexpr auto kTileCanvas = 256;
constexpr auto kStickerCanvas = 512;

struct Metrics {
	float64 width = 0.;
	float64 height = 0.;
	float64 modelSide = 0.;
	float64 modelTop = 0.;
	float64 subtitleTop = 0.;
	float64 bottom = 0.;
	float64 symbol = 0.;
};

[[nodiscard]] float64 SymbolSide() {
	return Ui::Emoji::GetSizeLarge() / float64(style::DevicePixelRatio());
}

[[nodiscard]] Metrics Reference() {
	const auto bottom = float64(st::uniqueGiftBottom);
	const auto subtitleTop = float64(st::uniqueGiftSubtitleTop);
	return {
		.width = float64(st::boxWideWidth),
		.height = (subtitleTop
			+ st::uniqueGiftSubtitle.style.font->height
			+ bottom),
		.modelSide = float64(st::creditsHistoryEntryStarGiftSize),
		.modelTop = float64(st::uniqueGiftModelTop),
		.subtitleTop = subtitleTop,
		.bottom = bottom,
		.symbol = SymbolSide(),
	};
}

struct CardMetrics {
	float64 width = 0.;
	float64 height = 0.;
	float64 radius = 0.;
	QRectF sticker;
	float64 titleTop = -1.;
	float64 textTop = -1.;
	float64 tableTop = 0.;
	int rows = 0;
	float64 rowHeight = 0.;
	QRectF button;
};

[[nodiscard]] QString CardHeadline(const Texts &texts, const Options &o) {
	if (!o.text.subtitle) {
		return QString();
	}
	return o.text.customSubtitle.isEmpty()
		? tr::lng_action_gift_self_subtitle(tr::now)
		: o.text.customSubtitle;
}

[[nodiscard]] const QString &Renamed(
		const QString &custom,
		const QString &real) {
	return custom.isEmpty() ? real : custom;
}

[[nodiscard]] QString CardName(const Texts &texts, const Options &o) {
	auto parts = QStringList();
	if (o.text.title && !texts.title.isEmpty()) {
		parts.push_back(texts.title);
	}
	if (o.text.number && !texts.number.isEmpty()) {
		parts.push_back(texts.number);
	}
	return parts.join(' ');
}

[[nodiscard]] CardMetrics ComputeCard(
		const Texts &texts,
		const Options &options) {
	auto result = CardMetrics();
	result.width = st::chatUniqueGiftMaxWidth;
	result.radius = st::msgServiceGiftBoxRadius - st::chatUniqueGiftBorder;
	const auto sticker = st::chatUniqueStickerPadding;
	const auto side = float64(st::chatIntroStickerSize);
	result.sticker = QRectF(
		(result.width - side) / 2.,
		sticker.top(),
		side,
		side);
	auto top = sticker.top() + side + sticker.bottom();
	if (!CardHeadline(texts, options).isEmpty()) {
		top += st::chatUniqueTitlePadding.top();
		result.titleTop = top;
		top += st::chatUniqueTitle.font->height
			+ st::chatUniqueTitlePadding.bottom();
	}
	const auto text = st::chatUniqueTextPadding;
	if (!CardName(texts, options).isEmpty()) {
		top += text.top();
		result.textTop = top;
		top += st::chatUniqueTextStyle.font->height + text.bottom();
	}
	result.rows = (texts.rarity.isEmpty() || !options.text.rarity) ? 3 : 4;
	result.rowHeight = st::normalFont->height + st::chatUniqueRowSkip;
	top += text.top();
	result.tableTop = top;
	top += result.rows * result.rowHeight
		- st::chatUniqueRowSkip
		+ text.bottom();
	const auto button = st::chatUniqueButtonPadding;
	const auto label = tr::lng_sticker_premium_view(tr::now);
	const auto buttonWidth = st::semiboldFont->width(label)
		+ st::msgServiceGiftBoxButtonHeight
		+ st::msgServiceGiftBoxButtonPadding.left()
		+ st::msgServiceGiftBoxButtonPadding.right();
	top += button.top();
	result.button = QRectF(
		(result.width - buttonWidth) / 2.,
		top,
		buttonWidth,
		st::msgServiceGiftBoxButtonHeight);
	top += st::msgServiceGiftBoxButtonHeight + button.bottom();
	result.height = top;
	return result;
}

[[nodiscard]] std::unique_ptr<Lottie::Instance> MakeInstance(
		const QByteArray &json) {
	if (json.isEmpty()) {
		return nullptr;
	}
	auto result = Lottie::Instance::Create(Lottie::ReadUtf8(json), nullptr);
	if (!result) {
		return nullptr;
	}
	const auto size = result->size();
	const auto count = result->framesCount();
	if (size.isEmpty()
		|| size.width() > kMaxSide
		|| size.height() > kMaxSide
		|| count <= 0
		|| count > kMaxFrames
		|| result->frameRate() <= 0.) {
		return nullptr;
	}
	return result;
}

[[nodiscard]] float64 EllipsePerimeter(float64 a, float64 b) {
	return M_PI * (3. * (a + b) - std::sqrt((3. * a + b) * (a + 3. * b)));
}

[[nodiscard]] bool InsideEllipse(QPointF point, float64 a, float64 b) {
	if (a <= 0. || b <= 0.) {
		return false;
	}
	const auto x = point.x() / a;
	const auto y = point.y() / b;
	return (x * x + y * y) < 1.;
}

struct RingArgs {
	QPointF center;
	float64 start = 0.;
	float64 step = 0.;
	float64 spacing = 0.;
	float64 ratio = kRingRatio;
	float64 symbol = 0.;
	QRectF visible;
	std::optional<QRectF> exclude;
};

template <typename Add>
void GenerateRings(const RingArgs &args, Add &&add) {
	const auto corners = std::array{
		args.visible.topLeft() - args.center,
		args.visible.topRight() - args.center,
		args.visible.bottomLeft() - args.center,
		args.visible.bottomRight() - args.center,
	};
	if (args.step <= 0. || args.spacing <= 0.) {
		return;
	}
	for (auto ring = 0; ring != kMaxRings; ++ring) {
		const auto a = args.start + args.step * ring;
		const auto b = a * args.ratio;
		const auto enclosed = ranges::all_of(corners, [&](QPointF corner) {
			return InsideEllipse(corner, a - args.symbol, b - args.symbol);
		});
		if (enclosed) {
			break;
		}
		const auto count = std::max(
			6,
			int(base::SafeRound(EllipsePerimeter(a, b) / args.spacing)));
		const auto step = 2. * M_PI / count;
		const auto shift = (ring % 2) ? (step / 2.) : 0.;
		for (auto i = 0; i != count; ++i) {
			const auto angle = shift + i * step;
			const auto position = args.center
				+ QPointF(a * std::cos(angle), b * std::sin(angle));
			if (!args.exclude || !args.exclude->contains(position)) {
				const auto large = (i % 2) != 0;
				add(
					position,
					large ? kLarge : kSmall,
					large ? kOpaque : kFaded);
			}
		}
	}
}

void ApplyGradient(Layout &result, const Options &options) {
	const auto &background = options.background;
	const auto content = result.content;
	if (background.kind != BackgroundKind::Custom || !background.linear) {
		return;
	}
	const auto angle = background.angle * M_PI / 180.;
	const auto dx = std::cos(angle);
	const auto dy = std::sin(angle);
	const auto half = (std::abs(content.width() * dx)
		+ std::abs(content.height() * dy)) / 2.;
	const auto center = content.center();
	result.gradientFrom = center - QPointF(dx, dy) * half;
	result.gradientTill = center + QPointF(dx, dy) * half;
}

[[nodiscard]] Layout ComputeCover(QSizeF size, const Options &options) {
	const auto r = Reference();
	auto result = Layout();
	const auto width = size.width();
	const auto height = size.height();
	const auto unit = std::min(width, height) / r.height;
	const auto scene = unit * std::clamp(options.zoom, 0.1, 10.);
	const auto middle = (r.modelTop + r.height - r.bottom) / 2.;
	const auto origin = QPointF(
		width / 2. - scene * r.width / 2.,
		height / 2. - scene * middle);
	const auto map = [&](QPointF point) {
		return origin + point * scene;
	};
	const auto modelCenter = QPointF(
		r.width / 2.,
		r.modelTop + r.modelSide / 2.);
	const auto modelSide = r.modelSide
		* std::clamp(options.modelScale, 0.1, 10.)
		* scene;
	const auto center = map(modelCenter);

	result.design = QSizeF(r.width, r.height);
	result.unit = unit;
	result.scene = scene;
	result.origin = origin;
	result.content = QRectF(QPointF(), size);
	result.model = QRectF(
		center.x() - modelSide / 2.,
		center.y() - modelSide / 2.,
		modelSide,
		modelSide);
	result.gradientCenter = QPointF(width / 2., height / 2.);
	result.gradientRadius = unit * r.height / 2.;
	result.radius = options.rounded ? (st::boxRadius * unit) : 0.;
	result.textWidth = width / scene - 2. * r.bottom;

	const auto visible = QRectF(
		-origin.x() / scene,
		-origin.y() / scene,
		width / scene,
		height / scene);
	const auto opacity = options.patternOpacity;
	const auto add = [&](QPointF position, float64 scale, float64 alpha) {
		const auto side = r.symbol * scale;
		const auto rect = QRectF(
			position.x() - side / 2.,
			position.y() - side / 2.,
			side,
			side);
		if (rect.intersects(visible)) {
			result.points.push_back({
				.center = map(position),
				.side = side * scene,
				.opacity = std::min(alpha * opacity, 1.),
			});
		}
	};
	const auto density = std::clamp(options.patternDensity, 0.25, 4.);
	if (std::abs(density - 1.) < 0.01) {
		for (const auto &point : Ui::PatternBgPoints()) {
			add(
				QPointF(
					int(point.position.x() * r.width),
					int(point.position.y() * r.subtitleTop)),
				point.scale,
				point.opacity);
		}
		const auto cover = QRectF(0., 0., r.width, r.height);
		if (!cover.contains(visible)) {
			GenerateRings({
				.center = modelCenter,
				.start = r.width * kRingStart,
				.step = r.width * kRingStep,
				.spacing = r.width * kRingSpacing,
				.symbol = r.symbol,
				.visible = visible,
				.exclude = cover,
			}, add);
		}
	} else {
		GenerateRings({
			.center = modelCenter,
			.start = r.width * kDenseStart,
			.step = r.width * kRingStep / density,
			.spacing = r.width * kRingSpacing / density,
			.symbol = r.symbol,
			.visible = visible,
		}, add);
	}
	return result;
}

[[nodiscard]] Layout ComputeBoxed(
		QSizeF size,
		const Options &options,
		QSizeF design,
		float64 radius,
		QRectF modelSlot,
		const std::vector<Ui::PatternPoint> &points,
		QRectF pattern,
		float64 gradientRadius) {
	auto result = Layout();
	const auto unit = std::min(
		size.width() / design.width(),
		size.height() / design.height());
	const auto content = QRectF(
		(size.width() - design.width() * unit) / 2.,
		(size.height() - design.height() * unit) / 2.,
		design.width() * unit,
		design.height() * unit);
	const auto zoom = std::clamp(options.zoom, 0.1, 10.);
	const auto pivot = modelSlot.center();
	const auto map = [&](QPointF point) {
		return content.topLeft() + point * unit;
	};
	const auto zoomed = [&](QPointF point) {
		return map(pivot + (point - pivot) * zoom);
	};
	const auto modelSide = modelSlot.width()
		* std::clamp(options.modelScale, 0.1, 10.)
		* zoom
		* unit;
	const auto center = map(pivot);

	result.design = design;
	result.unit = unit;
	result.scene = unit;
	result.origin = content.topLeft();
	result.content = content;
	result.radius = radius * unit;
	result.model = QRectF(
		center.x() - modelSide / 2.,
		center.y() - modelSide / 2.,
		modelSide,
		modelSide);
	result.gradientCenter = content.center();
	result.gradientRadius = gradientRadius * unit;
	result.textWidth = design.width();

	const auto symbol = SymbolSide();
	const auto opacity = options.patternOpacity;
	const auto visible = QRectF(
		pivot.x() - (pivot.x() / zoom),
		pivot.y() - (pivot.y() / zoom),
		design.width() / zoom,
		design.height() / zoom);
	const auto add = [&](QPointF position, float64 scale, float64 alpha) {
		const auto side = symbol * scale;
		const auto rect = QRectF(
			position.x() - side / 2.,
			position.y() - side / 2.,
			side,
			side);
		if (rect.intersects(visible)) {
			result.points.push_back({
				.center = zoomed(position),
				.side = side * zoom * unit,
				.opacity = std::min(alpha * opacity, 1.),
			});
		}
	};
	const auto density = std::clamp(options.patternDensity, 0.25, 4.);
	if (std::abs(density - 1.) < 0.01) {
		for (const auto &point : points) {
			add(
				QPointF(
					pattern.x() + int(point.position.x() * pattern.width()),
					pattern.y() + int(point.position.y() * pattern.height())),
				point.scale,
				point.opacity);
		}
	} else {
		const auto base = design.width();
		GenerateRings({
			.center = pivot,
			.start = modelSlot.width() * 0.75,
			.step = base * kRingStep / density,
			.spacing = base * kRingSpacing / density,
			.ratio = 0.8,
			.symbol = symbol,
			.visible = visible,
		}, add);
	}
	return result;
}

[[nodiscard]] Layout ComputeSticker(QSizeF size, const Options &options) {
	auto result = Layout();
	const auto design = float64(st::creditsHistoryEntryStarGiftSize);
	const auto unit = std::min(size.width(), size.height()) / design;
	const auto side = design
		* unit
		* std::clamp(options.zoom, 0.1, 10.)
		* std::clamp(options.modelScale, 0.1, 10.);
	result.design = QSizeF(design, design);
	result.unit = unit;
	result.scene = unit;
	result.content = QRectF(QPointF(), size);
	result.model = QRectF(
		(size.width() - side) / 2.,
		(size.height() - side) / 2.,
		side,
		side);
	return result;
}

void PaintRotatedBadge(
		QPainter &p,
		QRectF content,
		const QString &text,
		const style::font &font,
		QMargins padding,
		QColor bg1,
		QColor bg2,
		QColor fg) {
	if (text.isEmpty()) {
		return;
	}
	const auto twidth = font->width(text) + padding.left() + padding.right();
	const auto skip = std::ceil(twidth / M_SQRT2);
	const auto size = twidth + font->height * 2.;
	const auto height = padding.top() + font->height + padding.bottom();
	p.save();
	auto clip = QPainterPath();
	clip.addRect(content);
	p.setClipPath(clip, Qt::IntersectClip);
	p.translate(content.x() + content.width() - size, content.y());
	p.translate(size - skip, padding.top());
	p.rotate(45.);
	const auto rect = QRectF(-5. * twidth, 0., twidth * 12., height);
	p.setPen(Qt::NoPen);
	p.setBrush(bg1);
	p.drawRect(rect);
	if (bg2.alpha() > 0) {
		p.setOpacity(0.5);
		p.setBrush(bg2);
		p.drawRect(rect);
		p.setOpacity(1.);
	}
	p.setFont(font->f);
	p.setPen(fg);
	p.drawText(
		QPointF(padding.left(), padding.top() + font->ascent),
		text);
	p.restore();
}

class VectorEngine final : public QPaintEngine {
public:
	VectorEngine() : QPaintEngine(QPaintEngine::AllFeatures) {
	}

	bool begin(QPaintDevice *device) override {
		return true;
	}
	bool end() override {
		return true;
	}
	Type type() const override {
		return QPaintEngine::User;
	}
	void updateState(const QPaintEngineState &state) override;
	void drawPath(const QPainterPath &path) override;
	void drawPolygon(
		const QPointF *points,
		int count,
		PolygonDrawMode mode) override;
	void drawRects(const QRectF *rects, int count) override;
	void drawTextItem(const QPointF &point, const QTextItem &item) override;
	void drawPixmap(
		const QRectF &target,
		const QPixmap &pixmap,
		const QRectF &source) override {
	}

	[[nodiscard]] std::vector<VectorShape> take() {
		return base::take(_shapes);
	}

private:
	void add(QPainterPath path, QColor color);
	void clip(const QPainterPath &path, Qt::ClipOperation operation);

	std::vector<VectorShape> _shapes;
	QTransform _transform;
	QBrush _brush;
	QPen _pen;
	qreal _opacity = 1.;
	QPainterPath _clip;
	bool _clipped = false;
	bool _clipEnabled = true;

};

void VectorEngine::updateState(const QPaintEngineState &state) {
	const auto flags = state.state();
	if (flags & QPaintEngine::DirtyTransform) {
		_transform = state.transform();
	}
	if (flags & QPaintEngine::DirtyBrush) {
		_brush = state.brush();
	}
	if (flags & QPaintEngine::DirtyPen) {
		_pen = state.pen();
	}
	if (flags & QPaintEngine::DirtyOpacity) {
		_opacity = state.opacity();
	}
	if (flags & QPaintEngine::DirtyClipPath) {
		clip(state.clipPath(), state.clipOperation());
	}
	if (flags & QPaintEngine::DirtyClipRegion) {
		auto path = QPainterPath();
		path.addRegion(state.clipRegion());
		clip(path, state.clipOperation());
	}
	if (flags & QPaintEngine::DirtyClipEnabled) {
		_clipEnabled = state.isClipEnabled();
	}
}

void VectorEngine::clip(
		const QPainterPath &path,
		Qt::ClipOperation operation) {
	const auto mapped = _transform.map(path);
	if (operation == Qt::NoClip) {
		_clipped = false;
		_clip = QPainterPath();
	} else if (operation == Qt::IntersectClip && _clipped) {
		_clip = _clip.intersected(mapped);
	} else {
		_clip = mapped;
		_clipped = true;
	}
	_clipEnabled = true;
}

void VectorEngine::add(QPainterPath path, QColor color) {
	color.setAlphaF(color.alphaF() * _opacity);
	if (!color.alpha() || path.isEmpty()) {
		return;
	}
	if (_clipped && _clipEnabled) {
		if (!_clip.intersects(path.boundingRect())) {
			return;
		} else if (!_clip.contains(path.boundingRect())) {
			path = path.intersected(_clip);
		}
	}
	_shapes.push_back({ std::move(path), color });
}

void VectorEngine::drawPath(const QPainterPath &path) {
	if (_brush.style() != Qt::NoBrush) {
		add(_transform.map(path), _brush.color());
	}
}

void VectorEngine::drawPolygon(
		const QPointF *points,
		int count,
		PolygonDrawMode mode) {
	if (mode == PolylineMode || count < 3) {
		return;
	}
	auto path = QPainterPath();
	auto polygon = QPolygonF();
	polygon.reserve(count);
	for (auto i = 0; i != count; ++i) {
		polygon.push_back(points[i]);
	}
	path.addPolygon(polygon);
	path.closeSubpath();
	drawPath(path);
}

void VectorEngine::drawRects(const QRectF *rects, int count) {
	auto path = QPainterPath();
	for (auto i = 0; i != count; ++i) {
		path.addRect(rects[i]);
	}
	drawPath(path);
}

void VectorEngine::drawTextItem(const QPointF &point, const QTextItem &item) {
	auto path = QPainterPath();
	path.setFillRule(Qt::WindingFill);
	path.addText(point, item.font(), item.text());
	add(_transform.map(path), _pen.color());
}

class VectorDevice final : public QPaintDevice {
public:
	explicit VectorDevice(QSize size) : _size(size) {
	}

	QPaintEngine *paintEngine() const override {
		return &_engine;
	}
	[[nodiscard]] std::vector<VectorShape> take() {
		return _engine.take();
	}

protected:
	int metric(PaintDeviceMetric metric) const override {
		switch (metric) {
		case PdmWidth: return _size.width();
		case PdmHeight: return _size.height();
		case PdmWidthMM: return _size.width() * 254 / 960;
		case PdmHeightMM: return _size.height() * 254 / 960;
		case PdmNumColors: return INT_MAX;
		case PdmDepth: return 32;
		case PdmDpiX:
		case PdmDpiY:
		case PdmPhysicalDpiX:
		case PdmPhysicalDpiY: return 96;
		case PdmDevicePixelRatio: return 1;
		case PdmDevicePixelRatioScaled:
			return int(QPaintDevice::devicePixelRatioFScale());
		}
		return 0;
	}

private:
	QSize _size;
	mutable VectorEngine _engine;

};

} // namespace

Layout ComputeLayout(
		QSizeF size,
		const Options &options,
		const Texts &texts) {
	if (size.isEmpty()) {
		return Layout();
	}
	auto result = Layout();
	switch (options.layout) {
	case LayoutKind::Cover:
		result = ComputeCover(size, options);
		break;
	case LayoutKind::Tile: {
		const auto side = float64(st::giftBoxGiftSmall);
		const auto sticker = st::giftBoxStickerSize;
		const auto slot = QRectF(
			(side - sticker.width()) / 2.,
			(side - sticker.height()) / 2.,
			sticker.width(),
			sticker.height());
		result = ComputeBoxed(
			size,
			options,
			QSizeF(side, side),
			st::giftBoxGiftRadius,
			slot,
			Ui::PatternBgPointsSmall(),
			QRectF(-side / 3., 0., side * 5. / 3., side),
			side / 2.);
	} break;
	case LayoutKind::Card: {
		const auto card = ComputeCard(texts, options);
		const auto shift = card.width / 12.;
		result = ComputeBoxed(
			size,
			options,
			QSizeF(card.width, card.height),
			card.radius,
			card.sticker,
			Ui::PatternBgPoints(),
			QRectF(
				-shift,
				-shift,
				card.width + 2. * shift,
				card.height + 2. * shift),
			card.height / 2.);
	} break;
	case LayoutKind::Sticker:
		result = ComputeSticker(size, options);
		break;
	}
	result.kind = options.layout;
	result.size = size;
	ApplyGradient(result, options);
	return result;
}

QSize DefaultCanvas(
		LayoutKind kind,
		int scale,
		const Texts &texts,
		const Options &options) {
	const auto factor = scale * 100. / style::Scale();
	const auto scaled = [&](QSizeF size) {
		return QSize(
			std::max(int(base::SafeRound(size.width() * factor)), 1),
			std::max(int(base::SafeRound(size.height() * factor)), 1));
	};
	switch (kind) {
	case LayoutKind::Cover: {
		const auto r = Reference();
		return scaled(QSizeF(r.width, r.height));
	}
	case LayoutKind::Tile:
		return QSize(kTileCanvas * scale, kTileCanvas * scale);
	case LayoutKind::Sticker:
		return QSize(kStickerCanvas * scale, kStickerCanvas * scale);
	case LayoutKind::Card: {
		const auto card = ComputeCard(texts, options);
		return scaled(QSizeF(card.width, card.height));
	}
	}
	return QSize(kStickerCanvas, kStickerCanvas);
}

QString RarityOdds(int modelPermille, int backdropPermille) {
	using Rarity = Data::UniqueGiftRarity;
	if (modelPermille < int(Rarity::Default)
		&& modelPermille >= int(Rarity::Legendary)) {
		return Data::UniqueGiftRarityText(Rarity(modelPermille));
	} else if (modelPermille <= 0 || backdropPermille <= 0) {
		return QString();
	}
	const auto odds = int64(base::SafeRound(
		1000000. / (int64(modelPermille) * backdropPermille)));
	return Lower(u"1 in %1"_q).arg(Lang::FormatCountDecimal(odds));
}

QString RarityChance(int modelPermille, int backdropPermille) {
	if (modelPermille <= 0 || backdropPermille <= 0) {
		return QString();
	}
	const auto percent = modelPermille * backdropPermille / 10000.;
	const auto decimals = (percent >= 1.)
		? 2
		: std::clamp(int(std::ceil(-std::log10(percent))) + 1, 2, 12);
	auto result = QString::number(percent, 'f', decimals);
	while (result.endsWith('0')) {
		result.chop(1);
	}
	if (result.endsWith('.')) {
		result.chop(1);
	}
	return result + '%';
}

QColor BackgroundEdge(const Options &options, const Colors &colors) {
	switch (options.background.kind) {
	case BackgroundKind::Backdrop: return colors.edge;
	case BackgroundKind::Custom: return options.background.second;
	case BackgroundKind::Transparent: return QColor(0, 0, 0, 0);
	}
	return colors.edge;
}

void CutRect(QImage &image, QRectF rect, float64 radius) {
	if (image.isNull()) {
		return;
	}
	const auto full = QRectF(
		QPointF(),
		QSizeF(image.size()) / image.devicePixelRatio());
	if (rect.contains(full) && radius <= 0.) {
		return;
	}
	auto outer = QPainterPath();
	outer.addRect(full);
	auto inner = QPainterPath();
	inner.addRoundedRect(rect, radius, radius);
	auto p = QPainter(&image);
	auto hq = PainterHighQualityEnabler(p);
	p.setCompositionMode(QPainter::CompositionMode_DestinationOut);
	p.fillPath(outer.subtracted(inner), QColor(0, 0, 0));
}

void CutCorners(QImage &image, float64 radius) {
	if (radius <= 0. || image.isNull()) {
		return;
	}
	CutRect(
		image,
		QRectF(QPointF(), QSizeF(image.size()) / image.devicePixelRatio()),
		radius);
}

std::vector<int> MakeTimeline(
		int frames,
		float64 fps,
		const Motion &motion,
		float64 outputFps) {
	if (frames <= 0 || fps <= 0. || outputFps <= 0.) {
		return {};
	}
	const auto from = std::clamp(motion.from, 0, frames - 1);
	const auto till = (motion.till < 0)
		? (frames - 1)
		: std::clamp(motion.till, from, frames - 1);
	const auto length = till - from + 1;
	const auto path = (motion.pingPong && length > 1)
		? (2 * length - 2)
		: length;
	const auto step = fps * std::clamp(motion.speed, 0.05, 20.) / outputFps;
	const auto count = std::clamp(
		int(base::SafeRound(path / step)),
		1,
		kMaxTimeline);
	auto result = std::vector<int>();
	result.reserve(count);
	for (auto i = 0; i != count; ++i) {
		const auto position = int(i * step) % path;
		result.push_back((position < length)
			? (from + position)
			: (from + path - position));
	}
	return result;
}

Renderer::Renderer() = default;

Renderer::~Renderer() = default;

void Renderer::setModel(const QByteArray &json) {
	_model = MakeInstance(json);
	_modelJson = _model ? json : QByteArray();
	_frameIndex = -1;
	refreshTimeline();
}

void Renderer::setSymbol(const QByteArray &json) {
	_symbol = MakeInstance(json);
	_symbolJson = _symbol ? json : QByteArray();
	_preview = {};
}

void Renderer::setColors(const Colors &colors) {
	_colors = colors;
	_hasColors = true;
	_preview = {};
}

void Renderer::setTexts(const Texts &texts) {
	_texts = texts;
	_preview = {};
}

void Renderer::setOptions(const Options &options) {
	_options = options;
	_preview = {};
}

void Renderer::setMotion(const Motion &motion) {
	_motion = motion;
	refreshTimeline();
}

void Renderer::refreshTimeline() {
	_timeline = _model
		? MakeTimeline(
			_model->framesCount(),
			_model->frameRate(),
			_motion,
			_model->frameRate())
		: std::vector<int>();
}

void Renderer::clear() {
	setModel(QByteArray());
	setSymbol(QByteArray());
	_hasColors = false;
}

bool Renderer::hasModel() const {
	return _model != nullptr;
}

bool Renderer::hasSymbol() const {
	return _symbol != nullptr;
}

bool Renderer::hasColors() const {
	return _hasColors;
}

int Renderer::modelFrames() const {
	return _model ? _model->framesCount() : 0;
}

float64 Renderer::frameRate() const {
	return _model ? _model->frameRate() : 0.;
}

int Renderer::framesCount() const {
	return int(_timeline.size());
}

const std::vector<int> &Renderer::timeline() const {
	return _timeline;
}

const QByteArray &Renderer::modelJson() const {
	return _modelJson;
}

const QByteArray &Renderer::symbolJson() const {
	return _symbolJson;
}

const Colors &Renderer::colors() const {
	return _colors;
}

const Texts &Renderer::texts() const {
	return _texts;
}

const Options &Renderer::options() const {
	return _options;
}

const Motion &Renderer::motion() const {
	return _motion;
}

int Renderer::modelIndex(int frame) const {
	if (_timeline.empty()) {
		return 0;
	}
	const auto count = int(_timeline.size());
	return _timeline[((frame % count) + count) % count];
}

void Renderer::paintBackground(QPainter &p, const Layout &layout) {
	const auto &background = _options.background;
	if (layout.kind == LayoutKind::Sticker
		|| background.kind == BackgroundKind::Transparent) {
		return;
	}
	auto hq = PainterHighQualityEnabler(p);
	const auto custom = (background.kind == BackgroundKind::Custom);
	const auto first = custom ? background.first : _colors.center;
	const auto second = custom ? background.second : _colors.edge;
	p.setPen(Qt::NoPen);
	if (custom && background.linear) {
		auto gradient = QLinearGradient(
			layout.gradientFrom,
			layout.gradientTill);
		gradient.setStops({ { 0., first }, { 1., second } });
		p.setBrush(gradient);
	} else {
		auto gradient = QRadialGradient(
			layout.gradientCenter,
			layout.gradientRadius);
		gradient.setStops({ { 0., first }, { 1., second } });
		p.setBrush(gradient);
	}
	p.drawRect(layout.content);
}

void Renderer::paintPattern(QPainter &p, const Layout &layout, int ratio) {
	if (!_symbol
		|| layout.kind == LayoutKind::Sticker
		|| _options.patternOpacity <= 0.) {
		return;
	}
	auto hq = PainterHighQualityEnabler(p);
	if (layout.kind != LayoutKind::Cover) {
		auto path = QPainterPath();
		path.addRoundedRect(layout.content, layout.radius, layout.radius);
		p.setClipPath(path);
	}
	auto images = base::flat_map<int, QImage>();
	for (const auto &point : layout.points) {
		const auto pixels = std::max(
			int(base::SafeRound(point.side * ratio)),
			1);
		auto &image = images[pixels];
		if (image.isNull()) {
			image = QImage(
				QSize(pixels, pixels),
				QImage::Format_ARGB32_Premultiplied);
			_symbol->renderToPrepared(image, 0);
			auto q = QPainter(&image);
			q.setCompositionMode(QPainter::CompositionMode_SourceIn);
			q.fillRect(QRect(QPoint(), image.size()), _colors.pattern);
		}
		const auto half = point.side / 2.;
		p.setOpacity(point.opacity);
		p.drawImage(
			QRectF(
				point.center.x() - half,
				point.center.y() - half,
				point.side,
				point.side),
			image);
	}
	p.setOpacity(1.);
	p.setClipping(false);
}

void Renderer::paintCoverTexts(QPainter &p, const Layout &layout) {
	const auto r = Reference();
	const auto &text = _options.text;
	const auto scale = std::clamp(text.scale, 0.25, 4.);
	const auto available = std::max(int(layout.textWidth / scale), 1);
	const auto &title = st::uniqueGiftTitle.style.font;
	const auto &number = st::uniqueGiftNumber.style.font;
	const auto &subtitle = st::uniqueGiftSubtitle.style.font;
	const auto middle = r.width / 2.;

	p.save();
	p.translate(layout.origin);
	p.scale(layout.scene, layout.scene);
	const auto titleSource = text.title ? _texts.title : QString();
	const auto numberSource = text.number ? _texts.number : QString();
	const auto numberText = number->elided(numberSource, available / 2);
	const auto numberWidth = numberText.isEmpty()
		? 0
		: number->width(numberText);
	const auto gap = (numberWidth && !titleSource.isEmpty())
		? st::normalFont->spacew
		: 0;
	const auto titleText = title->elided(
		titleSource,
		std::max(available - gap - numberWidth, 1));
	const auto titleWidth = titleText.isEmpty() ? 0 : title->width(titleText);
	if (titleWidth || numberWidth) {
		p.save();
		p.translate(middle, st::uniqueGiftTitleTop);
		p.scale(scale, scale);
		const auto left = -(titleWidth + gap + numberWidth) / 2.;
		if (titleWidth) {
			p.setFont(title->f);
			p.setPen(QColor(255, 255, 255));
			p.drawText(QPointF(left, title->ascent), titleText);
		}
		if (numberWidth) {
			p.setFont(number->f);
			p.setPen(_colors.text);
			p.drawText(
				QPointF(left + titleWidth + gap, title->ascent),
				numberText);
		}
		p.restore();
	}
	const auto subtitleSource = !text.subtitle
		? QString()
		: text.customSubtitle.isEmpty()
		? Renamed(text.customModel, _texts.subtitle)
		: text.customSubtitle;
	const auto subtitleText = subtitle->elided(subtitleSource, available);
	if (!subtitleText.isEmpty()) {
		p.save();
		p.translate(middle, r.subtitleTop);
		p.scale(scale, scale);
		p.setFont(subtitle->f);
		p.setPen(_colors.text);
		p.drawText(
			QPointF(-subtitle->width(subtitleText) / 2., subtitle->ascent),
			subtitleText);
		p.restore();
	}
	p.restore();
}

void Renderer::paintTileBadge(QPainter &p, const Layout &layout) {
	if (!_options.text.number || _texts.number.isEmpty()) {
		return;
	}
	auto hq = PainterHighQualityEnabler(p);
	p.save();
	auto path = QPainterPath();
	path.addRoundedRect(layout.content, layout.radius, layout.radius);
	p.setClipPath(path);
	p.translate(layout.content.topLeft());
	p.scale(layout.unit, layout.unit);
	PaintRotatedBadge(
		p,
		QRectF(QPointF(), layout.design),
		_texts.number,
		st::giftBoxGiftBadgeFont,
		st::chatUniqueGiftBadgePadding,
		_colors.edge,
		_colors.pattern,
		_colors.text);
	p.restore();
}

void Renderer::paintCardTexts(QPainter &p, const Layout &layout) {
	const auto card = ComputeCard(_texts, _options);
	const auto inner = card.width
		- st::chatUniqueTextPadding.left()
		- st::chatUniqueTextPadding.right();
	auto hq = PainterHighQualityEnabler(p);
	p.save();
	auto path = QPainterPath();
	path.addRoundedRect(layout.content, layout.radius, layout.radius);
	p.setClipPath(path);
	p.translate(layout.content.topLeft());
	p.scale(layout.unit, layout.unit);
	const auto white = QColor(255, 255, 255);
	const auto centered = [&](
			const style::font &font,
			const QString &text,
			float64 top,
			QColor color) {
		const auto elided = font->elided(text, int(inner));
		p.setFont(font->f);
		p.setPen(color);
		p.drawText(
			QPointF(
				(card.width - font->width(elided)) / 2.,
				top + font->ascent),
			elided);
	};
	if (card.titleTop >= 0.) {
		centered(
			st::chatUniqueTitle.font,
			CardHeadline(_texts, _options),
			card.titleTop,
			white);
	}
	if (card.textTop >= 0.) {
		centered(
			st::chatUniqueTextStyle.font->bold(),
			CardName(_texts, _options),
			card.textTop,
			_colors.text);
	}
	auto rows = std::vector<std::pair<QString, QString>>{
		{
			tr::lng_gift_unique_model(tr::now),
			Renamed(_options.text.customModel, _texts.model),
		},
		{
			tr::lng_gift_unique_symbol(tr::now),
			Renamed(_options.text.customSymbol, _texts.symbol),
		},
		{
			tr::lng_gift_unique_backdrop(tr::now),
			Renamed(_options.text.customBackdrop, _texts.backdrop),
		},
	};
	if (!_texts.rarity.isEmpty() && _options.text.rarity) {
		rows.emplace_back(Lower(u"Rarity"_q), _texts.rarity);
	}
	const auto &labelFont = st::chatUniqueTextStyle.font;
	const auto valueFont = labelFont->bold();
	auto maxLabel = 0;
	auto maxValue = 0;
	for (const auto &[label, value] : rows) {
		maxLabel = std::max(maxLabel, labelFont->width(label));
		maxValue = std::max(maxValue, valueFont->width(value));
	}
	const auto skip = st::chatUniqueTableSkip;
	const auto left = float64(st::chatUniqueTextPadding.left());
	const auto space = inner - skip;
	const auto valueLeft = (!maxLabel || !maxValue)
		? left
		: (left + (float64(maxLabel) * space) / (maxLabel + maxValue) + skip);
	const auto labelRight = valueLeft - skip;
	auto top = card.tableTop;
	for (const auto &[label, value] : rows) {
		const auto labelText = labelFont->elided(
			label,
			std::max(int(labelRight - left), 1));
		p.setFont(labelFont->f);
		p.setPen(_colors.text);
		p.drawText(
			QPointF(
				labelRight - labelFont->width(labelText),
				top + labelFont->ascent),
			labelText);
		const auto valueText = valueFont->elided(
			value,
			std::max(int(card.width - left - valueLeft), 1));
		p.setFont(valueFont->f);
		p.setPen(white);
		p.drawText(QPointF(valueLeft, top + valueFont->ascent), valueText);
		top += card.rowHeight;
	}
	const auto button = card.button;
	const auto radius = button.height() / 2.;
	p.setPen(Qt::NoPen);
	p.setBrush(anim::with_alpha(_colors.pattern, kButtonAlpha));
	p.drawRoundedRect(button, radius, radius);
	const auto label = tr::lng_sticker_premium_view(tr::now);
	const auto &font = st::semiboldFont;
	p.setFont(font->f);
	p.setPen(white);
	p.drawText(
		QPointF(
			button.x() + (button.width() - font->width(label)) / 2.,
			button.y() + (button.height() - font->height) / 2. + font->ascent),
		label);
	PaintRotatedBadge(
		p,
		QRectF(0., 0., card.width, card.height),
		tr::lng_gift_collectible_tag(tr::now),
		st::msgServiceGiftBoxBadgeFont,
		st::chatUniqueGiftBadgePadding,
		_colors.edge,
		_colors.pattern,
		_colors.text);
	p.restore();
}

void Renderer::paintTexts(QPainter &p, const Layout &layout) {
	switch (layout.kind) {
	case LayoutKind::Cover: paintCoverTexts(p, layout); break;
	case LayoutKind::Tile: paintTileBadge(p, layout); break;
	case LayoutKind::Card: paintCardTexts(p, layout); break;
	case LayoutKind::Sticker: break;
	}
}

Renderer::Layers Renderer::renderLayers(QSize size, int ratio, bool rounded) {
	auto options = _options;
	options.rounded = rounded;
	const auto layout = ComputeLayout(QSizeF(size), options, _texts);
	auto result = Layers();
	result.radius = layout.radius;
	result.clip = layout.content;
	result.base = QImage(size * ratio, QImage::Format_ARGB32_Premultiplied);
	result.base.setDevicePixelRatio(ratio);
	result.base.fill(Qt::transparent);
	{
		auto p = QPainter(&result.base);
		paintBackground(p, layout);
		paintPattern(p, layout, ratio);
	}
	CutRect(result.base, layout.content, layout.radius);
	result.overlay = QImage(
		size * ratio,
		QImage::Format_ARGB32_Premultiplied);
	result.overlay.setDevicePixelRatio(ratio);
	result.overlay.fill(Qt::transparent);
	{
		auto p = QPainter(&result.overlay);
		auto hq = PainterHighQualityEnabler(p);
		paintTexts(p, layout);
	}
	CutRect(result.overlay, layout.content, layout.radius);
	const auto model = layout.model;
	result.model = QRect(
		int(base::SafeRound(model.x() * ratio)),
		int(base::SafeRound(model.y() * ratio)),
		std::max(int(base::SafeRound(model.width() * ratio)), 1),
		std::max(int(base::SafeRound(model.height() * ratio)), 1));
	return result;
}

const QImage &Renderer::modelFrame(int frame, QSize size) {
	const auto index = modelIndex(frame);
	if (_frame.size() != size) {
		_frame = QImage(size, QImage::Format_ARGB32_Premultiplied);
		_frameIndex = -1;
	}
	if (_frameIndex != index) {
		_model->renderToPrepared(_frame, index);
		_frameIndex = index;
	}
	return _frame;
}

void Renderer::paint(QPainter &p, QSize size, int frame) {
	if (!_hasColors) {
		auto hq = PainterHighQualityEnabler(p);
		p.setPen(Qt::NoPen);
		p.setBrush(st::windowBgOver);
		p.drawRoundedRect(QRect(QPoint(), size), st::boxRadius, st::boxRadius);
		return;
	}
	const auto ratio = style::DevicePixelRatio();
	if (_preview.base.isNull() || _previewSize != size) {
		_preview = renderLayers(size, ratio, _options.rounded);
		_previewSize = size;
	}
	p.drawImage(0, 0, _preview.base);
	if (_model) {
		const auto rect = _preview.model;
		p.save();
		const auto clip = _preview.clip;
		if (_preview.radius > 0. || clip != QRectF(QPointF(), QSizeF(size))) {
			auto path = QPainterPath();
			path.addRoundedRect(clip, _preview.radius, _preview.radius);
			if (_options.layout != LayoutKind::Sticker) {
				p.setClipPath(path);
			}
		}
		p.drawImage(
			QRectF(
				rect.x() / float64(ratio),
				rect.y() / float64(ratio),
				rect.width() / float64(ratio),
				rect.height() / float64(ratio)),
			modelFrame(frame, rect.size()));
		p.restore();
	}
	p.drawImage(0, 0, _preview.overlay);
}

QImage Renderer::renderAt(QSize size, int frame) {
	if (!_hasColors || size.isEmpty()) {
		return QImage();
	}
	auto layers = renderLayers(size, 1, _options.rounded);
	auto result = std::move(layers.base);
	{
		auto p = QPainter(&result);
		if (_model) {
			auto storage = QImage(
				layers.model.size(),
				QImage::Format_ARGB32_Premultiplied);
			_model->renderToPrepared(storage, modelIndex(frame));
			p.drawImage(layers.model.topLeft(), storage);
		}
		p.drawImage(0, 0, layers.overlay);
	}
	if (_options.layout != LayoutKind::Sticker) {
		CutRect(result, layers.clip, layers.radius);
	}
	return result;
}

QImage Renderer::render(int frame) {
	return renderAt(_options.canvas, frame);
}

std::vector<VectorShape> Renderer::overlayShapes(QSize size) {
	if (size.isEmpty()) {
		return {};
	}
	const auto layout = ComputeLayout(QSizeF(size), _options, _texts);
	auto device = VectorDevice(size);
	{
		auto p = QPainter(&device);
		paintTexts(p, layout);
	}
	return device.take();
}

Animation Renderer::prepareAnimation(QSize size, bool rounded, float64 fps) {
	if (!_hasColors || !_model || size.isEmpty()) {
		return {};
	}
	auto layers = renderLayers(size, 1, rounded);
	return {
		.base = std::move(layers.base),
		.overlay = std::move(layers.overlay),
		.model = layers.model,
		.json = _modelJson,
		.timeline = MakeTimeline(
			_model->framesCount(),
			_model->frameRate(),
			_motion,
			(fps > 0.) ? fps : _model->frameRate()),
		.fps = (fps > 0.) ? fps : _model->frameRate(),
	};
}

} // namespace Tele::GiftStudio
