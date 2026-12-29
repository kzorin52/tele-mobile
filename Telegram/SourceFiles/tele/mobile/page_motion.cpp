#include "tele/mobile/page_motion.h"

#include "base/event_filter.h"
#include "chat_helpers/tabbed_selector.h"
#include "core/application.h"
#include "dialogs/ui/dialogs_stories_list.h"
#include "history/view/history_view_list_widget.h"
#include "mainwidget.h"
#include "mainwindow.h"
#include "tele/mobile/mobile_mode.h"
#include "tele/mobile/mobile_window.h"
#include "tele/mobile/touch_input.h"
#include "ui/effects/animations.h"
#include "ui/painter.h"
#include "ui/rhi/rhi_layer.h"
#include "ui/rp_widget.h"
#include "ui/ui_phone_mode.h"
#include "ui/ui_utility.h"
#include "ui/widgets/continuous_sliders.h"
#include "ui/widgets/elastic_scroll.h"
#include "ui/widgets/scroll_area.h"
#include "ui/widgets/scroll_layer.h"
#include "window/window_controller.h"
#include "window/window_slide_animation.h"
#include "styles/style_basic.h"
#include "styles/style_layers.h"

#include <QtWidgets/QScrollBar>

namespace Tele::Mobile {
namespace {

constexpr auto kSpringResponse = 0.3;
constexpr auto kReleaseDamping = 0.85;
constexpr auto kParallax = 0.3;
constexpr auto kDim = 0.1;
constexpr auto kProjectionTime = 0.35;
constexpr auto kFinishPoints = 187.5;
constexpr auto kFinishShare = 0.5;
constexpr auto kMaxStep = crl::time(34);
constexpr auto kReadyLimit = crl::time(350);
constexpr auto kUnderTexture = 0;
constexpr auto kOverTexture = 1;
constexpr auto kShadowTexture = 2;

struct Point {
	float64 value = 0.;
	float64 velocity = 0.;
};

struct Provider {
	QPointer<QWidget> widget;
	DragProvider drag;
	Fn<std::optional<BackStep>(DragRequest)> back;
	Fn<HorizontalUse(DragRequest)> use;
};

int Suppressed = 0;
std::vector<Provider> Providers;

[[nodiscard]] Point SpringAt(
		Point from,
		float64 target,
		float64 damping,
		float64 time) {
	const auto omega = 2. * M_PI / kSpringResponse;
	const auto a = from.value - target;
	if (damping < 1.) {
		const auto damped = omega * std::sqrt(1. - damping * damping);
		const auto decay = std::exp(-damping * omega * time);
		const auto b = (from.velocity + damping * omega * a) / damped;
		const auto cos = std::cos(damped * time);
		const auto sin = std::sin(damped * time);
		return {
			target + decay * (a * cos + b * sin),
			decay * ((b * damped - damping * omega * a) * cos
				- (a * damped + damping * omega * b) * sin),
		};
	}
	const auto decay = std::exp(-omega * time);
	const auto b = from.velocity + omega * a;
	return {
		target + (a + b * time) * decay,
		(b - omega * (a + b * time)) * decay,
	};
}

struct SnapshotPixel {
	std::shared_ptr<Ui::Rhi::Snapshot> snapshot;
	uint32 pixel = 0xFF000000U;
};

base::flat_map<const uchar*, not_null<SnapshotPixel*>> &SnapshotPixels() {
	static auto result = base::flat_map<const uchar*, not_null<SnapshotPixel*>>();
	return result;
}

[[nodiscard]] QPixmap &LastCaptured() {
	[[maybe_unused]] const auto &destroyedLater = SnapshotPixels();
	static auto result = QPixmap();
	return result;
}

[[nodiscard]] QPixmap Wrap(std::shared_ptr<Ui::Rhi::Snapshot> snapshot) {
	const auto token = new SnapshotPixel{ std::move(snapshot) };
	const auto bits = reinterpret_cast<const uchar*>(&token->pixel);
	SnapshotPixels().emplace(bits, token);
	return QPixmap::fromImage(QImage(
		bits,
		1,
		1,
		sizeof(token->pixel),
		QImage::Format_RGB32,
		[](void *data) {
			const auto token = static_cast<SnapshotPixel*>(data);
			SnapshotPixels().remove(reinterpret_cast<const uchar*>(&token->pixel));
			delete token;
		},
		token), Qt::NoFormatConversion);
}

[[nodiscard]] std::shared_ptr<Ui::Rhi::Snapshot> Unwrap(
		const QPixmap &pixmap) {
	if (pixmap.size() != QSize(1, 1)) {
		return nullptr;
	}
	const auto image = pixmap.toImage();
	const auto i = SnapshotPixels().find(image.constBits());
	return (i != end(SnapshotPixels())) ? i->second->snapshot : nullptr;
}

[[nodiscard]] QImage Opaque(const QPixmap &pixmap, QSize size) {
	const auto full = size * style::DevicePixelRatio();
	if (pixmap.size() == full) {
		auto result = pixmap.toImage().convertToFormat(QImage::Format_RGB32);
		result.setDevicePixelRatio(1.);
		return result;
	}
	auto result = QImage(full, QImage::Format_RGB32);
	result.fill(st::windowBg->c);
	if (pixmap.width() == full.width()) {
		auto image = pixmap.toImage();
		image.setDevicePixelRatio(1.);
		QPainter(&result).drawImage(0, 0, image);
	}
	return result;
}

class Motion final : public Ui::RpWidget {
public:
	Motion(
		not_null<QWidget*> area,
		MotionPages &&pages,
		bool opening,
		Fn<void(bool)> done);
	~Motion();

