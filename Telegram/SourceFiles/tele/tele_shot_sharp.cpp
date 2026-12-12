#include "tele/tele_shot_sharp.h"

#include "data/data_document.h"
#include "data/data_document_media.h"
#include "data/data_message_reactions.h"
#include "data/data_session.h"
#include "ffmpeg/ffmpeg_frame_generator.h"
#include "lottie/lottie_common.h"
#include "lottie/lottie_frame_generator.h"
#include "ui/chat/chat_style.h"
#include "ui/cached_round_corners.h"
#include "ui/chat/chat_style_radius.h"
#include "ui/chat/message_bubble.h"
#include "ui/effects/animation_value.h"
#include "ui/emoji_config.h"
#include "ui/effects/frame_generator.h"
#include "ui/painter.h"
#include "ui/text/text.h"
#include "ui/text/text_isolated_emoji.h"
#include "ui/text/text_custom_emoji.h"
#include "styles/style_chat.h"
#include "styles/style_chat_style.h"
#include "styles/style_dialogs.h"
#include "styles/style_menu_icons.h"
#include "styles/style_polls.h"

#include <QtCore/QtMath>

namespace Tele {
namespace {

using style::internal::Color;
using style::internal::IconData;
using style::internal::IconMask;
using style::internal::MonoIcon;

template <typename Tag, typename Tag::Type Member>
struct Expose {
	friend typename Tag::Type Exposed(Tag) {
		return Member;
	}
};

struct IconDataTag {
	using Type = IconData *style::internal::Icon::*;
	friend Type Exposed(IconDataTag);
};
struct IconPartsTag {
	using Type = std::vector<MonoIcon> IconData::*;
	friend Type Exposed(IconPartsTag);
};
struct IconMaskTag {
	using Type = const IconMask *MonoIcon::*;
	friend Type Exposed(IconMaskTag);
};
struct IconColorTag {
	using Type = Color MonoIcon::*;
	friend Type Exposed(IconColorTag);
};
struct IconPaddingTag {
	using Type = QMargins MonoIcon::*;
	friend Type Exposed(IconPaddingTag);
};
struct IconImageTag {
	using Type = QImage MonoIcon::*;
	friend Type Exposed(IconImageTag);
};
struct IconColorizedTag {
	using Type = QImage MonoIcon::*;
	friend Type Exposed(IconColorizedTag);
};
struct IconPixmapTag {
	using Type = QPixmap MonoIcon::*;
	friend Type Exposed(IconPixmapTag);
};
struct ColoredQuotesTag {
	using Type = std::array<
		std::unique_ptr<Ui::Text::QuotePaintCache>,
		Ui::kColorIndexCount * 2> Ui::ChatStyle::*;
	friend Type Exposed(ColoredQuotesTag);
};
struct OwnedIconsTag {
	using Type = std::vector<not_null<style::icon*>> Ui::ChatStyle::*;
	friend Type Exposed(OwnedIconsTag);
};

template struct Expose<IconDataTag, &style::internal::Icon::_data>;
template struct Expose<IconPartsTag, &IconData::_parts>;
template struct Expose<IconMaskTag, &MonoIcon::_mask>;
template struct Expose<IconColorTag, &MonoIcon::_color>;
template struct Expose<IconPaddingTag, &MonoIcon::_padding>;
template struct Expose<IconImageTag, &MonoIcon::_maskImage>;
template struct Expose<IconColorizedTag, &MonoIcon::_colorizedImage>;
template struct Expose<IconPixmapTag, &MonoIcon::_pixmap>;
template struct Expose<OwnedIconsTag, &Ui::ChatStyle::_ownedIcons>;
template struct Expose<ColoredQuotesTag, &Ui::ChatStyle::_coloredQuoteCaches>;

struct SavedIcon {
	QImage mask;
	QImage colorized;
	QPixmap pixmap;
};

struct State {
	int ratio = 0;
	int emojiScopes = 0;
	base::flat_map<std::pair<uint64, int>, QImage> frames;
	base::flat_map<std::tuple<const IconMask*, int, int>, QImage> masks;
	base::flat_map<MonoIcon*, SavedIcon> swapped;
	std::map<std::pair<int, int>, std::array<QImage, 4>> corners;
	base::flat_map<
		not_null<DocumentData*>,
		std::shared_ptr<Data::DocumentMedia>> reactions;
	std::shared_ptr<Ui::Emoji::UniversalImages> universal;
	base::flat_map<std::pair<EmojiPtr, int>, QImage> largeEmoji;
};

[[nodiscard]] State &Current() {
	static auto result = State();
	return result;
}

[[nodiscard]] QImage RenderFrame(
		not_null<DocumentData*> document,
		const std::shared_ptr<Data::DocumentMedia> &media,
		int size) {
	const auto sticker = document->sticker();
	if (!sticker || !media || !media->loaded()) {
		return QImage();
	}
	const auto key = std::make_pair(uint64(document->id), size);
	auto &frames = Current().frames;
	if (const auto i = frames.find(key); i != end(frames)) {
		return i->second;
	}
	const auto bytes = Lottie::ReadContent(
		media->bytes(),
		document->filepath());
	if (bytes.isEmpty()) {
		return QImage();
	}
	auto generator = std::unique_ptr<Ui::FrameGenerator>();
	switch (sticker->type) {
	case StickerType::Tgs:
		generator = std::make_unique<Lottie::FrameGenerator>(bytes);
		break;
	case StickerType::Webm:
		generator = std::make_unique<FFmpeg::FrameGenerator>(bytes);
		break;
	case StickerType::Webp:
		generator = std::make_unique<Ui::ImageFrameGenerator>(bytes);
		break;
	}
	if (!generator) {
		return QImage();
	}
	auto frame = generator->renderNext(
		QImage(),
		QSize(size, size),
		Qt::KeepAspectRatio);
	return frames.emplace(key, std::move(frame.image)).first->second;
}

[[nodiscard]] QImage Colorized(const QImage &image, QColor color) {
	auto result = QImage(image.size(), QImage::Format_ARGB32_Premultiplied);
	style::colorizeImage(image, color, &result, QRect(), QPoint(), true);
	return result;
}

[[nodiscard]] QImage SharpMask(
		const MonoIcon &part,
		QSize size,
		int ratio) {
	const auto mask = part.*Exposed(IconMaskTag());
	const auto &color = part.*Exposed(IconColorTag());
	if (!mask || !color || size.isEmpty()) {
		return QImage();
	}
	auto &masks = Current().masks;
	const auto key = std::make_tuple(mask, size.width(), size.height());
	if (const auto i = masks.find(key); i != end(masks)) {
		return i->second;
	}
	const auto plain = MonoIcon(mask, color, QMargins());
	auto image = plain.instance(
		QColor(255, 255, 255),
		style::Scale() * ratio,
		true);
	if (image.isNull()) {
		return QImage();
	} else if (image.size() != size) {
		image = image.scaled(
			size,
			Qt::IgnoreAspectRatio,
			Qt::SmoothTransformation);
	}
	image.setDevicePixelRatio(ratio);
	return masks.emplace(key, std::move(image)).first->second;
}

void PaintColoredIcon(
		QPainter &p,
		const style::icon &icon,
		int x,
		int y,
		int outerw,
		QColor color,
		int ratio) {
	const auto data = icon.*Exposed(IconDataTag());
	if (!data) {
		return;
	}
	for (const auto &part : data->*Exposed(IconPartsTag())) {
		const auto padding = part.*Exposed(IconPaddingTag());
		const auto inner = part.size().shrunkBy(padding);
		const auto mask = SharpMask(part, inner * ratio, ratio);
		if (mask.isNull()) {
			part.paint(p, QPoint(x, y), outerw, color);
			continue;
		}
		const auto left = rtl()
			? (outerw - x - part.width() + padding.right())
			: (x + padding.left());
		p.drawImage(left, y + padding.top(), Colorized(mask, color));
	}
}

[[nodiscard]] QImage ColoredIconImage(
		const style::icon &icon,
		QColor color,
		int ratio) {
	const auto data = icon.*Exposed(IconDataTag());
	if (!data) {
		return QImage();
	}
	const auto &parts = data->*Exposed(IconPartsTag());
	if (parts.size() != 1 || !(parts[0].*Exposed(IconPaddingTag())).isNull()) {
		return icon.instance(color);
	}
	const auto mask = SharpMask(parts[0], parts[0].size() * ratio, ratio);
	return mask.isNull() ? icon.instance(color) : Colorized(mask, color);
}

[[nodiscard]] std::vector<const style::icon*> GlobalIcons() {
	return {
		&st::dialogsPremiumIcon.icon,
		&st::boostMessageIcon.icon,
		&st::boostsMessageIcon.icon,
		&st::topicButtonArrow,
		&st::markupWebview,
		&st::msgBotKbUrlIcon,
		&st::historySummaryStars,
		&st::historySummaryArrows,
		&st::pollBoxOutlinePollAddIcon,
		&st::historyPollLinkInIcon,
		&st::historyPollLinkInIconSelected,
		&st::historyPollLinkOutIcon,
		&st::historyPollLinkOutIconSelected,
		&st::dialogsMiniPlay,
		&st::chatSimilarBadgeIcon,
		&st::chatSimilarLockedIcon,
		&st::historyEphemeralIconIn,
		&st::mediaMenuIconStealth,
		&st::menuIconCommunity,
		&st::factcheckPage.expand,
		&st::factcheckPage.collapse,
	};
}

void SwapIcon(const style::icon &icon, int ratio) {
	const auto data = icon.*Exposed(IconDataTag());
	if (!data) {
		return;
	}
	auto &swapped = Current().swapped;
	for (auto &part : data->*Exposed(IconPartsTag())) {
		auto &pixmap = part.*Exposed(IconPixmapTag());
		if (pixmap.isNull() || swapped.contains(&part)) {
			continue;
		}
		const auto logical = pixmap.size() / style::DevicePixelRatio();
		const auto mask = SharpMask(part, logical * ratio, ratio);
		if (mask.isNull()) {
			continue;
		}
		const auto &color = part.*Exposed(IconColorTag());
		auto sharp = QPixmap::fromImage(Colorized(mask, color->c));
		sharp.setDevicePixelRatio(ratio);
		auto &image = part.*Exposed(IconImageTag());
		auto &colorized = part.*Exposed(IconColorizedTag());
		const auto colored = !colorized.isNull();
		swapped.emplace(&part, SavedIcon{
			.mask = colored ? base::take(image) : image,
			.colorized = base::take(colorized),
			.pixmap = std::move(pixmap),
		});
		if (colored) {
			image = mask;
		}
		pixmap = std::move(sharp);
	}
}

void RestoreIcons() {
	for (auto &[part, saved] : base::take(Current().swapped)) {
		part->*Exposed(IconImageTag()) = std::move(saved.mask);
		part->*Exposed(IconColorizedTag()) = std::move(saved.colorized);
		part->*Exposed(IconPixmapTag()) = std::move(saved.pixmap);
	}
}

[[nodiscard]] std::shared_ptr<Data::DocumentMedia> LoadMedia(
		not_null<DocumentData*> document) {
	if (!document->sticker()) {
		return nullptr;
	}
	auto result = document->createMediaView();
	result->checkStickerLarge();
	return result;
}

class ShotEmoji final : public Ui::Text::CustomEmoji {
public:
	ShotEmoji(
		std::unique_ptr<Ui::Text::CustomEmoji> wrapped,
		not_null<DocumentData*> document,
		int size);

