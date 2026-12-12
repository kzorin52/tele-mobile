#include "tele/tele_profile_photo_bg.h"

#include "data/data_changes.h"
#include "data/data_channel.h"
#include "data/data_peer.h"
#include "data/data_user.h"
#include "main/main_session.h"
#include "tele/secret/secret_chats.h"
#include "tele/tele_options.h"
#include "ui/image/image_prepare.h"
#include "ui/layers/layer_widget.h"
#include "ui/painter.h"
#include "ui/rp_widget.h"
#include "ui/style/style_core_palette.h"
#include "ui/window_palette.h"
#include "window/themes/window_themes_embedded.h"
#include "styles/palette.h"
#include "styles/style_layers.h"

namespace Tele {
namespace {

constexpr auto kSide = 96;
constexpr auto kRadius = 16;
constexpr auto kTargetLightness = 0.3;
constexpr auto kMinDarken = 0.2;
constexpr auto kMaxDarken = 0.7;
constexpr auto kDarkLightness = 0.55;
constexpr auto kLabelContrast = 4.5;
constexpr auto kSeam = 48;
constexpr auto kFillDimDark = 0.25;
constexpr auto kFillDimLight = 0.4;

[[nodiscard]] not_null<PeerData*> PhotoPeer(not_null<PeerData*> peer) {
	if (const auto broadcast = peer->monoforumBroadcast()) {
		return broadcast;
	} else if (const auto real = Secret::RealUser(peer)) {
		return real;
	}
	return peer;
}

[[nodiscard]] QColor Average(const QImage &image) {
	auto r = int64();
	auto g = int64();
	auto b = int64();
	const auto width = image.width();
	const auto height = image.height();
	for (auto y = 0; y != height; ++y) {
		const auto line = reinterpret_cast<const QRgb*>(
			image.constScanLine(y));
		for (auto x = 0; x != width; ++x) {
			r += qRed(line[x]);
			g += qGreen(line[x]);
			b += qBlue(line[x]);
		}
	}
	const auto count = std::max(int64(width) * height, int64(1));
	return QColor(int(r / count), int(g / count), int(b / count));
}

[[nodiscard]] QImage Blurred(const QImage &photo, QColor &edge) {
	const auto side = std::min(photo.width(), photo.height());
	const auto square = (photo.width() == photo.height())
		? photo
		: photo.copy(
			(photo.width() - side) / 2,
			(photo.height() - side) / 2,
			side,
			side);
	auto result = QImage(
		QSize(kSide, kSide),
		QImage::Format_ARGB32_Premultiplied);
	result.fill(Qt::black);
	{
		auto p = QPainter(&result);
		p.drawImage(0, 0, square.scaled(
			QSize(kSide, kSide),
			Qt::IgnoreAspectRatio,
			Qt::SmoothTransformation));
	}
	result = Images::BlurLargeImage(std::move(result), kRadius);
	result = Images::BlurLargeImage(std::move(result), kRadius);
	const auto average = Average(result);
	const auto lightness = 0.299 * average.redF()
		+ 0.587 * average.greenF()
		+ 0.114 * average.blueF();
	const auto darken = (lightness > 0.)
		? std::clamp(1. - kTargetLightness / lightness, kMinDarken, kMaxDarken)
		: kMinDarken;
	{
		auto p = QPainter(&result);
		p.fillRect(
			QRect(0, 0, kSide, kSide),
			QColor(0, 0, 0, int(darken * 255. + 0.5)));
	}
	edge = Average(result);
	return result;
}

[[nodiscard]] QColor BottomColor(QImage image) {
	if (image.format() != QImage::Format_ARGB32_Premultiplied
		&& image.format() != QImage::Format_RGB32) {
		image = image.convertToFormat(QImage::Format_ARGB32_Premultiplied);
	}
	const auto rows = std::clamp(
		int(image.devicePixelRatio()),
		1,
		image.height());
	return Average(image.copy(
		0,
		image.height() - rows,
		image.width(),
		rows));
}

[[nodiscard]] float64 Lightness(const QColor &color) {
	const auto linear = [](float64 value) {
		return (value <= 0.04045)
			? (value / 12.92)
			: std::pow((value + 0.055) / 1.055, 2.4);
	};
	const auto r = linear(float64(color.redF()));
	const auto g = linear(float64(color.greenF()));
	const auto b = linear(float64(color.blueF()));
	const auto l = std::cbrt(
		0.4122214708 * r + 0.5363325363 * g + 0.0514459929 * b);
	const auto m = std::cbrt(
		0.2119034982 * r + 0.6806995451 * g + 0.1073969566 * b);
	const auto s = std::cbrt(
		0.0883024619 * r + 0.2817188376 * g + 0.6299787005 * b);
	return 0.2104542553 * l + 0.7936177850 * m - 0.0040720468 * s;
}

[[nodiscard]] bool Dark(const QColor &color) {
	return Lightness(color) < kDarkLightness;
}

[[nodiscard]] float64 RelativeLuminance(QRgb color) {
	const auto linear = [](int value) {
		const auto v = value / 255.;
		return (v <= 0.04045) ? (v / 12.92) : std::pow((v + 0.055) / 1.055, 2.4);
	};
	return 0.2126 * linear(qRed(color))
		+ 0.7152 * linear(qGreen(color))
		+ 0.0722 * linear(qBlue(color));
}

[[nodiscard]] float64 Contrast(QRgb a, QRgb b) {
	const auto x = RelativeLuminance(a) + 0.05;
	const auto y = RelativeLuminance(b) + 0.05;
	return std::max(x, y) / std::min(x, y);
}

[[nodiscard]] QRgb Readable(QRgb label, QRgb bg, bool dark) {
	const auto towards = dark ? 255 : 0;
	auto result = label;
	for (auto step = 1; step <= 20 && Contrast(result, bg) < kLabelContrast; ++step) {
		const auto mix = [&](int channel) {
			return channel + (towards - channel) * step / 20;
		};
		result = qRgba(
			mix(qRed(label)),
			mix(qGreen(label)),
			mix(qBlue(label)),
			qAlpha(label));
	}
	return result;
}

[[nodiscard]] const std::vector<int> &LabelSlots() {
	static const auto result = [] {
		const auto colors = {
			&st::windowSubTextFg,
			&st::windowSubTextFgOver,
			&st::dialogsTextFg,
			&st::dialogsTextFgOver,
			&st::dialogsDateFg,
			&st::dialogsDateFgOver,
			&st::placeholderFg,
		};
		auto list = std::vector<int>();
		list.reserve(colors.size());
		for (const auto color : colors) {
			const auto index = style::main_palette::indexOfColor(*color);
			if (index >= 0) {
				list.push_back(index);
			}
		}
		return list;
	}();
	return result;
}

[[nodiscard]] QByteArray BaseColors(bool dark) {
	if (Dark(st::windowBg->c) == dark) {
		return style::main_palette::save();
	}
	static auto cache = std::array<QByteArray, 2>();
	auto &result = cache[dark ? 1 : 0];
	if (result.isEmpty()) {
		using Window::Theme::EmbeddedType;
		result = Window::Theme::PrepareEmbeddedPalette(
			dark ? EmbeddedType::Night : EmbeddedType::Default,
			std::nullopt)->save();
	}
	return result;
}

[[nodiscard]] const std::vector<int> &FillSlots() {
	static const auto result = [] {
		const auto colors = {
			&st::windowBg,
			&st::windowBgOver,
			&st::windowBgRipple,
			&st::windowShadowFgFallback,
			&st::lightButtonBg,
			&st::lightButtonBgOver,
			&st::lightButtonBgRipple,
			&st::menuBg,
			&st::menuBgOver,
			&st::menuBgRipple,
			&st::boxBg,
			&st::boxSearchBg,
			&st::boxDividerBg,
			&st::contactsBg,
			&st::contactsBgOver,
			&st::filterInputActiveBg,
			&st::filterInputInactiveBg,
			&st::overviewCheckBorder,
		};
		auto list = std::vector<int>();
		list.reserve(colors.size());
		for (const auto color : colors) {
			const auto index = style::main_palette::indexOfColor(*color);
			if (index >= 0) {
				list.push_back(index);
			}
		}
		return list;
	}();
	return result;
}

[[nodiscard]] QRgb Shift(QRgb value, QRgb base, const QColor &color) {
	const auto r = qRed(value) - qRed(base);
	const auto g = qGreen(value) - qGreen(base);
	const auto b = qBlue(value) - qBlue(base);
	const auto fits = [](int channel) {
		return (channel >= 0) && (channel <= 255);
	};
	const auto sign = (fits(color.red() + r)
		&& fits(color.green() + g)
		&& fits(color.blue() + b)) ? 1 : -1;
	return qRgb(
		std::clamp(color.red() + sign * r, 0, 255),
		std::clamp(color.green() + sign * g, 0, 255),
		std::clamp(color.blue() + sign * b, 0, 255));
}

[[nodiscard]] std::unique_ptr<style::palette> FillPalette(
		const QColor &color) {
	auto bytes = BaseColors(Dark(color));
	const auto &slots = FillSlots();
	if (bytes.size() != style::palette::kCount * 4 || slots.empty()) {
		return nullptr;
	}
	const auto data = reinterpret_cast<uchar*>(bytes.data());
	const auto read = [&](int index) {
		const auto from = data + index * 4;
		return qRgba(from[0], from[1], from[2], from[3]);
	};
	const auto base = read(slots.front());
	if (qAlpha(base) != 255) {
		return nullptr;
	}
	for (const auto index : slots) {
		const auto value = read(index);
		if (qAlpha(value) != 255) {
			continue;
		}
		const auto shifted = Shift(value, base, color);
		const auto to = data + index * 4;
		to[0] = uchar(qRed(shifted));
		to[1] = uchar(qGreen(shifted));
		to[2] = uchar(qBlue(shifted));
	}
	const auto dark = Dark(color);
	for (const auto index : LabelSlots()) {
		const auto readable = Readable(read(index), color.rgb(), dark);
		const auto to = data + index * 4;
		to[0] = uchar(qRed(readable));
		to[1] = uchar(qGreen(readable));
		to[2] = uchar(qBlue(readable));
	}
	auto result = std::make_unique<style::palette>();
	if (!result->load(bytes)) {
		return nullptr;
	}
	result->finalize();
	return result;
}

void ReleasePalette(std::shared_ptr<style::palette> palette) {
	if (style::main_palette::CurrentOverrideIdentity()) {
		crl::on_main([=] { ReleasePalette(palette); });
		return;
	}
	const auto forget = style::main_palette::Override(
		style::main_palette::get().get());
}

[[nodiscard]] base::flat_set<ProfilePhotoBgFill*> &Fills() {
	static auto result = base::flat_set<ProfilePhotoBgFill*>();
	return result;
}

} // namespace

ProfilePhotoBg::ProfilePhotoBg(not_null<PeerData*> peer)
: _peer(PhotoPeer(peer)) {
	[[maybe_unused]] const auto initial = refresh();
	rpl::merge(
		ProfilePhotoBackgroundChanges(),
		_peer->session().changes().peerUpdates(
			_peer,
			Data::PeerUpdate::Flag::Photo) | rpl::to_empty
	) | rpl::on_next([=] {
		if (refresh()) {
			_changes.fire({});
		}
	}, _lifetime);
}

bool ProfilePhotoBg::active() const {
	return !_blurred.isNull();
}

QColor ProfilePhotoBg::edgeColor() const {
	return _edge;
}

rpl::producer<> ProfilePhotoBg::changes() const {
	return _changes.events();
}

QImage ProfilePhotoBg::prepare(QSize size) const {
	const auto ratio = style::DevicePixelRatio();
	const auto full = size * ratio;
	if (_blurred.isNull() || full.isEmpty()) {
		return QImage();
	} else if (_prepared.size() == full
		&& _prepared.devicePixelRatio() == ratio) {
		return _prepared;
	}
	const auto side = _blurred.width();
	const auto part = (int64(full.width()) >= int64(full.height()))
		? [&] {
			const auto height = std::clamp(
				int(int64(side) * full.height() / full.width()),
				1,
				side);
			return QRect(0, (side - height) / 2, side, height);
		}()
		: [&] {
			const auto width = std::clamp(
				int(int64(side) * full.width() / full.height()),
				1,
				side);
			return QRect((side - width) / 2, 0, width, side);
		}();
	auto result = _blurred.copy(part).scaled(
		full,
		Qt::IgnoreAspectRatio,
		Qt::SmoothTransformation);
	result.setDevicePixelRatio(ratio);
	_prepared = result;
	return result;
}

bool ProfilePhotoBg::refresh() {
	const auto image = ProfilePhotoBackground()
		? _peer->userpicCloudImage(_view)
		: nullptr;
	if (!image) {
		if (!ProfilePhotoBackground()) {
			_view = {};
			_loading.destroy();
		} else if (Ui::PeerUserpicLoading(_view)) {
			waitForLoad();
			return false;
		}
		if (_blurred.isNull()) {
			return false;
		}
		_blurred = QImage();
		_prepared = QImage();
		_key = InMemoryKey();
		return true;
	}
	_loading.destroy();
	const auto key = _peer->userpicUniqueKey(_view);
	if (!_blurred.isNull() && key == _key) {
		return false;
	}
	_key = key;
	_blurred = Blurred(*image, _edge);
	_prepared = QImage();
	return true;
}

void ProfilePhotoBg::waitForLoad() {
	if (_loading) {
		return;
	}
	_peer->session().downloaderTaskFinished(
	) | rpl::filter([=] {
		return !Ui::PeerUserpicLoading(_view);
	}) | rpl::on_next([=] {
		_loading.destroy();
		if (refresh()) {
			_changes.fire({});
		}
	}, _loading);
}

ProfilePhotoBgFill::ProfilePhotoBgFill(
	not_null<Ui::RpWidget*> cover,
	not_null<ProfilePhotoBg*> bg,
	rpl::producer<> wrapChanges)
: _cover(cover)
, _bg(bg) {
	Fills().emplace(this);
	rpl::merge(
		_bg->changes(),
		ProfilePhotoBgWholeChanges(),
		style::PaletteChanged(),
		std::move(wrapChanges),
		_cover->sizeValue() | rpl::map([=](QSize size) {
			return QSize(size.width(), _cover->maximumHeight());
		}) | rpl::distinct_until_changed() | rpl::to_empty
	) | rpl::on_next([=] {
		refresh();
	}, _lifetime);
}

ProfilePhotoBgFill::~ProfilePhotoBgFill() {
	Fills().remove(this);
	unregisterPalettes();
	if (_palette) {
		ReleasePalette(std::move(_palette));
	}
}

std::optional<QColor> ProfilePhotoBgFill::computeColor() const {
	if (!ProfilePhotoBgWhole()
		|| !_bg->active()
		|| !_cover->parentWidget()) {
		return std::nullopt;
	}
	const auto image = _bg->prepare(
		QSize(_cover->width(), _cover->maximumHeight()));
	if (image.isNull()) {
		return std::nullopt;
	}
	const auto color = BottomColor(image);
	const auto factor = 1. - (Dark(color) ? kFillDimDark : kFillDimLight);
	const auto dim = [&](int channel) {
		return int(channel * factor + 0.5);
	};
	return QColor(dim(color.red()), dim(color.green()), dim(color.blue()));
}

void ProfilePhotoBgFill::refresh() {
	if (style::main_palette::CurrentOverrideIdentity()) {
		crl::on_main(this, [=] { refresh(); });
		return;
	}
	const auto color = computeColor();
	const auto version = style::PaletteVersion();
	if (color == _color && (!color || version == _version)) {
		return;
	}
	_version = version;
	auto palette = color ? FillPalette(*color) : nullptr;
	auto old = std::exchange(_palette, std::move(palette));
	_color = _palette ? color : std::nullopt;
	if (_palette) {
		registerPalettes();
	} else {
		unregisterPalettes();
	}
	if (old) {
		ReleasePalette(std::move(old));
	}
	repaint();
}

void ProfilePhotoBgFill::registerPalettes() {
	const auto content = _cover->parentWidget();
	if (_content == content) {
		return;
	}
	unregisterPalettes();
	_content = content;
	Ui::SetWidgetPalette(content, [=]() -> const style::palette* {
		return _palette.get();
	});
	Ui::SetWidgetPalette(_cover.get(), []() -> const style::palette* {
		return nullptr;
	});
}

void ProfilePhotoBgFill::unregisterPalettes() {
	if (const auto content = base::take(_content)) {
		Ui::RemoveWidgetPalette(content);
		Ui::RemoveWidgetPalette(_cover.get());
	}
}

void ProfilePhotoBgFill::repaint() {
	_cover->update();
	const auto content = _cover->parentWidget();
	if (!content) {
		return;
	}
	content->update();
	for (auto w = content->parentWidget(); w; w = w->parentWidget()) {
		if (dynamic_cast<Ui::LayerWidget*>(w)) {
			const auto radius = st::boxRadius;
			w->update(0, w->height() - radius, w->width(), radius);
			return;
		} else if (w->isWindow()) {
			return;
		}
	}
}

void ProfilePhotoBgFill::paintSeam(QPainter &p) const {
	if (!_color) {
		return;
	}
	const auto bottom = _cover->height();
	const auto height = std::min(style::ConvertScale(kSeam), bottom / 2);
	if (height <= 0) {
		return;
	}
	auto transparent = *_color;
	transparent.setAlpha(0);
	auto gradient = QLinearGradient(0, bottom - height, 0, bottom);
	gradient.setColorAt(0., transparent);
	gradient.setColorAt(1., *_color);
	p.fillRect(
		QRect(0, bottom - height, _cover->width(), height),
		QBrush(gradient));
}

bool ProfilePhotoBgFill::paintsIn(not_null<QWidget*> layer) const {
	return _color && layer->isAncestorOf(_cover.get());
}

void ProfilePhotoBgFill::paintStrip(
		QPainter &p,
		QRect strip,
		bool rounded) const {
	if (!rounded) {
		p.fillRect(strip, *_color);
		return;
	}
	const auto radius = st::boxRadius;
	p.save();
	p.setClipRect(strip, Qt::IntersectClip);
	{
		auto hq = PainterHighQualityEnabler(p);
		p.setPen(Qt::NoPen);
		p.setBrush(*_color);
		p.drawRoundedRect(
			strip.marginsAdded({ 0, radius, 0, 0 }),
			radius,
			radius);
	}
	p.restore();
}

std::unique_ptr<ProfilePhotoBg> MakeProfilePhotoBg(
		not_null<PeerData*> peer,
		bool allowed) {
	return allowed ? std::make_unique<ProfilePhotoBg>(peer) : nullptr;
}

bool ProfilePhotoBgActive(const ProfilePhotoBg *bg) {
	return bg && bg->active();
}

std::optional<QColor> ProfilePhotoBgEdge(const ProfilePhotoBg *bg) {
	return ProfilePhotoBgActive(bg)
		? std::make_optional(bg->edgeColor())
		: std::nullopt;
}

rpl::producer<> ProfilePhotoBgChanges(const ProfilePhotoBg *bg) {
	return bg ? bg->changes() : rpl::never<>();
}

std::unique_ptr<ProfilePhotoBgFill> MakeProfilePhotoBgFill(
		not_null<Ui::RpWidget*> cover,
		ProfilePhotoBg *bg,
		rpl::producer<> wrapChanges) {
	return bg
		? std::make_unique<ProfilePhotoBgFill>(
			cover,
			bg,
			std::move(wrapChanges))
		: nullptr;
}

void PaintProfilePhotoBgSeam(QPainter &p, const ProfilePhotoBgFill *fill) {
	if (fill) {
		fill->paintSeam(p);
	}
}

bool PaintProfilePhotoBgStrip(
		QPainter &p,
		not_null<QWidget*> layer,
		QRect strip,
		bool rounded) {
	for (const auto fill : Fills()) {
		if (fill->paintsIn(layer)) {
			fill->paintStrip(p, strip, rounded);
			return true;
		}
	}
	return false;
}

} // namespace Tele
