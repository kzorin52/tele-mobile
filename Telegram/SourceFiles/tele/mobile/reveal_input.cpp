#include "tele/mobile/reveal_input.h"

#include "ui/widgets/buttons.h"
#include "ui/widgets/elastic_scroll.h"
#include "ui/widgets/fields/input_field.h"
#include "ui/widgets/fields/masked_input_field.h"
#include "ui/widgets/scroll_area.h"
#include "styles/style_mobile_touch.h"

#include <QtWidgets/QApplication>

namespace Tele::Mobile {
namespace {

[[nodiscard]] QWidget *FieldAround(QWidget *widget) {
	for (; widget && !widget->isWindow(); widget = widget->parentWidget()) {
		if (dynamic_cast<Ui::InputField*>(widget)
			|| dynamic_cast<Ui::MaskedInputField*>(widget)) {
			return widget;
		}
	}
	return nullptr;
}

template <typename Scroll>
void Reveal(not_null<Scroll*> scroll, not_null<QWidget*> field) {
	const auto height = scroll->height();
	const auto skip = st::mobileFieldSkip;
	const auto top = field->mapTo(scroll.get(), QPoint()).y();
	const auto bottom = top + field->height() + skip;
	if (field->height() + 2 * skip > height) {
		return;
	}
	auto till = bottom;
	auto nearest = std::numeric_limits<int>::max();
	const auto area = scroll->rect();
	for (const auto button : scroll->template findChildren<QWidget*>()) {
		if (!dynamic_cast<Ui::RoundButton*>(button)
			|| !button->isVisible()) {
			continue;
		}
		const auto y = button->mapTo(scroll.get(), QPoint()).y();
		const auto end = y + button->height() + skip;
		if (y >= bottom - skip && y < nearest) {
			nearest = y;
			till = (end - top + skip <= height) ? end : bottom;
		}
	}
	const auto now = scroll->scrollTop();
	if (top - skip < area.top()) {
		scroll->scrollToY(now + top - skip);
	} else if (till > height) {
		scroll->scrollToY(now + till - height);
	}
}

class Revealer final : public QObject {
public:
	explicit Revealer(not_null<QObject*> parent);

protected:
	bool eventFilter(QObject *object, QEvent *event) override;

private:
	void focused(QWidget *widget);
	void schedule();
	void reveal();

	QPointer<QWidget> _field;
	QPointer<QWidget> _scroll;
	std::vector<QPointer<QWidget>> _watched;
	bool _scheduled = false;

};

Revealer::Revealer(not_null<QObject*> parent) : QObject(parent) {
	connect(qApp, &QApplication::focusChanged, this, [=](
			QWidget *was,
			QWidget *now) {
		focused(now);
	});
	focused(QApplication::focusWidget());
}

void Revealer::focused(QWidget *widget) {
	for (const auto &watched : base::take(_watched)) {
		if (watched) {
			watched->removeEventFilter(this);
		}
	}
	_scroll = nullptr;
	_field = FieldAround(widget);
	auto parent = _field ? _field->parentWidget() : nullptr;
	auto chain = std::vector<QPointer<QWidget>>();
	for (; parent && !parent->isWindow(); parent = parent->parentWidget()) {
		chain.push_back(parent);
		if (dynamic_cast<Ui::ScrollArea*>(parent)
			|| dynamic_cast<Ui::ElasticScroll*>(parent)) {
			_scroll = parent;
			_watched = std::move(chain);
			for (const auto &watched : _watched) {
				watched->installEventFilter(this);
			}
			schedule();
			return;
		}
	}
}

bool Revealer::eventFilter(QObject *object, QEvent *event) {
	if (event->type() == QEvent::Resize) {
		schedule();
	}
	return QObject::eventFilter(object, event);
}

void Revealer::schedule() {
	if (_scheduled) {
		return;
	}
	_scheduled = true;
	InvokeQueued(this, [=] {
		_scheduled = false;
		reveal();
	});
}

void Revealer::reveal() {
	const auto field = _field.data();
	if (!field || !_scroll || !field->isVisible()) {
		return;
	} else if (const auto area = dynamic_cast<Ui::ScrollArea*>(
			_scroll.data())) {
		Reveal<Ui::ScrollArea>(area, field);
	} else if (const auto elastic = dynamic_cast<Ui::ElasticScroll*>(
			_scroll.data())) {
		Reveal<Ui::ElasticScroll>(elastic, field);
	}
}

} // namespace

void StartRevealInput() {
	[[maybe_unused]] static const auto revealer = new Revealer(qApp);
}

} // namespace Tele::Mobile
