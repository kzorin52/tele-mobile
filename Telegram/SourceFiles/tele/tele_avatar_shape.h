#pragma once

#include "ui/image/image_prepare.h"

namespace Ui {
enum class PeerUserpicShape : uint8;
struct OutlineSegment;
} // namespace Ui

namespace Tele {

enum class AvatarShapeKind : uchar {
	Circle,
	Rounded,
	Square,
};

[[nodiscard]] AvatarShapeKind AvatarShape();
[[nodiscard]] bool CircleAvatars();
[[nodiscard]] bool SquareAvatars();

[[nodiscard]] float64 ForumAvatarRadiusMultiplier(float64 upstream);
[[nodiscard]] Ui::PeerUserpicShape AvatarUserpicShape(
	Ui::PeerUserpicShape shape);
[[nodiscard]] float64 AvatarRadius(float64 size);

[[nodiscard]] QImage RoundAvatar(QImage &&image, int radius);
[[nodiscard]] QImage ShapeAvatar(QImage &&image);
[[nodiscard]] QImage ShapeAvatarFrame(QImage frame);
[[nodiscard]] ImageRoundRadius AvatarRoundRadius();
[[nodiscard]] Images::Options AvatarPixOptions();
[[nodiscard]] QPixmap ShapeAvatarPixmap(QPixmap pixmap);
[[nodiscard]] QImage AvatarMask(QSize size);
void DrawAvatarShape(QPainter &p, const QRectF &rect);
[[nodiscard]] QPainterPath AvatarPath(const QRectF &rect);
[[nodiscard]] QPoint AvatarBadgeSkip(QPoint skip);

[[nodiscard]] bool PaintAvatarOutline(
	QPainter &p,
	const QRectF &rect,
	const std::vector<Ui::OutlineSegment> &segments,
	float64 fromFullProgress);

} // namespace Tele
