#include "tele/tele_mascot.h"

#include "base/random.h"
#include "base/timer.h"
#include "lottie/lottie_icon.h"
#include "settings/settings_common.h"
#include "ui/effects/animations.h"
#include "ui/power_saving.h"
#include "ui/style/style_core_icon.h"
#include "ui/widgets/labels.h"
#include "ui/wrap/vertical_layout.h"
#include "ui/painter.h"
#include "ui/rp_widget.h"
#include "styles/style_settings.h"
#include "styles/style_widgets.h"

#include <QtGui/QCursor>

namespace Tele {
namespace {

constexpr char kSettingsIcon[] =
	"SVG:<svg xmlns=\"http://www.w3.org/2000/svg\" viewBox=\"20.84 9.21 48"
	"7.65 487.65\"><path fill=\"#fff\" d=\"M114.35 348.06C104.32 332.28 96."
	"27 315.54 91.04 297.55C67.86 217.73 100.49 131.78 171.12 87.81C215"
	".87 59.95 271.69 52.58 322.16 67.73C359.59 78.97 393.02 102.26 416"
	".59 133.43C437.3 160.81 450.06 193.87 453.22 228.04C456.24 260.73 "
	"450.42 294.03 436.43 323.75C402.81 395.17 327.29 437.67 248.78 429"
	".08C232 427.24 215.86 422.93 200.12 416.91C190.98 420.29 182.49 42"
	"5.13 173.36 428.51C159.77 433.51 145.72 437.19 131.56 440.11C113.2"
	" 443.9 94.52 446.41 75.74 446.04C75.4 445.75 75.27 445.38 75.37 44"
	"4.93C75.7 443.57 76.79 442.29 77.69 441.28C79.41 439.34 81.4 437.3"
	"3 83.02 435.22C85.73 431.71 81.65 436.91 83.7 434.01C86.6 429.94 8"
	"9.21 426.17 91.84 421.8C96.46 414.1 99.86 405.83 102.86 397.4C108."
	"64 381.12 112.27 365.17 114.35 348.06ZM246.68 198.03C234.29 198.24"
	" 225.41 206.67 224.98 219.16C224.5 232.92 224.04 246.7 223.61 260."
	"45C223.39 267.61 227.55 274.35 233.41 278.18C236.46 280.18 240.24 "
	"281.35 243.89 281.4C256.21 281.61 265.17 272.38 265.6 260.27C266.0"
	"7 246.52 266.55 232.75 266.97 218.99C267.32 207.49 257.66 198.77 2"
	"46.68 198.03ZM339.27 201.13C329.02 201.3 320.22 207.42 318.1 217.8"
	"1C317.52 220.65 317.61 223.67 317.51 226.52C317.1 238.9 316.67 251"
	".27 316.29 263.64C316.06 270.77 320.21 277.48 326.04 281.3C329.07 "
	"283.29 332.85 284.45 336.48 284.51C345.79 284.66 354.35 278.85 357"
	".15 269.85C358.23 266.35 358.12 262.76 358.24 259.12C358.65 246.74"
	" 359.1 234.38 359.48 222C359.83 210.55 350.21 201.87 339.27 201.13"
	"Z\"/></svg>";

constexpr char kLookEmpty[] =
	"SVG:<svg xmlns=\"http://www.w3.org/2000/svg\" viewBox=\"72.97 58.64 3"
	"83.4 388.8\"><path fill=\"#fff\" d=\"M114.35 348.06C104.32 332.28 96.2"
	"7 315.54 91.04 297.55C67.86 217.73 100.49 131.78 171.12 87.81C215."
	"87 59.95 271.69 52.58 322.16 67.73C359.59 78.97 393.02 102.26 416."
	"59 133.43C437.3 160.81 450.06 193.87 453.22 228.04C456.24 260.73 4"
	"50.42 294.03 436.43 323.75C402.81 395.17 327.29 437.67 248.78 429."
	"08C232 427.24 215.86 422.93 200.12 416.91C190.98 420.29 182.49 425"
	".13 173.36 428.51C159.77 433.51 145.72 437.19 131.56 440.11C113.2 "
	"443.9 94.52 446.41 75.74 446.04C75.4 445.75 75.27 445.38 75.37 444"
	".93C75.7 443.57 76.79 442.29 77.69 441.28C79.41 439.34 81.4 437.33"
	" 83.02 435.22C85.73 431.71 81.65 436.91 83.7 434.01C86.6 429.94 89"
	".21 426.17 91.84 421.8C96.46 414.1 99.86 405.83 102.86 397.4C108.6"
	"4 381.12 112.27 365.17 114.35 348.06ZM246.68 198.03C234.29 198.24 "
	"225.41 206.67 224.98 219.16C224.5 232.92 224.04 246.7 223.61 260.4"
	"5C223.39 267.61 227.55 274.35 233.41 278.18C236.46 280.18 240.24 2"
	"81.35 243.89 281.4C256.21 281.61 265.17 272.38 265.6 260.27C266.07"
	" 246.52 266.55 232.75 266.97 218.99C267.32 207.49 257.66 198.77 24"
	"6.68 198.03ZM339.27 201.13C329.02 201.3 320.22 207.42 318.1 217.81"
	"C317.52 220.65 317.61 223.67 317.51 226.52C317.1 238.9 316.67 251."
	"27 316.29 263.64C316.06 270.77 320.21 277.48 326.04 281.3C329.07 2"
	"83.29 332.85 284.45 336.48 284.51C345.79 284.66 354.35 278.85 357."
	"15 269.85C358.23 266.35 358.12 262.76 358.24 259.12C358.65 246.74 "
	"359.1 234.38 359.48 222C359.83 210.55 350.21 201.87 339.27 201.13Z"
	"\"/></svg>";

constexpr char kConfusedEmpty[] =
	"SVG:<svg xmlns=\"http://www.w3.org/2000/svg\" viewBox=\"79.49 7.16 40"
	"5 496.8\"><path fill=\"#fff\" d=\"M131.95 397.92C119.35 384.1 108.55 3"
	"69.01 100.3 352.18C63.71 277.55 81.05 187.28 143.05 131.78C182.32 "
	"96.63 236.05 79.75 288.37 85.98C327.18 90.6 364.11 107.78 392.71 1"
	"34.42C417.81 157.83 436.08 188.2 445.08 221.32C453.7 253.02 453.7 "
	"286.81 445.04 318.49C424.22 394.64 357.15 449.52 278.34 454.58C261"
	".49 455.66 244.84 454.19 228.31 450.97C219.89 455.86 212.36 462.11"
	" 203.94 467C191.43 474.26 178.22 480.3 164.77 485.63C147.34 492.53"
	" 129.37 498.22 110.81 501.1C110.43 500.87 110.23 500.51 110.26 500"
	".06C110.34 498.67 111.19 497.21 111.9 496.05C113.25 493.85 114.87 "
	"491.53 116.1 489.18C118.17 485.25 115.05 491.07 116.58 487.86C118."
	"73 483.35 120.66 479.21 122.5 474.45C125.73 466.07 127.63 457.33 1"
	"29.13 448.51C131.98 431.75 133.08 414.89 131.95 397.92ZM287.84 204"
	".67C275.98 206.54 267.55 216.16 269.25 228.49C271.64 245.74 274.07"
	" 262.98 276.51 280.22C277.69 288.58 283.83 295.32 291.91 297.61C29"
	"5.96 298.76 300.44 298.48 304.37 297.09C312.9 294.07 318.66 285.57"
	" 318.31 276.52C317.6 258.4 313.39 240.58 310.85 222.63C310.65 221."
	"22 310.32 219.83 309.84 218.5C306.55 209.24 297.42 203.98 287.84 2"
	"04.67ZM198.38 233.81C186.61 235.67 178.26 245.21 179.93 257.43C181"
	".18 266.49 182.46 275.55 183.77 284.62C184.7 291.02 189.33 297.01 "
	"195.16 299.73C198.89 301.48 203.09 302.29 207.19 301.64C218.43 299"
	".87 226.48 289.51 224.92 278.11C223.67 269.05 222.39 259.99 221.09"
	" 250.92C220.21 244.88 216.11 239.4 210.89 236.42C207.02 234.22 202"
	".78 233.49 198.38 233.81ZM432.26 48.93C432.58 51.22 433.31 53.51 4"
	"32.85 55.83C431.26 63.9 420.2 65.39 416.54 58C415 54.91 414.88 50."
	"75 414.69 47.38C414.13 37.46 417.11 27.12 424.18 19.93C428.76 15.2"
	"6 434.7 12.28 441.05 10.89C456.21 7.59 470.12 13.66 477.74 27.16C4"
	"80.04 31.25 481.81 36.07 482.46 40.72C483.68 49.59 479.55 57.02 47"
	"3.51 63.22C470.68 66.11 467.03 69.03 464.85 72.57C463.05 75.5 464."
	"97 78.71 463.49 81.8C461.17 86.65 455.13 88.62 450.56 85.44C447.64"
	" 83.41 446.78 80.13 446.57 76.73C445.89 65.44 453.77 58.5 461.05 5"
	"1.09C462.65 49.46 464.77 47.34 465.26 44.99C465.6 43.36 464.92 41."
	"61 464.43 40.08C463.21 36.25 461.14 32.52 457.87 30.09C450.47 24.5"
	"9 438.35 27.59 434.1 35.59C431.93 39.65 431.84 44.46 432.26 48.93Z"
	"M471.37 105.01C474.46 118 455.82 122.96 452.22 110.58C448.63 98.2 "
	"467.02 92.4 471.37 105.01Z\"/></svg>";


constexpr auto kBubbleLeft = 426.5;
constexpr auto kBubbleTop = 330.02;
constexpr auto kBubbleWidth = 264.35;
constexpr auto kBubbleHeight = 279.36;
constexpr auto kEyeLeftX = 526.19;
constexpr auto kEyeRightX = 592.19;
constexpr auto kEyeOpen = QRectF(-14.935, -29.685, 29.87, 59.37);
constexpr auto kEyeClosed = QRectF(-21.655, -10.755, 43.31, 21.51);
constexpr auto kEyeOpenY = 458.565;
constexpr auto kEyeClosedY = 470.565;
constexpr auto kEyeReach = 16.;
constexpr auto kPollDelay = crl::time(50);
constexpr auto kFollowTau = 70.;
constexpr auto kBlinkDuration = crl::time(220);
constexpr auto kBlinkMin = crl::time(2500);
constexpr auto kBlinkSpread = 3500;

using style::internal::IconMask;
using style::internal::MonoIcon;

template <std::size_t N>
[[nodiscard]] IconMask MakeMask(const char (&svg)[N], QSize size) {
	return IconMask(reinterpret_cast<const uchar (&)[N - 1]>(svg), size);
}

[[nodiscard]] const style::icon &EmptyIcon(MascotFace face) {
	static const auto lookMask = MakeMask(kLookEmpty, QSize(71, 72));
	static const auto confusedMask = MakeMask(
		kConfusedEmpty,
		QSize(75, 92));
	static const auto look = style::icon(
		std::in_place,
		MonoIcon{ &lookMask, st::windowSubTextFg, QMargins() });
	static const auto confused = style::icon(
		std::in_place,
		MonoIcon{ &confusedMask, st::windowSubTextFg, QMargins() });
	return (face == MascotFace::Confused) ? confused : look;
}

[[nodiscard]] float64 Mix(float64 from, float64 to, float64 progress) {
	return from + (to - from) * progress;
}

[[nodiscard]] bool StaticMascots() {
	return anim::Disabled() || PowerSaving::On(PowerSaving::kAnimations);
}

class WatchingMascot final : public Ui::RpWidget {
public:
	explicit WatchingMascot(QWidget *parent);

protected:
	void paintEvent(QPaintEvent *e) override;

private:
	[[nodiscard]] QRectF bubbleRect() const;
	[[nodiscard]] QPointF lookTarget() const;
	void poll();
	void follow(crl::time now);
	void blink();
	void scheduleBlink();

