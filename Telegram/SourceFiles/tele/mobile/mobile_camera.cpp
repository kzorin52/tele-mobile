#include "tele/mobile/mobile_camera.h"

#include "base/platform/base_platform_haptic.h"
#include "base/platform/base_platform_info.h"
#include "base/unique_qptr.h"
#include "tele/tele_lowercase.h"
#include "ui/controls/round_video_recorder.h"
#include "ui/painter.h"
#include "ui/rp_widget.h"
#include "webrtc/platform/webrtc_platform_call_audio.h"
#include "styles/style_chat.h"
#include "styles/style_mobile_touch.h"

#include <tgcalls/VideoCaptureInterface.h>

#include <QtGui/QTouchEvent>

namespace Tele::Mobile {
namespace {

const auto kFrontCamera = QString::fromLatin1(
	Webrtc::Platform::kPhoneFrontCameraId);
const auto kBackCamera = QString::fromLatin1(
	Webrtc::Platform::kPhoneBackCameraId);

[[nodiscard]] rpl::variable<bool> &BackCamera() {
	static auto result = rpl::variable<bool>(false);
	return result;
}

class CameraSwitch final : public Ui::RpWidget {
public:
	CameraSwitch(not_null<QWidget*> parent, Fn<void()> clicked);

protected:
	bool eventHook(QEvent *e) override;
	void paintEvent(QPaintEvent *e) override;
	void mousePressEvent(QMouseEvent *e) override;
	void mouseReleaseEvent(QMouseEvent *e) override;

private:
	void released(QPoint position);

	const Fn<void()> _clicked;

};

CameraSwitch::CameraSwitch(not_null<QWidget*> parent, Fn<void()> clicked)
: RpWidget(parent)
, _clicked(std::move(clicked)) {
	setAttribute(Qt::WA_AcceptTouchEvents);
	setAccessibleName(Lower(u"Switch camera"_q));
	resize(st::mobileTouchTarget, st::mobileTouchTarget);
}

bool CameraSwitch::eventHook(QEvent *e) {
	const auto type = e->type();
	if (type == QEvent::TouchBegin || type == QEvent::TouchUpdate) {
		e->accept();
		return true;
	} else if (type == QEvent::TouchEnd) {
		const auto &points = static_cast<QTouchEvent*>(e)->points();
		if (!points.isEmpty()) {
			released(points.front().position().toPoint());
		}
		e->accept();
		return true;
	}
	return RpWidget::eventHook(e);
}

void CameraSwitch::mousePressEvent(QMouseEvent *e) {
	e->accept();
}

void CameraSwitch::mouseReleaseEvent(QMouseEvent *e) {
	released(e->pos());
}

void CameraSwitch::released(QPoint position) {
	if (rect().contains(position)) {
		base::Platform::Haptic();
		_clicked();
	}
}

void CameraSwitch::paintEvent(QPaintEvent *e) {
	auto p = QPainter(this);
	auto hq = PainterHighQualityEnabler(p);
	p.setPen(Qt::NoPen);
	p.setBrush(st::msgDateImgBg);
	p.drawEllipse(rect());

	const auto stroke = width() / 22.;
	const auto radius = width() / 4.5;
	const auto tip = radius * 0.4;
	const auto arc = QRectF(-radius, -radius, 2 * radius, 2 * radius);
	p.translate(QRectF(rect()).center());
	p.setPen(QPen(
		st::msgDateImgFg,
		stroke,
		Qt::SolidLine,
		Qt::RoundCap,
		Qt::RoundJoin));
	p.setBrush(Qt::NoBrush);
	for (auto i = 0; i != 2; ++i) {
		p.drawArc(arc, 35 * 16, 140 * 16);
		const auto end = QPointF(-radius, 0.);
		p.drawPolyline(QPolygonF{
			end + QPointF(-tip, -tip),
			end,
			end + QPointF(tip, -tip),
		});
		p.rotate(180.);
	}
}

} // namespace

void CameraChosen(const QString &id) {
	if constexpr (Platform::IsMobile()) {
		BackCamera() = id.startsWith(kBackCamera);
	}
}

std::optional<QString> CameraId() {
	return !Platform::IsMobile()
		? std::optional<QString>()
		: BackCamera().current()
		? kBackCamera
		: kFrontCamera;
}

bool CameraMirrored() {
	return !BackCamera().current();
}

void SetupRoundCamera(
		not_null<Ui::RoundVideoRecorder*> recorder,
		not_null<Ui::RpWidget*> container,
		std::shared_ptr<tgcalls::VideoCaptureInterface> capturer) {
	if constexpr (!Platform::IsMobile()) {
		return;
	}
	BackCamera().value(
	) | rpl::on_next([=](bool back) {
		recorder->setMirrored(!back);
	}, recorder->lifetime());

	const auto button = recorder->lifetime().make_state<
		base::unique_qptr<CameraSwitch>
	>(base::make_unique_q<CameraSwitch>(container, [=] {
		BackCamera() = !BackCamera().current();
		capturer->switchToDevice(CameraId()->toStdString(), false);
	}))->get();
	container->sizeValue(
	) | rpl::on_next([=](QSize size) {
		const auto preview = style::centerrect(
			QRect(QPoint(), size),
			QRect(0, 0, recorder->previewSize(), recorder->previewSize()));
		button->move(
			(size.width() - button->width()) / 2,
			std::min(
				preview.y() + preview.height() + button->height() / 2,
				size.height() - button->height()));
	}, button->lifetime());
	recorder->capturingValue(
	) | rpl::on_next([=](bool capturing) {
		button->setVisible(capturing);
		if (capturing) {
			button->raise();
		}
	}, button->lifetime());
}

} // namespace Tele::Mobile