	[[nodiscard]] Drag drag();
	void run(float64 target, float64 velocity, float64 damping);
	void finish();
	void waitFor(Fn<bool()> ready, bool over, Fn<QPixmap()> capture);
	void becomeBack(Fn<void(bool)> done);

	[[nodiscard]] bool catchable() const;
	[[nodiscard]] bool covers(not_null<QWidget*> widget) const;
	[[nodiscard]] bool grabbedAt(QPoint global) const;
	[[nodiscard]] MotionKind kind() const {
		return _kind;
	}
	[[nodiscard]] Ui::Rhi::Layer *layerCoveringWindow() const {
		return _coversWindow ? _layer.data() : nullptr;
	}

private:
	struct Parts {
		Fn<void(bool over, QRectF to, QPointF from)> page;
		Fn<void(QRectF to, QColor color)> dim;
		Fn<void(QRectF to, float64 opacity)> shadow;
	};

	void paintEvent(QPaintEvent *e) override;
	void showEvent(QShowEvent *e) override;
	void hideEvent(QHideEvent *e) override;

	void setupLayer();
	void watchShownAbove(not_null<QWidget*> parent, QWidget *below);
	void yieldToShownAbove();
	void stopCoveringWindow();
	void setPage(bool over, const QPixmap &page, QSize size);
	[[nodiscard]] bool shownBelow(crl::time now);
	void markShown();
	void enumerate(const Parts &parts) const;
	void redraw();
	[[nodiscard]] QPainterPath roundedPath() const;
	[[nodiscard]] std::vector<Ui::Rhi::LayerQuad> quads() const;

	[[nodiscard]] int span() const;
	void moveTo(float64 progress);
	void release(float64 velocity, bool cancelled);
	bool tick(crl::time now);

	const MotionKind _kind;
	QImage _under;
	QImage _over;
	QSize _overSize;
	QPointer<Ui::Rhi::Layer> _layer;
	const int _radius = 0;
	bool _coversWindow = false;
	const QPoint _position;
	bool _opening = false;
	Fn<void(bool)> _done;
	const Fn<void(float64)> _progress;
	Fn<bool()> _ready;
	Fn<QPixmap()> _capture;
	crl::time _waitTill = 0;
	bool _captureOver = false;
	bool _paintedBelow = false;
	bool _paintingBelow = false;

