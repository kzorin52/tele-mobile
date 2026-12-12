#include "tele/tele_export.h"

#include "export/export_settings.h"
#include "lang/lang_keys.h"
#include "tele/tele_lowercase.h"
#include "tele/tele_options.h"
#include "ui/widgets/checkbox.h"
#include "ui/widgets/continuous_sliders.h"
#include "ui/widgets/labels.h"
#include "ui/wrap/padding_wrap.h"
#include "ui/wrap/slide_wrap.h"
#include "ui/wrap/vertical_layout.h"
#include "styles/style_export.h"
#include "styles/style_layers.h"

namespace Tele {
namespace {

constexpr auto kBigMessagesInFile = 10000;
constexpr auto kBigFileChunkSize = 1024 * 1024;
constexpr auto kMegabyte = int64(1024) * 1024;

// Total media limit steps, in megabytes: 100 MB ... 100 GB.
constexpr auto kTotalLimitSteps = std::array<int, 39>{
	100, 200, 300, 400, 500, 600, 700, 800, 900,
	1024, 1536, 2048, 2560, 3072, 3584, 4096, 4608, 5120,
	6144, 7168, 8192, 9216, 10240,
	12288, 14336, 16384, 18432, 20480,
	25600, 30720, 35840, 40960, 46080, 51200,
	61440, 71680, 81920, 92160, 102400,
};

[[nodiscard]] int64 TotalLimitByIndex(int index) {
	Expects(index >= 0 && index < int(kTotalLimitSteps.size()));

	return kTotalLimitSteps[index] * kMegabyte;
}

[[nodiscard]] int64 SnapTotalLimit(int64 limit) {
	for (auto i = 0; i != int(kTotalLimitSteps.size()); ++i) {
		if (limit <= TotalLimitByIndex(i)) {
			return TotalLimitByIndex(i);
		}
	}
	return TotalLimitByIndex(int(kTotalLimitSteps.size()) - 1);
}

[[nodiscard]] QString FormatTotalLimit(int64 limit) {
	const auto megabytes = limit / kMegabyte;
	if (megabytes < 1024) {
		return QString::number(megabytes)
			+ ' '
			+ tr::lng_size_megabytes(tr::now);
	}
	return QString::number(
		megabytes / 1024.,
		'f',
		(megabytes % 1024) ? 1 : 0
	) + ' ' + tr::lng_size_gigabytes(tr::now);
}

} // namespace

int ExportMessagesInFile(int count) {
	return BigExport() ? kBigMessagesInFile : count;
}

int ExportFileChunkSize(int size) {
	return BigExport() ? kBigFileChunkSize : size;
}

bool ExportOverTotalLimit(
		const Export::MediaSettings &media,
		int64 &downloaded,
		int64 size) {
	if (!media.totalLimitEnabled) {
		return false;
	} else if (size > 0
		? (downloaded + size > media.totalLimit)
		: (downloaded >= media.totalLimit)) {
		return true;
	}
	downloaded += std::max(size, int64(0));
	return false;
}

void AddExportTotalLimit(
		not_null<Ui::VerticalLayout*> container,
		bool enabled,
		int64 limit,
		Fn<void(bool enabled, int64 limit)> changed) {
	struct State {
		bool enabled = false;
		int64 limit = 0;
	};
	const auto checkbox = container->add(
		object_ptr<Ui::Checkbox>(
			container,
			Lower(u"Limit total media size"_q),
			enabled,
			st::defaultBoxCheckbox),
		st::exportSettingPadding);
	const auto wrap = container->add(
		object_ptr<Ui::SlideWrap<Ui::VerticalLayout>>(
			container,
			object_ptr<Ui::VerticalLayout>(container)));
	const auto inner = wrap->entity();
	const auto state = wrap->lifetime().make_state<State>(State{
		.enabled = enabled,
		.limit = SnapTotalLimit(limit),
	});

	const auto label = Ui::CreateChild<Ui::LabelSimple>(
		inner,
		st::exportFileSizeLabel);
	const auto updateLabel = [=] {
		label->setText(Lower(u"Total limit: %1"_q).arg(
			FormatTotalLimit(state->limit)));
	};
	updateLabel();
	const auto spacer = inner->add(
		object_ptr<Ui::FixedHeightWidget>(inner, label->height()));
	const auto slider = inner->add(
		object_ptr<Ui::MediaSlider>(inner, st::exportFileSizeSlider),
		st::exportFileSizePadding);
	label->raise();
	slider->resize(st::exportFileSizeSlider.seekSize);
	slider->setPseudoDiscrete(
		int(kTotalLimitSteps.size()),
		TotalLimitByIndex,
		state->limit,
		[=](int64 value) {
			if (state->limit == value) {
				return;
			}
			state->limit = value;
			updateLabel();
			changed(state->enabled, state->limit);
		});

	rpl::combine(
		inner->widthValue(),
		label->widthValue(),
		spacer->geometryValue()
	) | rpl::on_next([=](int outerWidth, int, QRect geometry) {
		label->moveToRight(
			st::exportFileSizePadding.right(),
			geometry.y(),
			outerWidth);
	}, label->lifetime());

	wrap->toggle(enabled, anim::type::instant);
	checkbox->checkedChanges(
	) | rpl::on_next([=](bool checked) {
		state->enabled = checked;
		wrap->toggle(checked, anim::type::normal);
		changed(state->enabled, state->limit);
	}, checkbox->lifetime());
}

void AddExportStoriesFollow(
		not_null<Ui::VerticalLayout*> container,
		not_null<Ui::Checkbox*> stories,
		bool checked,
		Fn<void(bool)> changed) {
	const auto padding = st::exportSubSettingPadding;
	const auto wrap = container->add(
		object_ptr<Ui::SlideWrap<Ui::Checkbox>>(
			container,
			object_ptr<Ui::Checkbox>(
				container,
				Lower(u"Apply media settings to stories"_q),
				checked,
				st::defaultBoxCheckbox),
			style::margins(
				padding.left(),
				0,
				padding.right(),
				st::exportAboutOptionPadding.bottom())));
	wrap->entity()->checkedChanges(
	) | rpl::on_next([=](bool value) {
		changed(value);
	}, wrap->lifetime());
	wrap->toggleOn(stories->checkedValue());
}

} // namespace Tele