	int width() override;
	QString entityData() override;
	std::optional<Ui::Text::CustomEmojiVerticalMetrics> vertical(
		const style::TextStyle &st) override;
	QString replacementText() override;
	EntitiesInText replacementEntities() override;
	Ui::Text::CustomEmojiSemantics semantics() override;
	void paint(QPainter &p, const Context &context) override;
	void unload() override;
	bool ready() override;
	bool readyInDefaultState() override;

private:
	[[nodiscard]] bool paintSharp(QPainter &p, const Context &context);

	const std::unique_ptr<Ui::Text::CustomEmoji> _wrapped;
	const not_null<DocumentData*> _document;
	const int _size = 0;
	std::shared_ptr<Data::DocumentMedia> _media;

};

ShotEmoji::ShotEmoji(
	std::unique_ptr<Ui::Text::CustomEmoji> wrapped,
	not_null<DocumentData*> document,
	int size)
: _wrapped(std::move(wrapped))
, _document(document)
, _size(size)
, _media(LoadMedia(document)) {
}

int ShotEmoji::width() {
	return _wrapped->width();
}

QString ShotEmoji::entityData() {
	return _wrapped->entityData();
}

auto ShotEmoji::vertical(const style::TextStyle &st)
-> std::optional<Ui::Text::CustomEmojiVerticalMetrics> {
	return _wrapped->vertical(st);
}

QString ShotEmoji::replacementText() {
	return _wrapped->replacementText();
}

EntitiesInText ShotEmoji::replacementEntities() {
	return _wrapped->replacementEntities();
}

Ui::Text::CustomEmojiSemantics ShotEmoji::semantics() {
	return _wrapped->semantics();
}

void ShotEmoji::paint(QPainter &p, const Context &context) {
	if (!paintSharp(p, context)) {
		_wrapped->paint(p, context);
	}
}

bool ShotEmoji::paintSharp(QPainter &p, const Context &context) {
	const auto ratio = ShotSharpRatio();
	if (!ratio || _size <= 0) {
		return false;
	} else if (!_media) {
		_media = LoadMedia(_document);
	}
	const auto frame = RenderFrame(_document, _media, _size * ratio);
	if (frame.isNull()) {
		return false;
	}
	auto target = QRect(context.position, QSize(_size, _size));
	if (context.scaled) {
		const auto sx = anim::interpolate(
			target.width() / 2,
			0,
			context.scale);
		const auto sy = (target.height() == target.width())
			? sx
			: anim::interpolate(target.height() / 2, 0, context.scale);
		target = target.marginsRemoved({ sx, sy, sx, sy });
	}
	auto hq = PainterHighQualityEnabler(p);
	if (_document->emojiUsesTextColor()) {
		p.drawImage(target, Colorized(frame, context.textColor));
	} else {
		p.drawImage(target, frame);
	}
	return true;
}

void ShotEmoji::unload() {
	_wrapped->unload();
}

bool ShotEmoji::ready() {
	return _wrapped->ready();
}

bool ShotEmoji::readyInDefaultState() {
	return _wrapped->readyInDefaultState();
}

} // namespace

int ShotSharpRatio() {
	const auto ratio = Current().ratio;
	return (ratio > style::DevicePixelRatio()) ? ratio : 0;
}

int ShotPixelRatio() {
	return std::max(Current().ratio, style::DevicePixelRatio());
}

ShotSharpScope::ShotSharpScope(
	int ratio,
	not_null<const Ui::ChatStyle*> st)
: _was(Current().ratio) {
	Current().ratio = ratio;
	if (_was || !ShotSharpRatio()) {
		return;
	}
	for (const auto &icon : st.get()->*Exposed(OwnedIconsTag())) {
		SwapIcon(*icon, ratio);
	}
	for (const auto icon : GlobalIcons()) {
		SwapIcon(*icon, ratio);
	}
}

ShotSharpScope::~ShotSharpScope() {
	auto &current = Current();
	current.ratio = _was;
	if (!_was) {
		RestoreIcons();
		current.masks.clear();
		current.corners.clear();
		current.universal = nullptr;
		current.largeEmoji.clear();
		current.frames.clear();
	}
}

ShotEmojiScope::ShotEmojiScope() {
	++Current().emojiScopes;
}

ShotEmojiScope::~ShotEmojiScope() {
	--Current().emojiScopes;
}

std::array<QImage, 4> ShotCornersMask(int radius, int ratio) {
	const auto side = radius * ratio;
	auto full = QImage(
		QSize(side, side) * 3,
		QImage::Format_ARGB32_Premultiplied);
	full.fill(Qt::transparent);
	{
		auto p = QPainter(&full);
		auto hq = PainterHighQualityEnabler(p);
		p.setPen(Qt::NoPen);
		p.setBrush(Qt::white);
		p.drawRoundedRect(0, 0, side * 3, side * 3, side, side);
	}
	auto result = std::array<QImage, 4>{
		full.copy(0, 0, side, side),
		full.copy(side * 2, 0, side, side),
		full.copy(0, side * 2, side, side),
		full.copy(side * 2, side * 2, side, side),
	};
	for (auto &image : result) {
		image.setDevicePixelRatio(ratio);
	}
	return result;
}

const std::array<QImage, 4> &ShotRadiusMask(int radius, int ratio) {
	auto &cache = Current().corners;
	const auto key = std::make_pair(radius, ratio);
	auto i = cache.find(key);
	if (i == end(cache)) {
		i = cache.emplace(key, ShotCornersMask(radius, ratio)).first;
	}
	return i->second;
}

const std::array<QImage, 4> &ShotCachedCornersMasks(
		Ui::CachedCornerRadius radius) {
	const auto ratio = ShotSharpRatio();
	return ratio
		? ShotRadiusMask(Ui::CachedCornerRadiusValue(radius), ratio)
		: Ui::CachedCornersMasks(radius);
}

QImage ShotRound(
		QImage &&image,
		ImageRoundRadius radius,
		RectParts corners) {
	const auto ratio = ShotSharpRatio();
	if (!ratio
		|| (radius != ImageRoundRadius::Large
			&& radius != ImageRoundRadius::Small)) {
		return Images::Round(std::move(image), radius, corners);
	} else if (!static_cast<int>(corners)) {
		return std::move(image);
	}
	const auto value = (radius == ImageRoundRadius::Large)
		? st::roundRadiusLarge
		: st::roundRadiusSmall;
	return Images::Round(
		std::move(image),
		ShotRadiusMask(value, ratio),
		corners);
}

QImage ShotRound(QImage &&image, Images::Options options) {
	using Option = Images::Option;
	if (!ShotSharpRatio()
		|| (options & Option::RoundCircle)
		|| !(options & (Option::RoundLarge | Option::RoundSmall))) {
		return Images::Round(std::move(image), options);
	}
	const auto corner = [&](Option skip, RectPart part) {
		return !(options & skip) ? part : RectPart::None;
	};
	return ShotRound(
		std::move(image),
		((options & Option::RoundLarge)
			? ImageRoundRadius::Large
			: ImageRoundRadius::Small),
		(corner(Option::RoundSkipTopLeft, RectPart::TopLeft)
			| corner(Option::RoundSkipTopRight, RectPart::TopRight)
			| corner(Option::RoundSkipBottomLeft, RectPart::BottomLeft)
			| corner(Option::RoundSkipBottomRight, RectPart::BottomRight)));
}

QImage ShotPrepare(
		QImage image,
		int w,
		int h,
		const Images::PrepareArgs &args) {
	using Option = Images::Option;
	const auto ratio = ShotSharpRatio();
	if (!ratio) {
		return Images::Prepare(std::move(image), w, h, args);
	}
	image = Images::Prepare(std::move(image), w, h, {
		.options = (args.options
			& ~(Option::RoundCircle | Option::RoundLarge | Option::RoundSmall)),
	});
	if (const auto outer = args.outer * ratio
		; !outer.isEmpty() && outer != QSize(w, h)) {
		image.setDevicePixelRatio(ratio);
		auto result = QImage(outer, QImage::Format_ARGB32_Premultiplied);
		result.setDevicePixelRatio(ratio);
		const auto transparent = (args.options
			& Option::TransparentBackground);
		if (transparent) {
			result.fill(Qt::transparent);
		}
		{
			auto p = QPainter(&result);
			if (!transparent
				&& (w < outer.width() || h < outer.height())) {
				p.fillRect(QRect(QPoint(), result.size() / ratio), Qt::black);
			}
			p.drawImage(
				(result.width() - image.width()) / (2 * ratio),
				(result.height() - image.height()) / (2 * ratio),
				image);
		}
		image = std::move(result);
	}
	image = ShotRound(std::move(image), args.options);
	if (args.colored) {
		image = Images::Colored(std::move(image), *args.colored);
	}
	image.setDevicePixelRatio(ratio);
	return image;
}

std::unique_ptr<Ui::BubblePattern> ShotBubblePattern(
		const Ui::BubblePattern &original,
		not_null<const Ui::ChatStyle*> st,
		int ratio) {
	auto result = std::make_unique<Ui::BubblePattern>();
	result->pixmap = original.pixmap;
	result->cornersSmall = ShotCornersMask(Ui::BubbleRadiusSmall(), ratio);
	result->cornersLarge = ShotCornersMask(Ui::BubbleRadiusLarge(), ratio);
	const auto shadow = st->msgInShadow()->c.alphaF();
	const auto addShadow = [&](QImage &corner) {
		auto image = QImage(
			corner.width(),
			corner.height() + st::msgShadow * ratio,
			QImage::Format_ARGB32_Premultiplied);
		image.fill(Qt::transparent);
		image.setDevicePixelRatio(ratio);
		auto p = QPainter(&image);
		p.setOpacity(shadow);
		p.drawImage(0, st::msgShadow, corner);
		p.setOpacity(1.);
		p.drawImage(0, 0, corner);
		p.end();
		corner = std::move(image);
	};
	addShadow(result->cornersSmall[2]);
	addShadow(result->cornersSmall[3]);
	const auto tail = [&](const style::icon &icon) {
		const auto size = icon.size() * ratio;
		auto image = icon.instance(Qt::white, style::Scale() * ratio, true);
		if (image.size() != size) {
			image = image.scaled(
				size,
				Qt::IgnoreAspectRatio,
				Qt::SmoothTransformation);
		}
		image = std::move(image).convertToFormat(
			QImage::Format_ARGB32_Premultiplied);
		image.setDevicePixelRatio(ratio);
		return image;
	};
	result->tailLeft = tail(st::historyBubbleTailOutLeft);
	result->tailRight = tail(st::historyBubbleTailOutRight);
	return result;
}

void ValidateShotQuotePaintCache(
		Ui::Text::QuotePaintCache &cache,
		const style::QuoteStyle &st) {
	const auto ratio = ShotPixelRatio();
	if (!cache.corners.isNull()
		&& int(cache.corners.devicePixelRatio()) != ratio) {
		cache.corners = QImage();
	}
	if (ratio == style::DevicePixelRatio()) {
		Ui::Text::ValidateQuotePaintCache(cache, st);
		return;
	}
	const auto icon = st.icon.empty() ? nullptr : &st.icon;
	const auto expand = st.expand.empty() ? nullptr : &st.expand;
	const auto collapse = st.collapse.empty() ? nullptr : &st.collapse;
	if (!cache.corners.isNull()
		&& cache.bgCached == cache.bg
		&& cache.outlinesCached == cache.outlines
		&& (!st.header || cache.headerCached == cache.header)
		&& ((!icon && !expand && !collapse)
			|| cache.iconCached == cache.icon)) {
		return;
	}
	cache.bgCached = cache.bg;
	cache.outlinesCached = cache.outlines;
	if (st.header) {
		cache.headerCached = cache.header;
	}
	if (icon || expand || collapse) {
		cache.iconCached = cache.icon;
	}
	const auto radius = st.radius;
	const auto header = st.header;
	const auto outline = st.outline;
	const auto wiconsize = icon
		? (icon->width() + st.iconPosition.x())
		: 0;
	const auto hiconsize = icon
		? (icon->height() + st.iconPosition.y())
		: 0;
	const auto wcorner = std::max({ radius, outline, wiconsize });
	const auto hcorner = std::max({ header, radius, hiconsize });
	const auto middle = st::lineWidth;
	const auto wside = 2 * wcorner + middle;
	const auto hside = 2 * hcorner + middle;
	const auto full = QSize(wside, hside);

	if (!cache.outlines[1].alpha()) {
		cache.outline = QImage();
	} else if (outline) {
		const auto third = (cache.outlines[2].alpha() != 0);
		const auto size = QSize(outline, outline * (third ? 6 : 4));
		cache.outline = QImage(
			size * ratio,
			QImage::Format_ARGB32_Premultiplied);
		cache.outline.fill(cache.outlines[0]);
		cache.outline.setDevicePixelRatio(ratio);
		auto p = QPainter(&cache.outline);
		p.setCompositionMode(QPainter::CompositionMode_Source);
		auto hq = PainterHighQualityEnabler(p);
		auto path = QPainterPath();
		path.moveTo(outline, outline);
		path.lineTo(outline, outline * (third ? 4 : 3));
		path.lineTo(0, outline * (third ? 5 : 4));
		path.lineTo(0, outline * 2);
		path.lineTo(outline, outline);
		p.fillPath(path, cache.outlines[third ? 2 : 1]);
		if (third) {
			auto path = QPainterPath();
			path.moveTo(outline, outline * 3);
			path.lineTo(outline, outline * 5);
			path.lineTo(0, outline * 6);
			path.lineTo(0, outline * 4);
			path.lineTo(outline, outline * 3);
			p.fillPath(path, cache.outlines[1]);
		}
	}

	auto image = QImage(full * ratio, QImage::Format_ARGB32_Premultiplied);
	image.fill(Qt::transparent);
	image.setDevicePixelRatio(ratio);
	auto p = QPainter(&image);
	auto hq = PainterHighQualityEnabler(p);
	p.setPen(Qt::NoPen);

	if (header) {
		p.setBrush(cache.header);
		p.setClipRect(outline, 0, wside - outline, header);
		p.drawRoundedRect(0, 0, wside, hcorner + radius, radius, radius);
	}
	if (outline) {
		const auto rect = QRect(0, 0, outline + radius * 2, hside);
		if (!cache.outline.isNull()) {
			const auto shift = QPoint(0, st.outlineShift);
			p.translate(shift);
			p.setBrush(cache.outline);
			p.setClipRect(QRect(-shift, QSize(outline, hside)));
			p.drawRoundedRect(rect.translated(-shift), radius, radius);
			p.translate(-shift);
		} else {
			p.setBrush(cache.outlines[0]);
			p.setClipRect(0, 0, outline, hside);
			p.drawRoundedRect(rect, radius, radius);
		}
	}
	p.setBrush(cache.bg);
	p.setClipRect(outline, header, wside - outline, hside - header);
	p.drawRoundedRect(0, 0, wside, hside, radius, radius);
	if (icon) {
		p.setClipping(false);
		const auto left = wside - icon->width() - st.iconPosition.x();
		const auto top = st.iconPosition.y();
		PaintColoredIcon(p, *icon, left, top, wside, cache.icon, ratio);
	}

	p.end();
	cache.corners = std::move(image);
	cache.expand = expand
		? ColoredIconImage(*expand, cache.icon, ratio)
		: QImage();
	cache.collapse = collapse
		? ColoredIconImage(*collapse, cache.icon, ratio)
		: QImage();
}

void ValidateShotTextQuotes(not_null<const Ui::ChatStyle*> st) {
	const auto validate = [](
			const std::unique_ptr<Ui::Text::QuotePaintCache> &cache,
			const style::QuoteStyle &st) {
		if (cache && !cache->corners.isNull()) {
			ValidateShotQuotePaintCache(*cache, st);
		}
	};
	const auto &quote = st::messageTextStyle.blockquote;
	for (const auto outbg : { false, true }) {
		for (const auto selected : { false, true }) {
			const auto &message = st->messageStyle(outbg, selected);
			for (const auto &cache : message.quoteCache) {
				validate(cache, quote);
			}
			validate(message.preCache, st::messageTextStyle.pre);
		}
	}
	for (const auto &cache : st.get()->*Exposed(ColoredQuotesTag())) {
		validate(cache, quote);
	}
}

bool PaintShotReaction(
		QPainter &p,
		not_null<Data::Reactions*> reactions,
		const Data::ReactionId &id,
		QRect rect) {
	auto &state = Current();
	if (!state.emojiScopes || id.custom() || rect.isEmpty()) {
		return false;
	}
	auto document = (DocumentData*)nullptr;
	auto half = true;
	if (id.paid()) {
		document = reactions->lookupPaid()->centerIcon;
	} else {
		const auto &list = reactions->list(Data::Reactions::Type::All);
		const auto i = ranges::find(list, id, &Data::Reaction::id);
		if (i == end(list)) {
			return false;
		}
		half = (i->centerIcon == nullptr);
		document = i->centerIcon ? i->centerIcon : i->selectAnimation.get();
	}
	if (!document) {
		return false;
	}
	auto &media = state.reactions[document];
	if (!media) {
		if (state.reactions.size() > 128) {
			state.reactions.clear();
			return false;
		}
		media = LoadMedia(document);
	}
	const auto ratio = ShotSharpRatio();
	const auto side = half ? (rect.width() / 2) : rect.width();
	const auto frame = ratio
		? RenderFrame(document, media, side * ratio)
		: QImage();
	if (frame.isNull()) {
		return false;
	}
	auto hq = PainterHighQualityEnabler(p);
	p.drawImage(
		QRect(
			rect.x() + (rect.width() - side) / 2,
			rect.y() + (rect.height() - side) / 2,
			side,
			side),
		frame);
	return true;
}

bool PaintShotLargeEmoji(
		QPainter &p,
		const Ui::Text::IsolatedEmoji &emoji,
		QPoint position,
		QSize size,
		int skip) {
	const auto ratio = ShotSharpRatio();
	if (!ratio || emoji.empty()) {
		return false;
	}
	auto list = std::vector<EmojiPtr>();
	for (const auto &item : emoji.items) {
		if (const auto regular = std::get_if<EmojiPtr>(&item)) {
			list.push_back(*regular);
		} else if (!v::is_null(item)) {
			return false;
		}
	}
	auto &state = Current();
	if (!state.universal) {
		const auto &source = Ui::Emoji::SourceImages();
		if (!source) {
			return false;
		}
		state.universal = std::make_shared<Ui::Emoji::UniversalImages>(
			source->id());
	}
	const auto images = state.universal;
	if (!images->ensureLoaded()) {
		return false;
	}
	const auto outline = st::largeEmojiOutline * ratio;
	const auto inner = st::largeEmojiSize * ratio;
	const auto side = inner + 2 * outline;
	for (const auto single : list) {
		auto &frame = state.largeEmoji[std::make_pair(single, ratio)];
		if (frame.isNull()) {
			auto tinted = QImage(
				QSize(inner, inner),
				QImage::Format_ARGB32_Premultiplied);
			tinted.fill(Qt::white);
			{
				auto q = QPainter(&tinted);
				q.setCompositionMode(QPainter::CompositionMode_DestinationIn);
				images->draw(q, single, inner, 0, 0);
			}
			frame = QImage(
				QSize(side, side),
				QImage::Format_ARGB32_Premultiplied);
			frame.fill(Qt::transparent);
			auto q = QPainter(&frame);
			const auto planar = std::array<QPoint, 4>{ {
				{ 0, -1 },
				{ -1, 0 },
				{ 1, 0 },
				{ 0, 1 },
			} };
			for (const auto &shift : planar) {
				for (auto i = 0; i != outline; ++i) {
					q.drawImage(
						QPoint(outline, outline) + shift * (i + 1),
						tinted);
				}
			}
			const auto diagonal = std::array<QPoint, 4>{ {
				{ -1, -1 },
				{ 1, -1 },
				{ -1, 1 },
				{ 1, 1 },
			} };
			const auto corrected = int(base::SafeRound(outline / M_SQRT2));
			for (const auto &shift : diagonal) {
				for (auto i = 0; i != corrected; ++i) {
					q.drawImage(
						QPoint(outline, outline) + shift * (i + 1),
						tinted);
				}
			}
			images->draw(q, single, inner, outline, outline);
		}
	}
	auto hq = PainterHighQualityEnabler(p);
	for (const auto single : list) {
		p.drawImage(
			QRect(position, size),
			state.largeEmoji[std::make_pair(single, ratio)]);
		position.rx() += size.width() + skip;
	}
	return true;
}

bool PaintShotSticker(
		QPainter &p,
		not_null<DocumentData*> document,
		QRect rect,
		QSize size,
		QColor colored,
		bool mirror) {
	const auto ratio = ShotSharpRatio();
	if (!ratio || size.isEmpty()) {
		return false;
	}
	const auto media = document->activeMediaView();
	const auto side = std::max(size.width(), size.height());
	auto frame = RenderFrame(document, media, side * ratio);
	if (frame.isNull()) {
		return false;
	}
	if (colored.alpha() > 0) {
		frame = Colorized(frame, colored);
	}
	const auto target = QRect(
		rect.x() + (rect.width() - side) / 2,
		rect.y() + (rect.height() - side) / 2,
		side,
		side);
	auto hq = PainterHighQualityEnabler(p);
	if (mirror) {
		p.save();
		const auto middle = QPointF(target.center()) + QPointF(0.5, 0.5);
		p.translate(middle);
		p.scale(-1., 1.);
		p.translate(-middle);
		p.drawImage(target, frame);
		p.restore();
	} else {
		p.drawImage(target, frame);
	}
	return true;
}

std::unique_ptr<Ui::Text::CustomEmoji> WrapShotEmoji(
		std::unique_ptr<Ui::Text::CustomEmoji> emoji,
		not_null<Data::Session*> owner,
		uint64 documentId,
		int frameSize) {
	if (!Current().emojiScopes) {
		return emoji;
	}
	return std::make_unique<ShotEmoji>(
		std::move(emoji),
		owner->document(documentId),
		frameSize / style::DevicePixelRatio());
}

} // namespace Tele