	Point _state;
	Point _from;
	float64 _target = 0.;
	float64 _damping = 1.;
	crl::time _ticked = 0;
	crl::time _passed = 0;
	bool _running = false;
	Ui::Animations::Basic _animation;

};

QPointer<Motion> Current;

Motion::Motion(
	not_null<QWidget*> area,
	MotionPages &&pages,
	bool opening,
	Fn<void(bool)> done)
: RpWidget(area)
, _kind(pages.kind)
, _overSize(area->size() * style::DevicePixelRatio())
, _radius(pages.radius)
, _coversWindow(!_radius
	&& (_kind == MotionKind::Page || _kind == MotionKind::Tabs)
	&& Ui::Rhi::Layer::Available())
, _position(pages.position)
, _opening(opening)
, _done(std::move(done))
, _progress(std::move(pages.progress))
, _state({ .value = opening ? 1. : 0. })
, _animation([=](crl::time now) { return tick(now); }) {
	setAttribute(Qt::WA_TransparentForMouseEvents);
	if (_coversWindow) {
		setUpdatesEnabled(false);
	} else {
		setAttribute(Qt::WA_OpaquePaintEvent, !_radius);
	}
	setGeometry(area->rect());
	setupLayer();
	const auto sized = (_kind == MotionKind::Menu)
		|| (_kind == MotionKind::Layer);
	if (!pages.under.isNull()) {
		setPage(false, pages.under, area->size());
	}
	if (!pages.over.isNull()) {
		setPage(true, pages.over, sized
			? (pages.over.size() / pages.over.devicePixelRatio())
			: area->size());
	}
	base::install_event_filter(this, area, [=](not_null<QEvent*> e) {
		if (e->type() == QEvent::Resize && area->width() != width()) {
			hide();
			crl::on_main(this, [=] { finish(); });
		}
		return base::EventFilterResult::Continue;
	});
	show();
	raise();
}

Motion::~Motion() {
	delete _layer;
}

void Motion::watchShownAbove(not_null<QWidget*> parent, QWidget *below) {
	const auto watch = [=](not_null<QWidget*> child) {
		if (child == this || child == _layer || child == below) {
			return;
		}
		base::install_event_filter(this, child, [=](not_null<QEvent*> e) {
			const auto type = e->type();
			if (type == QEvent::Show
				|| type == QEvent::Move
				|| type == QEvent::ZOrderChange) {
				yieldToShownAbove();
			}
			return base::EventFilterResult::Continue;
		});
	};
	for (const auto child : parent->children()) {
		if (child->isWidgetType()) {
			watch(static_cast<QWidget*>(child));
		}
	}
	base::install_event_filter(this, parent, [=](not_null<QEvent*> e) {
		if (e->type() == QEvent::ChildAdded) {
			const auto child = static_cast<QChildEvent*>(e.get())->child();
			if (child->isWidgetType()) {
				watch(static_cast<QWidget*>(child));
			}
		}
		return base::EventFilterResult::Continue;
	});
	if (!parent->isWindow()) {
		watchShownAbove(parent->parentWidget(), parent);
	}
}

void Motion::yieldToShownAbove() {
	if (!_coversWindow || isHidden()) {
		return;
	}
	for (auto now = (QWidget*)this; !now->isWindow();) {
		const auto parent = now->parentWidget();
		const auto &list = parent->children();
		for (auto i = list.indexOf(now) + 1; i < list.size(); ++i) {
			const auto widget = qobject_cast<QWidget*>(list[i]);
			if (widget
				&& widget != _layer
				&& !widget->isWindow()
				&& !widget->isHidden()
				&& widget->geometry().intersects(now->geometry())) {
				stopCoveringWindow();
				return;
			}
		}
		now = parent;
	}
}

void Motion::stopCoveringWindow() {
	_coversWindow = false;
	_layer->setAttribute(Qt::WA_AlwaysStackOnTop, false);
	setAttribute(Qt::WA_OpaquePaintEvent);
	setUpdatesEnabled(true);
	parentWidget()->update();
	redraw();
}

void Motion::showEvent(QShowEvent *e) {
	if (_layer && _layer->parentWidget() != this) {
		_layer->show();
		if (_coversWindow) {
			_layer->raise();
			yieldToShownAbove();
		}
	}
}

void Motion::hideEvent(QHideEvent *e) {
	if (_layer && _layer->parentWidget() != this) {
		_layer->hide();
		const auto enoughToFlush = QRect(0, 0, 1, 1);
		parentWidget()->update(enoughToFlush);
	}
}

int Motion::span() const {
	return (_kind == MotionKind::Menu)
		? (_overSize.width() / style::DevicePixelRatio())
		: width();
}

void Motion::moveTo(float64 progress) {
	const auto value = std::clamp(progress, 0., 1.);
	if (_state.value != value) {
		_state.value = value;
		if (_progress) {
			_progress(_opening ? (1. - value) : value);
		}
		redraw();
	}
}

void Motion::redraw() {
	if (_layer) {
		_layer->update();
	} else {
		update();
	}
}

Drag Motion::drag() {
	_animation.stop();
	_running = false;
	const auto start = _state.value;
	return {
		.move = crl::guard(this, [=](float64 shift) {
			const auto delta = shift / span();
			moveTo(start + (_kind == MotionKind::Menu ? -delta : delta));
		}),
		.release = crl::guard(this, [=](float64 velocity, bool cancelled) {
			release(velocity / span(), cancelled);
		}),
	};
}

void Motion::release(float64 velocity, bool cancelled) {
	if (_kind == MotionKind::Menu) {
		velocity = -velocity;
	}
	const auto initial = _opening ? 1. : 0.;
	const auto along = _opening ? -velocity : velocity;
	const auto passed = std::abs(_state.value - initial)
		+ along * kProjectionTime;
	const auto share = std::min(
		style::ConvertScale(kFinishPoints) / span(),
		kFinishShare);
	const auto finished = !cancelled && (passed > share);
	run(
		finished ? (1. - initial) : initial,
		cancelled ? 0. : velocity,
		kReleaseDamping);
}

void Motion::run(float64 target, float64 velocity, float64 damping) {
	_state.velocity = velocity;
	_from = _state;
	_target = target;
	_damping = damping;
	_ticked = _passed = 0;
	_running = true;
	_animation.start();
	redraw();
}

void Motion::waitFor(
		Fn<bool()> ready,
		bool over,
		Fn<QPixmap()> capture) {
	_ready = std::move(ready);
	_captureOver = over;
	_capture = std::move(capture);
	_waitTill = crl::now() + kReadyLimit;
	_animation.start();
	redraw();
}

bool Motion::shownBelow(crl::time now) {
	if (now >= _waitTill) {
		return true;
	} else if (_paintingBelow) {
		return _paintedBelow;
	} else if (!_ready() || Ui::ScrollLayer::Starting()) {
		return false;
	} else if (!_coversWindow) {
		return true;
	}
	_paintingBelow = true;
	redraw();
	return false;
}

bool Motion::tick(crl::time now) {
	if (_ready) {
		if (shownBelow(now)) {
			_ready = nullptr;
			setPage(_captureOver, base::take(_capture)(), size());
			run(_captureOver ? 0. : 1., 0., 1.);
		}
		return true;
	}
	if (!_ticked) {
		return true;
	}
	_passed += std::clamp(now - _ticked, crl::time(0), kMaxStep);
	_ticked = std::max(now, _ticked);
	const auto time = _passed / 1000.;
	const auto next = SpringAt(_from, _target, _damping, time);
	const auto left = _target - next.value;
	const auto crossed = (left * (_target - _from.value) < 0.)
		|| (_from.value == _target);
	const auto settled = (std::abs(left) * span() < 0.5)
		&& (std::abs(next.velocity) * span() < 20.);
	_state.velocity = next.velocity;
	if (crossed || settled || anim::Disabled()) {
		moveTo(_target);
		crl::on_main(this, [=] { finish(); });
		return false;
	}
	moveTo(next.value);
	return true;
}

void Motion::finish() {
	const auto weak = QPointer<Motion>(this);
	const auto committed = _running
		&& (_target != (_opening ? 1. : 0.));
	_animation.stop();
	_running = false;
	if (Current == this) {
		Current = nullptr;
	}
	if (const auto done = base::take(_done)) {
		done(committed);
	}
	if (weak) {
		hide();
		delete _layer;
		deleteLater();
	}
}

void Motion::becomeBack(Fn<void(bool)> done) {
	_opening = false;
	_done = std::move(done);
}

bool Motion::covers(not_null<QWidget*> widget) const {
	const auto area = parentWidget();
	return !_radius
		&& !isHidden()
		&& (!_coversWindow || _running)
		&& (area->isAncestorOf(widget) || area == widget->parentWidget());
}

bool Motion::catchable() const {
	return _running && (_kind == MotionKind::Page) && (_target == 0.);
}

bool Motion::grabbedAt(QPoint global) const {
	const auto local = mapFromGlobal(global);
	return _running
		&& _done
		&& (_kind == MotionKind::Page)
		&& rect().contains(local)
		&& (local.x() >= _state.value * width());
}

void Motion::setupLayer() {
	if (!Ui::Rhi::Layer::Available()) {
		return;
	}
	const auto parent = _coversWindow ? parentWidget() : this;
	if (_coversWindow) {
		watchShownAbove(parent, this);
	}
	_layer = Ui::CreateChild<Ui::Rhi::Layer>(parent, [=] {
		markShown();
		_paintedBelow = _paintingBelow;
		_layer->setQuads(quads());
	});
	_layer->setAttribute(Qt::WA_AlwaysStackOnTop, _coversWindow);
	_layer->setGeometry(rect());
	if (_radius) {
		_layer->setPunch([=](QPainter &p) {
			p.setRenderHint(QPainter::Antialiasing);
			p.setCompositionMode(QPainter::CompositionMode_Source);
			p.fillPath(roundedPath(), Qt::transparent);
		});
	}
	const auto shadow = st::slideShadow.size() * style::DevicePixelRatio();
	auto image = QImage(shadow, QImage::Format_ARGB32_Premultiplied);
	image.setDevicePixelRatio(style::DevicePixelRatio());
	image.fill(Qt::transparent);
	{
		auto p = QPainter(&image);
		st::slideShadow.paint(p, 0, 0, st::slideShadow.width());
	}
	image.setDevicePixelRatio(1.);
	_layer->resetTexture(kShadowTexture, shadow);
	_layer->upload(kShadowTexture, QPoint(), std::move(image));
}

void Motion::setPage(bool over, const QPixmap &page, QSize size) {
	const auto index = over ? kOverTexture : kUnderTexture;
	auto snapshot = _layer ? Unwrap(page) : nullptr;
	if (snapshot
		&& !snapshot->lost()
		&& snapshot->size() == size * style::DevicePixelRatio()) {
		if (over) {
			_overSize = snapshot->size();
		}
		_layer->showSnapshot(index, std::move(snapshot));
		return;
	}
	auto image = Opaque(snapshot ? QPixmap() : page, size);
	if (over) {
		_overSize = image.size();
	}
	if (_layer) {
		_layer->resetTexture(index, image.size());
		_layer->upload(index, QPoint(), std::move(image));
	} else {
		(over ? _over : _under) = std::move(image);
	}
}

QPainterPath Motion::roundedPath() const {
	auto result = QPainterPath();
	result.addRoundedRect(
		rect().marginsAdded({ 0, 0, 0, _radius }),
		_radius,
		_radius);
	return result;
}

void Motion::markShown() {
	if (_running && !_ticked) {
		_ticked = crl::now();
	}
}

std::vector<Ui::Rhi::LayerQuad> Motion::quads() const {
	auto result = std::vector<Ui::Rhi::LayerQuad>();
	enumerate({
		.page = [&](bool over, QRectF to, QPointF from) {
			result.push_back({
				.texture = over ? kOverTexture : kUnderTexture,
				.to = to,
				.from = QRectF(from, to.size()),
				.blend = false,
			});
		},
		.dim = [&](QRectF to, QColor color) {
			result.push_back({
				.to = to,
				.from = QRectF(0., 0., 1., 1.),
				.color = color,
			});
		},
		.shadow = [&](QRectF to, float64 opacity) {
			const auto size = st::slideShadow.size()
				* style::DevicePixelRatio();
			auto color = QColor(255, 255, 255);
			color.setAlphaF(opacity);
			result.push_back({
				.texture = kShadowTexture,
				.to = to,
				.from = QRectF(QRect(QPoint(), size)),
				.color = color,
			});
		},
	});
	return result;
}

void Motion::enumerate(const Parts &parts) const {
	const auto ratio = style::DevicePixelRatio();
	const auto full = QSizeF(size() * ratio);
	const auto progress = _state.value;
	const auto place = [&](float64 position) {
		return _layer ? position : base::SafeRound(position);
	};
	if (_kind == MotionKind::Menu) {
		const auto hidden = place(_overSize.width() * progress);
		const auto shown = _overSize.width() - hidden;
		const auto rest = QRectF(
			shown,
			0.,
			full.width() - shown,
			full.height());
		parts.page(false, rest, rest.topLeft());
		auto dim = st::layerBg->c;
		dim.setAlphaF(dim.alphaF() * (1. - progress));
		parts.dim(rest, dim);
		parts.page(
			true,
			QRectF(0., 0., shown, _overSize.height()),
			QPointF(hidden, 0.));
		return;
	}
	const auto left = place(full.width() * progress);
	if (_kind == MotionKind::Layer) {
		parts.page(false, QRectF(QPointF(), full), QPointF());
		auto dim = st::layerBg->c;
		dim.setAlphaF(dim.alphaF() * (1. - progress));
		parts.dim(QRectF(QPointF(), full), dim);
		parts.page(
			true,
			QRectF(
				QPointF(_position * ratio) + QPointF(left, 0.),
				QSizeF(_overSize)),
			QPointF());
		return;
	}
	const auto flat = (_kind == MotionKind::Tabs);
	if (left > 0) {
		const auto offset = place(
			full.width() * (1. - progress) * (flat ? 1. : kParallax));
		const auto to = QRectF(0., 0., left, full.height());
		parts.page(false, to, QPointF(offset, 0.));
		if (!flat) {
			parts.dim(
				to,
				QColor(0, 0, 0, int(255 * kDim * (1. - progress))));
			const auto shadow = st::slideShadow.width();
			parts.shadow(
				QRectF(
					left - shadow * ratio,
					0.,
					shadow * ratio,
					full.height()),
				1. - progress);
		}
	}
	if (left < full.width()) {
		parts.page(
			true,
			QRectF(left, 0., full.width() - left, full.height()),
			QPointF());
	}
}

void Motion::paintEvent(QPaintEvent *e) {
	if (_layer) {
		return;
	}
	markShown();
	auto p = QPainter(this);
	const auto ratio = style::DevicePixelRatio();
	if (_radius) {
		p.setRenderHint(QPainter::Antialiasing);
		p.setClipPath(roundedPath());
	}
	p.scale(1. / ratio, 1. / ratio);
	enumerate({
		.page = [&](bool over, QRectF to, QPointF from) {
			const auto &image = over ? _over : _under;
			p.drawImage(to.topLeft(), image, QRectF(from, to.size()));
		},
		.dim = [&](QRectF to, QColor color) {
			p.fillRect(to, color);
		},
		.shadow = [&](QRectF to, float64 opacity) {
			p.save();
			p.scale(ratio, ratio);
			p.setOpacity(opacity);
			st::slideShadow.fill(
				p,
				QRectF(to.topLeft() / ratio, to.size() / ratio).toRect());
			p.restore();
		},
	});
}

[[nodiscard]] bool TakesHorizontal(QWidget *widget) {
	if (const auto scroll = dynamic_cast<Ui::ScrollArea*>(widget)) {
		return scroll->horizontalScrollBar()->maximum() > 0;
	} else if (const auto scroll = dynamic_cast<Ui::ElasticScroll*>(widget)) {
		return scroll->scrollLeftMax() > 0;
	}
	return dynamic_cast<Dialogs::Stories::List*>(widget)
		|| dynamic_cast<ChatHelpers::TabbedSelector*>(widget);
}

struct PageOwner {
	not_null<QWidget*> area;
	MainWindow *window = nullptr;
	int radius = 0;
};

[[nodiscard]] PageOwner OwnerOf(not_null<QWidget*> inside) {
	const auto window = dynamic_cast<MainWindow*>(inside->window());
	if (!window) {
		return { inside->window() };
	}
	for (auto now = inside.get(); now; now = now->parentWidget()) {
		if (dynamic_cast<Ui::LayerWidget*>(now)) {
			return { inside, window, st::boxRadius };
		}
	}
	return { window->bodyWidget(), window };
}

[[nodiscard]] bool ShowsLayers(not_null<QWidget*> body) {
	return ranges::any_of(body->children(), [](QObject *child) {
		const auto stack = dynamic_cast<Ui::LayerStackWidget*>(child);
		return stack && !stack->isHidden();
	});
}

[[nodiscard]] QPixmap CaptureLastFrame(not_null<MainWindow*> window) {
	const auto visible = Current && !Current->isHidden();
	const auto above = visible ? Current->layerCoveringWindow() : nullptr;
	const auto body = window->bodyWidget();
	if (anim::Disabled()
		|| (visible && !above)
		|| body->size() != window->size()
		|| ShowsLayers(body)) {
		return QPixmap();
	}
	auto snapshot = Ui::Rhi::Snapshot::Take(window, above);
	return snapshot ? Wrap(std::move(snapshot)) : QPixmap();
}

[[nodiscard]] QPixmap Capture(const PageOwner &owner) {
	if (owner.window && !owner.radius) {
		if (auto shown = CaptureLastFrame(owner.window); !shown.isNull()) {
			return shown;
		}
	}
	const auto visible = Current && !Current->isHidden();
	if (visible) {
		Current->hide();
	}
	auto result = (owner.window && !owner.radius)
		? CaptureWindow(owner.window)
		: Ui::GrabWidget(owner.area);
	if (visible) {
		Current->show();
	}
	return result;
}

[[nodiscard]] HistoryView::ListWidget *FindList(not_null<QWidget*> inside) {
	for (const auto child : inside->children()) {
		const auto widget = qobject_cast<QWidget*>(child);
		if (!widget || widget->isHidden() || widget->isWindow()) {
			continue;
		} else if (const auto list = dynamic_cast<HistoryView::ListWidget*>(
				widget)) {
			return list;
		} else if (const auto list = FindList(widget)) {
			return list;
		}
	}
	return nullptr;
}

[[nodiscard]] Fn<bool()> ListReady(not_null<QWidget*> inside) {
	const auto list = FindList(inside);
	if (!list) {
		return nullptr;
	}
	return [weak = QPointer<HistoryView::ListWidget>(list)] {
		return !weak || weak->contentKnown();
	};
}

[[nodiscard]] Fn<void(bool)> CommitBack(
		not_null<QWidget*> widget,
		Fn<void()> commit) {
	return [=, weak = QPointer<QWidget>(widget)](bool committed) {
		if (committed && weak) {
			DismissInput();
			const auto guard = WithoutMotion();
			commit();
		}
	};
}

[[nodiscard]] Drag BackDrag(not_null<QWidget*> widget, BackStep &&step) {
	const auto owner = OwnerOf(widget);
	if (step.kind == MotionKind::Layer && owner.window) {
		const auto body = owner.window->bodyWidget();
		return StartDrag(body, {
			.under = CaptureWindow(owner.window),
			.over = Ui::GrabWidget(widget),
			.kind = MotionKind::Layer,
			.position = widget->mapTo(body, QPoint()),
		}, false, CommitBack(widget, std::move(step.commit)));
	}
	return StartDrag(owner.area, {
		.under = step.under ? step.under() : QPixmap(),
		.over = Capture(owner),
		.radius = owner.radius,
	}, false, CommitBack(widget, std::move(step.commit)));
}

} // namespace

WithoutMotion::WithoutMotion() {
	++Suppressed;
}

WithoutMotion::~WithoutMotion() {
	--Suppressed;
}

bool WithoutMotion::Active() {
	return Suppressed > 0;
}

QPixmap CapturePage(not_null<QWidget*> inside) {
	LastCaptured() = (Enabled() && !Suppressed)
		? Capture(OwnerOf(inside))
		: QPixmap();
	return LastCaptured();
}

QPixmap CaptureMain() {
	const auto window = Enabled()
		? Core::App().activePrimaryWindow()
		: nullptr;
	return window ? CaptureWindow(window->widget()) : QPixmap();
}

QPixmap CaptureLast() {
	return base::take(LastCaptured());
}

bool SlidePage(
		not_null<QWidget*> inside,
		Window::SlideDirection direction,
		const QPixmap &was,
		Fn<bool()> ready) {
	if (!Enabled() || was.isNull() || anim::Disabled()) {
		return false;
	}
	FinishMotion();
	LastCaptured() = QPixmap();
	const auto owner = OwnerOf(inside);
	const auto back = (direction == Window::SlideDirection::FromLeft);
	if (!back && !ready) {
		ready = ListReady(inside);
	}
	if (!back) {
		Current = Ui::CreateChild<Motion>(owner.area.get(), MotionPages{
			.under = was,
			.radius = owner.radius,
		}, true, nullptr);
		Current->waitFor(
			ready ? std::move(ready) : [] { return true; },
			true,
			[=] { return Capture(owner); });
		return true;
	}
	Current = Ui::CreateChild<Motion>(owner.area.get(), MotionPages{
		.over = was,
		.radius = owner.radius,
	}, false, nullptr);
	Current->waitFor(
		[] { return true; },
		false,
		[=] { return Capture(owner); });
	return true;
}

void SlideTabs(
		not_null<QWidget*> area,
		bool toNext,
		QPixmap was,
		QPixmap now) {
	FinishMotion();
	Current = Ui::CreateChild<Motion>(area.get(), MotionPages{
		.under = toNext ? was : now,
		.over = toNext ? now : was,
		.kind = MotionKind::Tabs,
	}, toNext, nullptr);
	Current->run(toNext ? 0. : 1., 0., 1.);
}

bool SlideMenu(not_null<QWidget*> inside) {
	if (anim::Disabled() || !DragMenu(inside, true)) {
		return false;
	}
	Current->run(0., 0., 1.);
	return true;
}

std::optional<Drag> DragMenu(not_null<QWidget*> inside, bool opening) {
	const auto window = dynamic_cast<MainWindow*>(inside->window());
	if (!Enabled() || !window || !window->sessionContent()) {
		return std::nullopt;
	}
	FinishMotion();
	auto page = QPixmap();
	if (opening) {
		page = CaptureLastFrame(window);
		if (page.isNull()) {
			page = CaptureWindow(window);
		}
		window->showMainMenu(anim::type::instant);
	}
	auto menu = CaptureMenu(window);
	if (menu.isNull()) {
		return std::nullopt;
	} else if (!opening) {
		page = CaptureWindow(window);
	}
	return StartDrag(window->bodyWidget(), {
		.under = std::move(page),
		.over = std::move(menu),
		.kind = MotionKind::Menu,
	}, opening, crl::guard(window, [=](bool committed) {
		if (committed != opening) {
			window->ui_hideSettingsAndLayer(anim::type::instant);
		}
	}));
}

void RegisterDrag(not_null<QWidget*> widget, DragProvider provider) {
	if (Enabled()) {
		Providers.push_back({ widget.get(), std::move(provider) });
	}
}

void RegisterHorizontal(
		not_null<QWidget*> widget,
		Fn<HorizontalUse(DragRequest)> use) {
	if (Enabled()) {
		Providers.push_back({
			.widget = widget.get(),
			.use = std::move(use),
		});
	}
}

void RegisterBack(
		not_null<QWidget*> widget,
		Fn<std::optional<BackStep>(DragRequest)> step) {
	if (Enabled()) {
		Providers.push_back({ widget.get(), nullptr, std::move(step) });
	}
}

Drag StartDrag(
		not_null<QWidget*> area,
		MotionPages &&pages,
		bool opening,
		Fn<void(bool)> done) {
	FinishMotion();
	Current = Ui::CreateChild<Motion>(
		area.get(),
		std::move(pages),
		opening,
		std::move(done));
	return Current->drag();
}

template <typename Handler>
void EnumerateProviders(
		QWidget *under,
		DragRequest request,
		Handler &&handler) {
	Providers.erase(ranges::remove_if(Providers, [](const Provider &entry) {
		return !entry.widget;
	}), end(Providers));
	for (auto widget = under; widget; widget = widget->parentWidget()) {
		if (dynamic_cast<Ui::ContinuousSlider*>(widget)
			|| (!request.edge && TakesHorizontal(widget))) {
			return;
		}
		const auto copy = Providers;
		for (const auto &entry : copy) {
			if (entry.widget != widget) {
				continue;
			} else if (entry.use) {
				const auto use = entry.use(request);
				if (use == HorizontalUse::Everywhere
					|| (use == HorizontalUse::Center && !request.edge)) {
					return;
				}
			} else if (handler(entry)) {
				return;
			}
		}
	}
}

std::optional<Drag> FindDrag(QWidget *under, DragRequest request) {
	if (WithoutMotion::Active() || anim::Disabled()) {
		return std::nullopt;
	}
	auto result = std::optional<Drag>();
	EnumerateProviders(under, request, [&](const Provider &entry) {
		if (entry.drag) {
			result = entry.drag(request);
		} else if (request.toRight && entry.back) {
			if (auto step = entry.back(request)) {
				if (step->commit) {
					result = BackDrag(entry.widget.data(), std::move(*step));
				}
				return true;
			}
		}
		return result.has_value();
	});
	return result;
}

bool MotionRuns() {
	return Current != nullptr;
}

bool MotionCovers(not_null<QWidget*> widget) {
	return Current && Current->covers(widget);
}

std::optional<Drag> GrabMotion(QPoint global) {
	return (Current && Current->grabbedAt(global))
		? std::make_optional(Current->drag())
		: std::nullopt;
}

bool MotionCatchable() {
	return Current && Current->catchable();
}

std::optional<Drag> CatchMotion(QWidget *under, DragRequest request) {
	if (!Current || !Current->catchable() || !request.toRight) {
		return std::nullopt;
	}
	auto done = Fn<void(bool)>();
	EnumerateProviders(under, request, [&](const Provider &entry) {
		auto step = entry.back ? entry.back(request) : std::nullopt;
		if (step && step->commit && step->kind == MotionKind::Page) {
			done = CommitBack(
				entry.widget.data(),
				std::move(step->commit));
		}
		return step.has_value();
	});
	if (!done) {
		return std::nullopt;
	}
	Current->becomeBack(std::move(done));
	return Current->drag();
}

void FinishMotion() {
	if (const auto motion = Current.data()) {
		motion->finish();
	}
}

} // namespace Tele::Mobile
