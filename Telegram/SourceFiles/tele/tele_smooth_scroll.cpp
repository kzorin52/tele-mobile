#include "tele/tele_smooth_scroll.h"

#include "tele/tele_options.h"
#include "tele/tele_scroll_layer.h"
#include "tele/tele_scroll_stats.h"
#include "base/timer.h"
#include "ui/rp_widget.h"
#include "ui/widgets/smooth_wheel.h"

#include <QtCore/QCoreApplication>
#include <QtCore/QPointer>

namespace Tele {
namespace {

constexpr auto kDownloadsRepaintDelay = crl::time(100);
constexpr auto kHeldRepaintTimeout = crl::time(32);

// While a glide runs, window repaints wait for its next step, so the
// window paints once per step instead of whenever something changes.
class FrameBatcher final : public QObject {
public:
	FrameBatcher(not_null<QWidget*> scroll, not_null<QWidget*> window)
	: QObject(scroll)
	, _scroll(scroll)
	, _window(window)
	, _timeout([=] {
		_stepped = true;
		release();
	}) {
		window->installEventFilter(this);
	}
	~FrameBatcher() {
		release();
	}

	[[nodiscard]] QWidget *scroll() const {
		return _scroll.data();
	}

	void stepped() {
		_stepped = true;
		release();
	}

	bool eventFilter(QObject *watched, QEvent *e) override {
		if (watched != _window.data() || e->type() != QEvent::UpdateRequest) {
			return false;
		} else if (base::take(_stepped)) {
			return false;
		} else if (!_held) {
			_held = true;
			_timeout.callOnce(kHeldRepaintTimeout);
		}
		return true;
	}

private:
	void release() {
		if (!base::take(_held)) {
			return;
		}
		_timeout.cancel();
		if (const auto window = _window.data()) {
			QCoreApplication::postEvent(
				window,
				new QEvent(QEvent::UpdateRequest),
				Qt::LowEventPriority);
		}
	}

	const QPointer<QWidget> _scroll;
	const QPointer<QWidget> _window;
	base::Timer _timeout;
	bool _stepped = false;
	bool _held = false;

};

[[nodiscard]] std::vector<QPointer<FrameBatcher>> &Batchers() {
	static auto result = std::vector<QPointer<FrameBatcher>>();
	return result;
}

[[nodiscard]] FrameBatcher *FindBatcher(not_null<QWidget*> scroll) {
	auto &list = Batchers();
	list.erase(ranges::remove_if(list, [](const QPointer<FrameBatcher> &e) {
		return !e;
	}), end(list));
	for (const auto &batcher : list) {
		if (batcher->scroll() == scroll.get()) {
			return batcher.data();
		}
	}
	return nullptr;
}

void StartBatching(not_null<QWidget*> scroll) {
	if (!FindBatcher(scroll)) {
		Batchers().push_back(new FrameBatcher(scroll, scroll->window()));
	}
}

void StopBatching(not_null<QWidget*> scroll) {
	delete FindBatcher(scroll);
}

[[nodiscard]] std::vector<QPointer<QWidget>> &Gliding() {
	static auto result = std::vector<QPointer<QWidget>>();
	return result;
}

void ForgetGlide(QWidget *scroll) {
	auto &list = Gliding();
	list.erase(ranges::remove_if(list, [&](const QPointer<QWidget> &entry) {
		return !entry || (entry.data() == scroll);
	}), end(list));
}

} // namespace

void StartSmoothScroll() {
	static auto lifetime = rpl::lifetime();
	SmoothScrollValue(
	) | rpl::on_next([](bool enabled) {
		Ui::SetSmoothWheelScroll(enabled);
	}, lifetime);
	Ui::SetSmoothWheelHooks({
		.started = [](not_null<QWidget*> scroll) {
			ForgetGlide(scroll);
			Gliding().push_back(scroll.get());
			const auto measure = ScrollStats();
			ScrollLayerStarted(scroll, measure);
			if (measure) {
				ScrollStatsStarted(scroll);
			}
			StartBatching(scroll);
		},
		.frame = [](not_null<QWidget*> scroll) {
			ScrollStatsFrame(scroll);
			if (const auto batcher = FindBatcher(scroll)) {
				batcher->stepped();
			}
		},
		.finished = [](not_null<QWidget*> scroll) {
			StopBatching(scroll);
			ForgetGlide(scroll);
			ScrollStatsFinished(scroll);
			ScrollLayerFinished(scroll);
		},
	});
}

bool SmoothGlideActive() {
	ForgetGlide(nullptr);
	return !Gliding().empty();
}

void RepaintAfterDownloads(
		not_null<Ui::RpWidget*> widget,
		rpl::producer<> downloads,
		Fn<void()> repaint) {
	struct State {
		base::Timer timer;
		crl::time last = 0;
	};
	const auto state = widget->lifetime().make_state<State>();
	const auto run = [=] {
		state->last = crl::now();
		repaint();
	};
	state->timer.setCallback([=] {
		if (SmoothGlideActive()) {
			state->timer.callOnce(kDownloadsRepaintDelay);
		} else {
			run();
		}
	});
	std::move(downloads) | rpl::on_next([=] {
		if (state->timer.isActive()) {
			return;
		}
		const auto wait = state->last + kDownloadsRepaintDelay - crl::now();
		if (wait <= 0 && !SmoothGlideActive()) {
			run();
		} else {
			state->timer.callOnce((wait > 0) ? wait : kDownloadsRepaintDelay);
		}
	}, widget->lifetime());
}

} // namespace Tele
