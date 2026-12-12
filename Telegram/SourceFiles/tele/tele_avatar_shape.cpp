#include "tele/tele_avatar_shape.h"

#include "tele/tele_options.h"
#include "ui/arc_angles.h"
#include "ui/effects/outline_segments.h"
#include "ui/image/image_prepare.h"
#include "ui/painter.h"
#include "ui/ui_utility.h"
#include "ui/userpic_view.h"

#include <cmath>

namespace Tele {
namespace {

[[nodiscard]] AvatarShapeKind ParseShape(const QString &value) {
	if (value == u"rounded"_q) {
		return AvatarShapeKind::Rounded;
	} else if (value == u"square"_q) {
		return AvatarShapeKind::Square;
	}
	return AvatarShapeKind::Circle;
}

[[nodiscard]] QPainterPath OutlinePath(QRectF rect, float64 radius) {
	radius = std::clamp(
		radius,
		0.,
		std::min(rect.width(), rect.height()) / 2.);
	const auto twice = radius * 2.;
	auto result = QPainterPath();
	result.moveTo(rect.center().x(), rect.top());
	result.lineTo(rect.left() + radius, rect.top());
	if (radius > 0.) {
		result.arcTo(
			QRectF(rect.left(), rect.top(), twice, twice),
			90.,
			90.);
	}
	result.lineTo(rect.left(), rect.bottom() - radius);
	if (radius > 0.) {
		result.arcTo(
			QRectF(rect.left(), rect.bottom() - twice, twice, twice),
			180.,
			90.);
	}
	result.lineTo(rect.right() - radius, rect.bottom());
	if (radius > 0.) {
		result.arcTo(
			QRectF(
				rect.right() - twice,
				rect.bottom() - twice,
				twice,
				twice),
			270.,
			90.);
	}
	result.lineTo(rect.right(), rect.top() + radius);
	if (radius > 0.) {
		result.arcTo(
			QRectF(rect.right() - twice, rect.top(), twice, twice),
			0.,
			90.);
	}
	result.closeSubpath();
	return result;
}

void StrokePart(
		QPainter &p,
		const QPainterPath &path,
		float64 length,
		QPen pen,
		float64 from,
		float64 size) {
	const auto width = pen.widthF();
	if (size >= length || width <= 0.) {
		p.setPen(pen);
		p.drawPath(path);
		return;
	} else if (size <= 0.) {
		return;
	}
	from = std::fmod(from, length);
	if (from < 0.) {
		from += length;
	}
	pen.setDashPattern({ size / width, (length - size) / width });
	pen.setDashOffset((length - from) / width);
	p.setPen(pen);
	p.drawPath(path);
}

} // namespace

AvatarShapeKind AvatarShape() {
	static const auto result = ParseShape(AvatarShapeSetting());
	return result;
}

bool CircleAvatars() {
	return (AvatarShape() == AvatarShapeKind::Circle);
}

bool SquareAvatars() {
	return (AvatarShape() == AvatarShapeKind::Square);
}

float64 ForumAvatarRadiusMultiplier(float64 upstream) {
	return SquareAvatars() ? 0. : upstream;
}

Ui::PeerUserpicShape AvatarUserpicShape(Ui::PeerUserpicShape shape) {
	return (shape == Ui::PeerUserpicShape::Circle && !CircleAvatars())
		? Ui::PeerUserpicShape::Forum
		: shape;
}

float64 AvatarRadius(float64 size) {
	switch (AvatarShape()) {
	case AvatarShapeKind::Circle: return size / 2.;
	case AvatarShapeKind::Rounded:
		return size * Ui::ForumUserpicRadiusMultiplier();
	}
	return 0.;
}

QImage RoundAvatar(QImage &&image, int radius) {
	if (radius <= 0) {
		return std::move(image);
	}
	return Images::Round(std::move(image), Images::CornersMask(radius));
}

QImage ShapeAvatar(QImage &&image) {
	if (CircleAvatars()) {
		return Images::Circle(std::move(image));
	}
	const auto radius = AvatarRadius(image.width())
		/ style::DevicePixelRatio();
	return RoundAvatar(std::move(image), int(radius));
}

QImage ShapeAvatarFrame(QImage frame) {
	return CircleAvatars() ? frame : ShapeAvatar(std::move(frame));
}

ImageRoundRadius AvatarRoundRadius() {
	return CircleAvatars()
		? ImageRoundRadius::Ellipse
		: ImageRoundRadius::None;
}

Images::Options AvatarPixOptions() {
	return CircleAvatars()
		? Images::Option::RoundCircle
		: Images::Option::None;
}

QPixmap ShapeAvatarPixmap(QPixmap pixmap) {
	if (CircleAvatars() || pixmap.isNull()) {
		return pixmap;
	}
	const auto ratio = pixmap.devicePixelRatio();
	auto result = Ui::PixmapFromImage(ShapeAvatar(pixmap.toImage()));
	result.setDevicePixelRatio(ratio);
	return result;
}

QImage AvatarMask(QSize size) {
	const auto ratio = style::DevicePixelRatio();
	if (CircleAvatars()) {
		return Images::EllipseMask(size, ratio);
	}
	auto result = QImage(size * ratio, QImage::Format_ARGB32_Premultiplied);
	result.fill(Qt::transparent);
	{
		auto p = QPainter(&result);
		auto hq = PainterHighQualityEnabler(p);
		p.setPen(Qt::NoPen);
		p.setBrush(Qt::white);
		DrawAvatarShape(p, QRectF(QPointF(), QSizeF(size * ratio)));
	}
	result.setDevicePixelRatio(ratio);
	return result;
}

void DrawAvatarShape(QPainter &p, const QRectF &rect) {
	switch (AvatarShape()) {
	case AvatarShapeKind::Circle: p.drawEllipse(rect); return;
	case AvatarShapeKind::Rounded: {
		const auto radius = AvatarRadius(rect.width());
		p.drawRoundedRect(rect, radius, radius);
	} return;
	}
	p.drawRect(rect);
}

QPainterPath AvatarPath(const QRectF &rect) {
	auto result = QPainterPath();
	switch (AvatarShape()) {
	case AvatarShapeKind::Circle: result.addEllipse(rect); break;
	case AvatarShapeKind::Rounded: {
		const auto radius = AvatarRadius(rect.width());
		result.addRoundedRect(rect, radius, radius);
	} break;
	case AvatarShapeKind::Square: result.addRect(rect); break;
	}
	return result;
}

QPoint AvatarBadgeSkip(QPoint skip) {
	return CircleAvatars() ? skip : QPoint();
}

bool PaintAvatarOutline(
		QPainter &p,
		const QRectF &rect,
		const std::vector<Ui::OutlineSegment> &segments,
		float64 fromFullProgress) {
	if (CircleAvatars()) {
		return false;
	}
	p.setBrush(Qt::NoBrush);
	const auto path = OutlinePath(rect, AvatarRadius(rect.width()));
	const auto count = std::min(
		int(segments.size()),
		Ui::kOutlineSegmentsMax);
	if (count == 1) {
		p.setPen(QPen(segments.front().brush, segments.front().width));
		p.drawPath(path);
		return true;
	}
	const auto length = path.length();
	const auto toLength = [&](float64 arc) {
		return arc * length / arc::kFullLength;
	};
	const auto small = 160.;
	const auto full = float64(arc::kFullLength);
	const auto separator = (full > 1.1 * small * count)
		? small
		: (full / (count * 1.1));
	const auto left = full - (separator * count);
	const auto part = left / float64(count);
	const auto spin = separator * (1. - fromFullProgress);

	auto start = (separator / 2) + (3. * spin);
	for (auto i = 0; i != count;) {
		const auto &segment = segments[count - (++i)];
		if (!segment.width) {
			start += part + separator;
			continue;
		}
		const auto from = start;
		const auto till = start + part;
		auto added = spin;
		for (; i != count;) {
			start += part + separator;
			const auto &next = segments[count - (++i)];
			if (next.width) {
				--i;
				break;
			}
			added += (separator + part) * (1. - fromFullProgress);
		}
		StrokePart(
			p,
			path,
			length,
			QPen(segment.brush, segment.width, Qt::SolidLine, Qt::RoundCap),
			toLength(from),
			toLength(till + added - from));
	}
	return true;
}

} // namespace Tele
