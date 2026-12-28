#include "tele/tele_app_icon_box.h"

#include "base/platform/base_platform_info.h"
#include "lang/lang_keys.h"
#include "tele/tele_app_icons.h"
#include "tele/tele_lowercase.h"
#include "ui/layers/generic_box.h"
#include "ui/painter.h"
#include "ui/rp_widget.h"
#include "ui/vertical_list.h"
#include "ui/widgets/checkbox.h"
#include "ui/widgets/discrete_sliders.h"
#include "ui/widgets/labels.h"
#include "ui/wrap/slide_wrap.h"
#include "styles/style_boxes.h"
#include "styles/style_layers.h"
#include "styles/style_widgets.h"

namespace Tele {
namespace {

constexpr auto kColumns = 5;

struct LoadedIcons {
	base::flat_map<QString, QImage> images;
	rpl::event_stream<> updates;
};

[[nodiscard]] QString IconKey(const QString &name, const QString &variant) {
	return name + '/' + variant;
}

[[nodiscard]] int GridGap() {
	return st::boxRowPadding.left() / 2;
}

[[nodiscard]] int GridTile(int width) {
	return std::max((width - GridGap() * (kColumns - 1)) / kColumns, 1);
}

void LoadIcons(
		not_null<QObject*> owner,
		std::shared_ptr<LoadedIcons> loaded,
		std::vector<QString> names,
		std::vector<QString> variants,
		int side) {
	const auto ratio = style::DevicePixelRatio();
	const auto guard = QPointer<QObject>(owner.get());
	for (const auto &variant : variants) {
		crl::async([=] {
			auto images = std::make_shared<base::flat_map<QString, QImage>>();
			for (const auto &name : names) {
				auto image = IconPresetImage(name, variant).scaled(
					side * ratio,
					side * ratio,
					Qt::KeepAspectRatio,
					Qt::SmoothTransformation);
				image.setDevicePixelRatio(ratio);
				images->emplace(IconKey(name, variant), std::move(image));
			}
			crl::on_main([=] {
				if (!guard) {
					return;
				}
				for (auto &[key, image] : *images) {
					loaded->images[key] = std::move(image);
				}
				loaded->updates.fire({});
			});
		});
	}
}

class IconGrid final : public Ui::RpWidget {
public:
	IconGrid(
		QWidget *parent,
		std::vector<QString> names,
		std::vector<QString> variants,
		std::shared_ptr<LoadedIcons> loaded,
		rpl::producer<QString> variant,
		rpl::producer<QString> selected,
		Fn<void(QString)> chosen);

protected:
	int resizeGetHeight(int newWidth) override;
	void paintEvent(QPaintEvent *e) override;
	void mousePressEvent(QMouseEvent *e) override;
	void mouseReleaseEvent(QMouseEvent *e) override;

private:
	[[nodiscard]] QRect tileRect(int index) const;
	[[nodiscard]] int indexAt(QPoint point) const;
	[[nodiscard]] const QImage *image(const QString &name) const;

