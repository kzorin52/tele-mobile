#pragma once

namespace Window {
enum class SlideDirection;
} // namespace Window

namespace Tele::Mobile {

enum class MotionKind {
	Page,
	Tabs,
	Menu,
	Layer,
};

struct MotionPages {
	QPixmap under;
	QPixmap over;
	MotionKind kind = MotionKind::Page;
	int radius = 0;
	QPoint position;
	Fn<void(float64)> progress;
};

struct Drag {
	Fn<void(float64)> move;
	Fn<void(float64, bool)> release;
};

struct BackStep {
	MotionKind kind = MotionKind::Page;
	Fn<QPixmap()> under;
	Fn<void()> commit;
};

struct DragRequest {
	QPoint global;
	bool toRight = false;
	bool edge = false;
};
using DragProvider = Fn<std::optional<Drag>(DragRequest)>;

class WithoutMotion final {
public:
	WithoutMotion();
	~WithoutMotion();

	[[nodiscard]] static bool Active();

};

[[nodiscard]] QPixmap CapturePage(not_null<QWidget*> inside);
[[nodiscard]] QPixmap CaptureLast();
[[nodiscard]] QPixmap CaptureMain();
bool SlidePage(
	not_null<QWidget*> inside,
	Window::SlideDirection direction,
	const QPixmap &was,
	Fn<bool()> ready = nullptr);
void SlideTabs(
	not_null<QWidget*> area,
	bool toNext,
	QPixmap was,
	QPixmap now);

bool SlideMenu(not_null<QWidget*> inside);
[[nodiscard]] std::optional<Drag> DragMenu(
	not_null<QWidget*> inside,
	bool opening);

void RegisterDrag(not_null<QWidget*> widget, DragProvider provider);
enum class HorizontalUse {
	None,
	Center,
	Everywhere,
};
void RegisterHorizontal(
	not_null<QWidget*> widget,
	Fn<HorizontalUse(DragRequest)> use);
void RegisterBack(
	not_null<QWidget*> widget,
	Fn<std::optional<BackStep>(DragRequest)> step);

[[nodiscard]] Drag StartDrag(
	not_null<QWidget*> area,
	MotionPages &&pages,
	bool opening,
	Fn<void(bool)> done);
[[nodiscard]] std::optional<Drag> FindDrag(QWidget *under, DragRequest request);
[[nodiscard]] bool MotionRuns();
[[nodiscard]] bool MotionCovers(not_null<QWidget*> widget);
[[nodiscard]] std::optional<Drag> GrabMotion(QPoint global);
[[nodiscard]] bool MotionCatchable();
[[nodiscard]] std::optional<Drag> CatchMotion(QWidget *under, DragRequest request);
void FinishMotion();

} // namespace Tele::Mobile