	base::Timer _poll;
	base::Timer _blinkTimer;
	Ui::Animations::Basic _follow;
	Ui::Animations::Simple _blink;
	QPointF _eyes;
	QPointF _target;
	crl::time _followed = 0;

};

WatchingMascot::WatchingMascot(QWidget *parent)
: RpWidget(parent)
, _poll([=] { poll(); })
, _blinkTimer([=] { blink(); })
, _follow([=](crl::time now) { follow(now); }) {
	resize(width(), style::ConvertScale(72));
	if (!StaticMascots()) {
		_poll.callEach(kPollDelay);
		scheduleBlink();
	}
}

QRectF WatchingMascot::bubbleRect() const {
	const auto h = float64(height());
	const auto w = h * kBubbleWidth / kBubbleHeight;
	return QRectF((width() - w) / 2., 0., w, h);
}

QPointF WatchingMascot::lookTarget() const {
	const auto rect = bubbleRect();
	const auto scale = rect.height() / kBubbleHeight;
	const auto eyes = QPointF(
		rect.x() + ((kEyeLeftX + kEyeRightX) / 2. - kBubbleLeft) * scale,
		rect.y() + (kEyeOpenY - kBubbleTop) * scale);
	const auto delta = QPointF(mapFromGlobal(QCursor::pos())) - eyes;
	const auto distance = std::hypot(delta.x(), delta.y());
	if (distance < 1.) {
		return {};
	}
	const auto reach = kEyeReach
		* std::min(distance / (rect.height() * 1.5), 1.);
	return delta * (reach / distance);
}

void WatchingMascot::poll() {
	if (!isVisible()) {
		return;
	}
	const auto target = lookTarget();
	if (target == _target) {
		return;
	}
	_target = target;
	if (!_follow.animating()) {
		_followed = crl::now();
		_follow.start();
	}
}

void WatchingMascot::follow(crl::time now) {
	const auto elapsed = float64(now - std::exchange(_followed, now));
	const auto progress = 1. - std::exp(-elapsed / kFollowTau);
	_eyes += (_target - _eyes) * progress;
	const auto left = _target - _eyes;
	if (std::abs(left.x()) < 0.05 && std::abs(left.y()) < 0.05) {
		_eyes = _target;
		_follow.stop();
	}
	update();
}

void WatchingMascot::blink() {
	_blink.start([=] { update(); }, 0., 1., kBlinkDuration);
	scheduleBlink();
}

void WatchingMascot::scheduleBlink() {
	_blinkTimer.callOnce(kBlinkMin + base::RandomIndex(kBlinkSpread));
}

void WatchingMascot::paintEvent(QPaintEvent *e) {
	auto p = QPainter(this);
	auto hq = PainterHighQualityEnabler(p);
	const auto rect = bubbleRect();
	const auto scale = rect.height() / kBubbleHeight;
	p.translate(rect.topLeft());
	p.scale(scale, scale);
	p.translate(-kBubbleLeft, -kBubbleTop);

	auto gradient = QLinearGradient(
		0.,
		kBubbleTop,
		0.,
		kBubbleTop + kBubbleHeight);
	gradient.setColorAt(0., QColor(0x3C, 0xB0, 0xED));
	gradient.setColorAt(1., QColor(0x22, 0x91, 0xD9));
	p.fillPath(MascotBubble(), gradient);

	const auto progress = _blink.value(0.);
	const auto closed = 1. - std::abs(2. * progress - 1.);
	const auto shape = QRectF(
		Mix(kEyeOpen.x(), kEyeClosed.x(), closed),
		Mix(kEyeOpen.y(), kEyeClosed.y(), closed),
		Mix(kEyeOpen.width(), kEyeClosed.width(), closed),
		Mix(kEyeOpen.height(), kEyeClosed.height(), closed));
	const auto radius = std::min(shape.width(), shape.height()) / 2.;
	const auto y = Mix(kEyeOpenY, kEyeClosedY, closed);
	p.setPen(Qt::NoPen);
	p.setBrush(QColor(0x17, 0x21, 0x2D));
	for (const auto x : { kEyeLeftX, kEyeRightX }) {
		p.drawRoundedRect(
			shape.translated(QPointF(x, y) + _eyes),
			radius,
			radius);
	}
}

} // namespace

const style::icon &MascotSettingsIcon() {
	static const auto mask = MakeMask(kSettingsIcon, QSize(24, 24));
	static const auto icon = style::icon(
		std::in_place,
		MonoIcon{ &mask, st::menuIconColor, QMargins() });
	return icon;
}

object_ptr<Ui::RpWidget> MakeMascotEmptyState(
		not_null<QWidget*> parent,
		MascotFace face,
		rpl::producer<QString> text,
		const style::FlatLabel &st) {
	auto result = object_ptr<Ui::VerticalLayout>(parent);
	const auto layout = result.data();
	const auto &icon = EmptyIcon(face);
	const auto mascot = layout->add(object_ptr<Ui::RpWidget>(layout));
	mascot->resize(mascot->width(), icon.height());
	mascot->paintRequest() | rpl::on_next([=, &icon] {
		auto p = QPainter(mascot);
		icon.paint(
			p,
			(mascot->width() - icon.width()) / 2,
			0,
			mascot->width());
	}, mascot->lifetime());
	const auto centered = layout->lifetime().make_state<style::FlatLabel>(st);
	centered->align = style::al_top;
	layout->add(
		object_ptr<Ui::FlatLabel>(layout, std::move(text), *centered),
		QMargins(0, st::normalFont->height, 0, 0),
		style::al_top)->setTryMakeSimilarLines(true);
	return result;
}

QPainterPath MascotBubble() {
	auto result = QPainterPath(QPointF(451.62, 538.75));
	result.cubicTo(450.85, 550.33, 448.26, 563.58, 444.62, 574.12);
	result.cubicTo(442.87, 580.18, 440.33, 586.2, 437.38, 591.75);
	result.cubicTo(435.56, 594.78, 434.09, 597.73, 431.88, 600.62);
	result.cubicTo(431.33, 602.54, 424.72, 608.16, 426.5, 609.38);
	result.cubicTo(441.15, 609.29, 456.77, 606.24, 470.38, 602.75);
	result.cubicTo(477.76, 600.94, 485.26, 598.49, 492.25, 595.75);
	result.cubicTo(499.8, 593.38, 506.8, 588.57, 514.12, 586.12);
	const auto center = QPointF(559.09, 461.78);
	const auto radius = 131.76;
	const auto angle = [&](QPointF point) {
		return std::atan2(
			center.y() - point.y(),
			point.x() - center.x()) * 180. / M_PI;
	};
	const auto from = angle({ 514.12, 586.12 });
	auto sweep = angle({ 451.62, 538.75 }) - from;
	while (sweep <= 0.) {
		sweep += 360.;
	}
	result.arcTo(
		QRectF(
			center.x() - radius,
			center.y() - radius,
			radius * 2.,
			radius * 2.),
		from,
		sweep);
	result.closeSubpath();
	return result;
}

MascotHeader MakeHappyMascotHeader(not_null<QWidget*> parent) {
	const auto size = st::settingsCloudPasswordIconSize;
	auto icon = Settings::CreateLottieIcon(
		parent,
		{
			.path = u":/tele/mascot/happy.tgs"_q,
			.sizeOverride = { size, size },
		},
		st::settingsFilterIconPadding);
	return {
		.widget = std::move(icon.widget),
		.play = [animate = std::move(icon.animate)] {
			if (!StaticMascots()
				&& !PowerSaving::On(PowerSaving::kStickersChat)) {
				animate(anim::repeat::once);
			}
		},
	};
}

object_ptr<Ui::RpWidget> MakeWatchingMascot(not_null<QWidget*> parent) {
	return object_ptr<WatchingMascot>(parent.get());
}

} // namespace Tele
