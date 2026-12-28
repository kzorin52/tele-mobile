#pragma once

class HistoryItem;

namespace Tele::Mobile {

class TouchSelection final {
public:
	struct Args {
		not_null<QWidget*> list;
		Fn<HistoryItem*(int y)> itemAt;
		Fn<bool(not_null<HistoryItem*>)> selected;
		Fn<void(not_null<HistoryItem*>, bool)> toggle;
		Fn<HistoryItem*(FullMsgId)> resolve;
	};
	explicit TouchSelection(Args &&args);

	[[nodiscard]] bool start(QPoint from, QPoint now);
	[[nodiscard]] bool active() const;
	void update(QPoint global, int visibleTop, int visibleBottom);
	bool finish();

	[[nodiscard]] static int ScrollZone();

private:
	void step(int y);

	const Args _args;
	std::vector<FullMsgId> _toggled;
	FullMsgId _initial;
	int _last = 0;
	bool _selecting = false;
	bool _active = false;

};

} // namespace Tele::Mobile
