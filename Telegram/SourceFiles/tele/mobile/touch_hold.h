#pragma once

namespace Tele::Mobile {

[[nodiscard]] crl::time HoldTime();

void PressHold(const void *key, int width, Fn<void()> repaint);
void ReleaseHold();

class HeldTransform final {
public:
	HeldTransform(
		QPainter &p,
		const void *key,
		QRect rect,
		const QBrush &under = Qt::NoBrush);
	~HeldTransform();

	HeldTransform(const HeldTransform &other) = delete;
	HeldTransform &operator=(const HeldTransform &other) = delete;

private:
	QPainter *_p = nullptr;

};

void DragIntoPopup(not_null<QWidget*> popup, QPoint start);

} // namespace Tele::Mobile