	const std::vector<QString> _names;
	const std::vector<QString> _variants;
	const std::shared_ptr<LoadedIcons> _loaded;
	const Fn<void(QString)> _chosen;
	QString _variant;
	QString _selected;
	int _pressed = -1;

};

IconGrid::IconGrid(
	QWidget *parent,
	std::vector<QString> names,
	std::vector<QString> variants,
	std::shared_ptr<LoadedIcons> loaded,
	rpl::producer<QString> variant,
	rpl::producer<QString> selected,
	Fn<void(QString)> chosen)
: RpWidget(parent)
, _names(std::move(names))
, _variants(std::move(variants))
, _loaded(std::move(loaded))
, _chosen(std::move(chosen)) {
	setCursor(style::cur_pointer);
	std::move(variant) | rpl::on_next([=](const QString &value) {
		_variant = value;
		update();
	}, lifetime());
	std::move(selected) | rpl::on_next([=](const QString &value) {
		_selected = value;
		update();
	}, lifetime());
	_loaded->updates.events() | rpl::on_next([=] {
		update();
	}, lifetime());
}

int IconGrid::resizeGetHeight(int newWidth) {
	const auto rows = (int(_names.size()) + kColumns - 1) / kColumns;
	return rows * GridTile(newWidth) + std::max(rows - 1, 0) * GridGap();
}

QRect IconGrid::tileRect(int index) const {
	const auto side = GridTile(width());
	const auto column = index % kColumns;
	const auto row = index / kColumns;
	return QRect(
		column * (side + GridGap()),
		row * (side + GridGap()),
		side,
		side);
}

int IconGrid::indexAt(QPoint point) const {
	for (auto i = 0; i != int(_names.size()); ++i) {
		if (tileRect(i).contains(point)) {
			return i;
		}
	}
	return -1;
}

const QImage *IconGrid::image(const QString &name) const {
	const auto &images = _loaded->images;
	const auto i = images.find(IconKey(name, _variant));
	if (i != end(images)) {
		return &i->second;
	}
	for (const auto &variant : _variants) {
		const auto j = images.find(IconKey(name, variant));
		if (j != end(images)) {
			return &j->second;
		}
	}
	return nullptr;
}

void IconGrid::paintEvent(QPaintEvent *e) {
	auto p = QPainter(this);
	auto hq = PainterHighQualityEnabler(p);
	const auto round = _variant.startsWith(u"round"_q);
	for (auto i = 0; i != int(_names.size()); ++i) {
		const auto rect = tileRect(i);
		if (!rect.intersects(e->rect())) {
			continue;
		}
		if (const auto icon = image(_names[i])) {
			p.drawImage(rect, *icon);
		}
		if (_names[i] != _selected) {
			continue;
		}
		const auto line = st::defaultRadio.thickness;
		auto pen = st::activeButtonBg->p;
		pen.setWidthF(line);
		p.setPen(pen);
		p.setBrush(Qt::NoBrush);
		const auto ring = QRectF(rect).marginsRemoved(
			QMarginsF(line, line, line, line) / 2.);
		if (round) {
			p.drawEllipse(ring);
		} else {
			const auto radius = rect.width() * 0.25;
			p.drawRoundedRect(ring, radius, radius);
		}
	}
}

void IconGrid::mousePressEvent(QMouseEvent *e) {
	_pressed = indexAt(e->pos());
}

void IconGrid::mouseReleaseEvent(QMouseEvent *e) {
	const auto index = indexAt(e->pos());
	if (index >= 0 && index == base::take(_pressed)) {
		_chosen(_names[index]);
	}
}

} // namespace

void AppIconBox(not_null<Ui::GenericBox*> box) {
	struct State {
		IconPreset preset;
		rpl::variable<QString> variant;
		rpl::variable<QString> selected;
		rpl::variable<bool> separate;
		bool editingDark = false;
	};
	const auto state = box->lifetime().make_state<State>();
	state->preset = CurrentIconPreset();
	if constexpr (::Platform::IsMobile()) {
		state->preset.dark = state->preset.light;
		state->preset.variant = u"squircle"_q;
	}
	state->variant = state->preset.variant;
	state->separate = (state->preset.dark != state->preset.light);
	state->selected = state->preset.light;

	constexpr auto phone = ::Platform::IsMobile();
	const auto names = IconPresetNames();
	const auto variants = phone
		? std::vector<QString>{ u"squircle"_q }
		: IconPresetVariants();
	const auto has = [&](const QString &variant) {
		return ranges::contains(variants, variant);
	};
	const auto shape = std::make_shared<Ui::RadiobuttonGroup>(
		state->preset.variant.startsWith(u"round"_q) ? 0 : 1);
	const auto glass = std::make_shared<bool>(
		state->preset.variant.endsWith(u"-glass"_q));
	const auto refresh = [=] {
		auto result = QString(shape->current() ? u"squircle"_q : u"round"_q);
		if (*glass) {
			result += u"-glass"_q;
		}
		state->preset.variant = result;
		state->variant = result;
	};

	box->setWidth(st::boxWideWidth);
	box->setTitle(rpl::single(Lower(u"App icon"_q)));
	if (has(u"round"_q) && has(u"squircle"_q)) {
		box->addRow(object_ptr<Ui::Radiobutton>(
			box,
			shape,
			0,
			Lower(u"Round"_q),
			st::defaultBoxCheckbox));
		Ui::AddSkip(box->verticalLayout());
		box->addRow(object_ptr<Ui::Radiobutton>(
			box,
			shape,
			1,
			Lower(u"Squircle"_q),
			st::defaultBoxCheckbox));
		Ui::AddSkip(box->verticalLayout());
		shape->setChangedCallback([=](int) { refresh(); });
	}
	if (has(u"squircle-glass"_q) || has(u"round-glass"_q)) {
		const auto check = box->addRow(object_ptr<Ui::Checkbox>(
			box,
			Lower(u"Liquid glass"_q),
			*glass,
			st::defaultBoxCheckbox));
		check->checkedChanges() | rpl::on_next([=](bool checked) {
			*glass = checked;
			refresh();
		}, check->lifetime());
		Ui::AddSkip(box->verticalLayout());
	}
	if (!phone) {
		const auto separate = box->addRow(object_ptr<Ui::Checkbox>(
			box,
			Lower(u"Different icon for the dark theme"_q),
			state->separate.current(),
			st::defaultBoxCheckbox));
		const auto tabs = box->addRow(
			object_ptr<Ui::SlideWrap<Ui::SettingsSlider>>(
				box,
				object_ptr<Ui::SettingsSlider>(box, st::defaultTabsSlider)),
			st::boxRowPadding + QMargins(0, st::boxRowPadding.left() / 2, 0, 0));
		tabs->entity()->addSection(Lower(u"Light theme"_q));
		tabs->entity()->addSection(Lower(u"Dark theme"_q));
		tabs->toggle(state->separate.current(), anim::type::instant);
		tabs->entity()->sectionActivated() | rpl::on_next([=](int index) {
			state->editingDark = (index == 1);
			state->selected = state->editingDark
				? state->preset.dark
				: state->preset.light;
		}, tabs->lifetime());
		separate->checkedChanges() | rpl::on_next([=](bool checked) {
			state->separate = checked;
			tabs->toggle(checked, anim::type::normal);
			if (!checked) {
				state->preset.dark = state->preset.light;
				state->editingDark = false;
				tabs->entity()->setActiveSectionFast(0);
				state->selected = state->preset.light;
			}
		}, separate->lifetime());
	}

	Ui::AddSkip(box->verticalLayout());
	const auto inner = st::boxWideWidth
		- st::boxRowPadding.left()
		- st::boxRowPadding.right();
	const auto loaded = std::make_shared<LoadedIcons>();
	auto order = std::vector<QString>{ state->preset.variant };
	for (const auto &variant : variants) {
		if (variant != state->preset.variant) {
			order.push_back(variant);
		}
	}
	LoadIcons(box, loaded, names, std::move(order), GridTile(inner));
	box->addRow(object_ptr<IconGrid>(
		box,
		names,
		variants,
		loaded,
		state->variant.value(),
		state->selected.value(),
		[=](QString name) {
			if (!state->separate.current()) {
				state->preset.light = state->preset.dark = name;
			} else if (state->editingDark) {
				state->preset.dark = name;
			} else {
				state->preset.light = name;
			}
			state->selected = name;
		}));

	box->addButton(tr::lng_settings_save(), [=] {
		SetIconPreset(state->preset);
		box->closeBox();
	});
	box->addButton(tr::lng_cancel(), [=] {
		box->closeBox();
	});
}

} // namespace Tele
