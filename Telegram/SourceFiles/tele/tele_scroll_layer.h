#pragma once

#include <chrono>

class QPainter;

namespace Tele {

struct ScrollLayerInfo {
	bool used = false;
	int paints = 0;
	float64 paintMs = 0.;
};

class ScrollLayer final {
public:
	ScrollLayer(
		not_null<QWidget*> widget,
		not_null<QWidget*> scroll,
		Fn<void(QPainter&, QRect)> paint);
	~ScrollLayer();

	class Timing final {
	public:
		explicit Timing(ScrollLayer *layer);
		Timing(const Timing &other) = delete;
		Timing &operator=(const Timing &other) = delete;
		~Timing();

	private:
		ScrollLayer *_layer = nullptr;
		std::chrono::steady_clock::time_point _started;

	};

	[[nodiscard]] bool gliding() const;
	[[nodiscard]] Timing measure();

	void invalidate();
	void invalidate(QRect rect);
	void stick(QRect rect);
	[[nodiscard]] bool paint(
		QPainter &p,
		QRect clip,
		bool usable,
		uint64 key);

	[[nodiscard]] not_null<QWidget*> scroll() const;
	[[nodiscard]] ScrollLayerInfo info() const;
	void started(bool measure);
	void finished();

private:
	void release();
	void moveTo(int top);
	void repaint(QRect rect);

	const not_null<QWidget*> _widget;
	const not_null<QWidget*> _scroll;
	const Fn<void(QPainter&, QRect)> _paint;
	QImage _image;
	int _ratio = 1;
	int _imageTop = 0;
	int _validTop = 0;
	int _validBottom = 0;
	QRegion _dirty;
	QRegion _sticky;
	QRegion _stickyBefore;
	uint64 _key = 0;
	bool _gliding = false;
	bool _used = false;
	bool _measuring = false;
	int _paints = 0;
	float64 _paintMs = 0.;

};

[[nodiscard]] uint64 ScrollLayerMix(uint64 seed, uint64 value);

template <typename ...Values>
[[nodiscard]] uint64 ScrollLayerKey(const Values &...values) {
	auto result = uint64(0x9e3779b97f4a7c15ULL);
	const auto add = [&](const auto &value) {
		using Type = std::decay_t<decltype(value)>;
		if constexpr (std::is_pointer_v<Type>) {
			result = ScrollLayerMix(
				result,
				uint64(reinterpret_cast<uintptr_t>(value)));
		} else if constexpr (std::is_enum_v<Type>) {
			result = ScrollLayerMix(
				result,
				uint64(int64(std::underlying_type_t<Type>(value))));
		} else {
			result = ScrollLayerMix(result, uint64(int64(value)));
		}
	};
	(add(values), ...);
	return result;
}

void ScrollLayerStarted(not_null<QWidget*> scroll, bool measure);
void ScrollLayerFinished(not_null<QWidget*> scroll);
[[nodiscard]] std::optional<ScrollLayerInfo> ScrollLayerGlideInfo(
	not_null<QWidget*> scroll);

} // namespace Tele
