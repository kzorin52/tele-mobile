#include "tele/tele_gift_studio.h"

#include "api/api_premium.h"
#include "apiwrap.h"
#include "base/event_filter.h"
#include "base/random.h"
#include "core/application.h"
#include "core/click_handler_types.h"
#include "core/file_utilities.h"
#include "core/shortcuts.h"
#include "data/data_session.h"
#include "data/data_star_gift.h"
#include "lang/lang_keys.h"
#include "lang/lang_tag.h"
#include "main/main_session.h"
#include "tele/tele_gift_grid.h"
#include "tele/tele_gift_studio_data.h"
#include "tele/tele_gift_studio_export.h"
#include "tele/tele_gift_studio_owned.h"
#include "tele/tele_gift_studio_render.h"
#include "tele/tele_gift_studio_roll.h"
#include "tele/tele_gift_studio_sticker.h"
#include "tele/tele_gift_studio_store.h"
#include "tele/tele_gift_studio_sweep.h"
#include "tele/tele_gift_studio_widgets.h"
#include "tele/tele_gift_studio_video.h"
#include "tele/tele_lowercase.h"
#include "tele/tele_notices.h"
#include "ui/effects/animations.h"
#include "ui/layers/generic_box.h"
#include "ui/painter.h"
#include "ui/text/text_utilities.h"
#include "ui/ui_utility.h"
#include "ui/toast/toast.h"
#include "ui/vertical_list.h"
#include "ui/widgets/buttons.h"
#include "ui/widgets/checkbox.h"
#include "ui/widgets/color_editor.h"
#include "ui/widgets/continuous_sliders.h"
#include "ui/widgets/discrete_sliders.h"
#include "ui/widgets/fields/input_field.h"
#include "ui/widgets/labels.h"
#include "ui/widgets/multi_select.h"
#include "ui/widgets/popup_menu.h"
#include "ui/widgets/scroll_area.h"
#include "ui/widgets/tooltip.h"
#include "ui/wrap/slide_wrap.h"
#include "ui/wrap/vertical_layout.h"
#include "window/window_session_controller.h"
#include "styles/style_boxes.h"
#include "styles/style_chat_helpers.h"
#include "styles/style_layers.h"
#include "styles/style_menu_icons.h"
#include "styles/style_settings.h"
#include "styles/style_widgets.h"

#include <QtCore/QBuffer>
#include <QtCore/QMimeData>
#include <QtGui/QClipboard>
#include <QtGui/QCursor>
#include <QtGui/QGuiApplication>
#include <QtWidgets/QApplication>
#include <QtWidgets/QLineEdit>
#include <QShortcut>
#include <QtWidgets/QTextEdit>

#include <atomic>

namespace Tele {
namespace {

using namespace GiftStudio;

enum class Tab {
	Collection,
	Model,
	Backdrop,
	Symbol,
};

constexpr auto kScales = std::array{ 1, 2, 4 };
constexpr auto kDefaultScale = 1;
constexpr auto kMaxTitle = 64;
constexpr auto kMaxNumber = 24;
constexpr auto kMaxLink = 256;
constexpr auto kMaxDigits = 4;
constexpr auto kMinSide = 128;
constexpr auto kMaxSide = 4096;
constexpr auto kMinPercent = 50;
constexpr auto kMaxPercent = 150;
constexpr auto kPercentStep = 5;
constexpr auto kPreviewMaxHeight = 300;
constexpr auto kListedRows = 4;
constexpr auto kActionColumns = 3;
constexpr auto kShortcutPriority = 100;
constexpr auto kAngleStep = 15;
constexpr auto kPreferredHeight = 640;
constexpr auto kSectionHeight = 36;
constexpr auto kTooltipDelay = 600;
constexpr auto kLoadModelIndex = -2;

[[nodiscard]] QString FilePrefix(const QString &gift, const QString &model) {
	static const auto kBad = QRegularExpression(
		u"[\\\\/:*?\"<>|\\x00-\\x1F]"_q);
	auto result = (gift + ' ' + model).trimmed();
	result.replace(kBad, u"_"_q);
	return result.isEmpty() ? u"gift"_q : result;
}

[[nodiscard]] QString NormalizeName(QString text, bool loose) {
	static constexpr auto kApostrophes = std::array<char16_t, 6>{
		u'\u2019',
		u'\u2018',
		u'\u02BC',
		u'\u00B4',
		u'`',
		u'\u2032',
	};
	for (const auto ch : kApostrophes) {
		text.replace(QChar(ch), QChar('\''));
	}
	text = text.normalized(
		QString::NormalizationForm_KC).toLower().simplified();
	if (!loose) {
		return text;
	}
	auto result = QString();
	result.reserve(text.size());
	for (const auto ch : text) {
		if (ch.isLetterOrNumber()) {
			result.append(ch);
		}
	}
	return result;
}

template <typename List, typename Name>
[[nodiscard]] int MatchName(
		const List &list,
		const QString &target,
		Name &&name) {
	if (target.trimmed().isEmpty()) {
		return -1;
	}
	for (const auto loose : { false, true }) {
		const auto wanted = NormalizeName(target, loose);
		if (wanted.isEmpty()) {
			continue;
		}
		for (auto i = 0; i != int(list.size()); ++i) {
			if (NormalizeName(name(list[i]), loose) == wanted) {
				return i;
			}
		}
	}
	return -1;
}

[[nodiscard]] QString ParseSlug(QString text) {
	text = text.trimmed();
	static const auto kLink = QRegularExpression(
		u"^(?:(?:https?://)?(?:www\\.)?(?:t\\.me|telegram\\.me|telegram\\.dog)"
		"/nft/|tg://nft\\?(?:.*&)?slug=|nft/)([A-Za-z0-9._\\-]+)"_q,
		QRegularExpression::CaseInsensitiveOption);
	static const auto kSlug = QRegularExpression(
		u"^([A-Za-z0-9._]+-\\d+)$"_q);
	if (const auto match = kLink.match(text); match.hasMatch()) {
		return match.captured(1);
	} else if (const auto match = kSlug.match(text); match.hasMatch()) {
		return match.captured(1);
	}
	return QString();
}

[[nodiscard]] int PickIndex(
		const std::vector<int> &permilles,
		bool weighted) {
	const auto count = int(permilles.size());
	auto total = uint64(0);
	auto allowed = std::vector<int>();
	for (auto i = 0; i != count; ++i) {
		if (permilles[i] > 0) {
			total += uint64(permilles[i]);
		}
		if (permilles[i] >= 0) {
			allowed.push_back(i);
		}
	}
	if (allowed.empty()) {
		return -1;
	} else if (!weighted || !total) {
		return allowed[base::RandomIndex(int(allowed.size()))];
	}
	auto value = base::RandomValue<uint64>() % total;
	for (auto i = 0; i != count; ++i) {
		if (permilles[i] <= 0) {
			continue;
		}
		const auto weight = uint64(permilles[i]);
		if (value < weight) {
			return i;
		}
		value -= weight;
	}
	return allowed.back();
}

[[nodiscard]] std::vector<int> ModelPermilles(
		const std::vector<Attribute> &models) {
	auto result = std::vector<int>();
	result.reserve(models.size());
	for (const auto &model : models) {
		result.push_back(model.custom ? -1 : model.permille);
	}
	return result;
}

[[nodiscard]] int FindExactModel(
		const std::vector<Attribute> &models,
		const QString &key) {
	const auto i = ranges::find(models, key, &Attribute::key);
	return (i != end(models)) ? int(i - begin(models)) : -1;
}

void PaintLoadPreview(QPainter &p, QRect rect) {
	auto hq = PainterHighQualityEnabler(p);
	p.setPen(Qt::NoPen);
	p.setBrush(st::windowBgOver);
	p.drawEllipse(rect);
	auto pen = st::windowSubTextFg->p;
	pen.setWidthF(style::ConvertScaleExact(2.));
	pen.setCapStyle(Qt::RoundCap);
	p.setPen(pen);
	const auto center = QRectF(rect).center();
	const auto half = rect.width() / 4.;
	p.drawLine(
		QPointF(center.x() - half, center.y()),
		QPointF(center.x() + half, center.y()));
	p.drawLine(
		QPointF(center.x(), center.y() - half),
		QPointF(center.x(), center.y() + half));
}

[[nodiscard]] not_null<Ui::RoundButton*> MakeButton(
		not_null<QWidget*> parent,
		rpl::producer<QString> text,
		bool primary) {
	const auto result = Ui::CreateChild<Ui::RoundButton>(
		parent.get(),
		std::move(text),
		primary ? st::defaultActiveButton : st::defaultLightButton);
	result->setTextTransform(Ui::RoundButtonTextTransform::NoTransform);
	if (!primary) {
		rpl::single(rpl::empty) | rpl::then(
			style::PaletteChanged()
		) | rpl::on_next([=] {
			result->setBrushOverride(QBrush(st::lightButtonBgOver->c));
		}, result->lifetime());
	}
	return result;
}

[[nodiscard]] int Percent(float64 value) {
	return int(base::SafeRound(value * 100.));
}

[[nodiscard]] int InnerWidth(not_null<Ui::RpWidget*> widget) {
	return widget->widthNoMargins();
}

[[nodiscard]] int InnerHeight(not_null<Ui::RpWidget*> widget) {
	return widget->heightNoMargins();
}

void PlaceCentered(not_null<Ui::RpWidget*> widget, int left, int height) {
	widget->moveToLeft(left, (height - InnerHeight(widget)) / 2);
}

class HintButton final
	: public Ui::IconButton
	, public Ui::AbstractTooltipShower {
public:
	HintButton(
		QWidget *parent,
		const style::IconButton &st,
		QString hint);

	void setHint(QString hint);

	QString tooltipText() const override;
	QPoint tooltipPos() const override;
	bool tooltipWindowActive() const override;

protected:
	void enterEventHook(QEnterEvent *e) override;
	void leaveEventHook(QEvent *e) override;

private:
	QString _hint;

};

HintButton::HintButton(
	QWidget *parent,
	const style::IconButton &st,
	QString hint)
: IconButton(parent, st)
, _hint(std::move(hint)) {
	setAccessibleName(_hint);
}

void HintButton::setHint(QString hint) {
	_hint = std::move(hint);
	setAccessibleName(_hint);
}

QString HintButton::tooltipText() const {
	return _hint;
}

QPoint HintButton::tooltipPos() const {
	return QCursor::pos();
}

bool HintButton::tooltipWindowActive() const {
	return Ui::AppInFocus() && Ui::InFocusChain(window());
}

void HintButton::enterEventHook(QEnterEvent *e) {
	Ui::Tooltip::Show(kTooltipDelay, this);
	IconButton::enterEventHook(e);
}

void HintButton::leaveEventHook(QEvent *e) {
	Ui::Tooltip::Hide();
	IconButton::leaveEventHook(e);
}

class SectionHeader final : public Ui::AbstractButton {
public:
	SectionHeader(QWidget *parent, QString title);

	void setSummary(const QString &summary);
	void setExpanded(bool expanded);

protected:
	void paintEvent(QPaintEvent *e) override;
	void onStateChanged(State was, StateChangeSource source) override;

private:
	QString _title;
	QString _summary;
	bool _expanded = false;

};

SectionHeader::SectionHeader(QWidget *parent, QString title)
: AbstractButton(parent)
, _title(std::move(title)) {
	resize(st::boxWideWidth, style::ConvertScale(kSectionHeight));
	setAccessibleName(_title);
}

void SectionHeader::setSummary(const QString &summary) {
	if (_summary != summary) {
		_summary = summary;
		update();
	}
}

void SectionHeader::setExpanded(bool expanded) {
	if (_expanded != expanded) {
		_expanded = expanded;
		update();
	}
}

void SectionHeader::onStateChanged(State was, StateChangeSource source) {
	update();
}

void SectionHeader::paintEvent(QPaintEvent *e) {
	auto p = QPainter(this);
	auto hq = PainterHighQualityEnabler(p);
	if (isOver() || isDown()) {
		p.setPen(Qt::NoPen);
		p.setBrush(st::windowBgOver);
		p.drawRoundedRect(rect(), st::boxRadius, st::boxRadius);
	}
	const auto left = st::boxRadius;
	const auto arrow = style::ConvertScale(4);
	const auto arrowSpace = 4 * arrow + left;
	const auto &titleFont = st::semiboldFont;
	const auto &font = st::normalFont;
	const auto titleWidth = titleFont->width(_title);
	p.setFont(titleFont->f);
	p.setPen(st::windowFg);
	p.drawText(
		left,
		(height() - titleFont->height) / 2 + titleFont->ascent,
		_title);
	if (!_summary.isEmpty()) {
		const auto from = left + titleWidth;
		const auto available = width() - from - arrowSpace;
		if (available > 0) {
			p.setFont(font->f);
			p.setPen(st::windowSubTextFg);
			p.drawText(
				from,
				(height() - font->height) / 2 + font->ascent,
				font->elided(u" \u00B7 "_q + _summary, available));
		}
	}
	auto pen = st::windowSubTextFg->p;
	pen.setWidthF(style::ConvertScaleExact(1.5));
	pen.setCapStyle(Qt::RoundCap);
	pen.setJoinStyle(Qt::RoundJoin);
	p.setPen(pen);
	p.setBrush(Qt::NoBrush);
	const auto cx = width() - left - 2. * arrow;
	const auto cy = height() / 2.;
	auto path = QPainterPath();
	if (_expanded) {
		path.moveTo(cx - arrow, cy - arrow / 2.);
		path.lineTo(cx, cy + arrow / 2.);
		path.lineTo(cx + arrow, cy - arrow / 2.);
	} else {
		path.moveTo(cx - arrow / 2., cy - arrow);
		path.lineTo(cx + arrow / 2., cy);
		path.lineTo(cx - arrow / 2., cy + arrow);
	}
	p.drawPath(path);
}

struct Pending {
	QString model;
	QString backdrop;
	QString symbol;
	QString title;
	QString number;
	bool active = false;
};

struct SliderSpec {
	QString title;
	std::vector<int> values;
	Fn<QString(int)> format;
};

[[nodiscard]] std::vector<int> Range(int from, int till, int step) {
	auto result = std::vector<int>();
	for (auto value = from; value <= till; value += step) {
		result.push_back(value);
	}
	return result;
}

[[nodiscard]] QString PercentText(int value) {
	return QString::number(value) + '%';
}

[[nodiscard]] QString SpeedText(int value) {
	return QString::number(value / 100.) + u"\u00D7"_q;
}

struct State {
	Renderer renderer;
	std::vector<QString> gifts;
	QString gift;
	Parts parts;
	bool partsReady = false;
	int model = -1;
	int backdrop = -1;
	int symbol = -1;
	uint64 partsRequest = 0;
	uint64 modelRequest = 0;
	uint64 symbolRequest = 0;
	mtpRequestId linkRequest = 0;
	Pending pending;
	Tab tab = Tab::Collection;
	std::array<bool, 4> locks = {};
	QString query;
	QString status;
	QString initialSlug;
	bool randomParts = false;
	bool modelFailed = false;
	rpl::variable<bool> playing = true;
	int frame = 0;
	int startFrame = 0;
	crl::time started = 0;
	Options options;
	Motion motion;
	int preset = kDefaultScale;
	float64 aspect = 1.;
	bool keepAspect = true;
	bool updating = false;
	bool weighted = false;
	bool busy = false;
	rpl::variable<OwnedQuery> owned;
	rpl::variable<QString> modelName;
	rpl::variable<QString> backdropName;
	rpl::variable<QString> symbolName;
	std::unique_ptr<Sweep> sweep;
	Ui::Animations::Basic animation;
	std::shared_ptr<std::atomic<bool>> alive
		= std::make_shared<std::atomic<bool>>(true);
	std::vector<Fn<void()>> syncers;
	std::vector<Fn<void()>> summaries;
	int maxHeight = 0;

	Fn<void(QString)> toast;
	Fn<void()> relayout;
	Fn<void(bool)> refreshList;
	Fn<void(QString)> selectGift;
	Fn<void(int)> selectModel;
	Fn<void(int)> selectBackdrop;
	Fn<void(int)> selectSymbol;
	Fn<void()> applyPending;
	Fn<void()> applyOptions;
	Fn<void()> updateTexts;
	Fn<void()> updateFrame;
	Fn<void()> syncControls;
	Fn<void()> remember;
	Fn<void()> refreshSummaries;
	Fn<void()> refreshLock;
	Fn<void()> roll;
	bool rollMode = false;
};

void SweepBox(
		not_null<Ui::GenericBox*> box,
		Fn<void(SweepKind, SweepOutput)> start) {
	box->setTitle(rpl::single(Lower(u"Sweep"_q)));
	const auto kind = std::make_shared<Ui::RadioenumGroup<SweepKind>>(
		SweepKind::Backdrops);
	const auto output = std::make_shared<Ui::RadioenumGroup<SweepOutput>>(
		SweepOutput::Sheet);
	const auto radio = [&](auto group, auto value, const QString &text) {
		box->addRow(object_ptr<Ui::Radioenum<decltype(value)>>(
			box,
			group,
			value,
			Lower(text),
			st::defaultBoxCheckbox));
	};
	Ui::AddSubsectionTitle(
		box->verticalLayout(),
		rpl::single(Lower(u"Render"_q)));
	radio(kind, SweepKind::Backdrops, u"This model with every backdrop"_q);
	radio(kind, SweepKind::Symbols, u"This model with every symbol"_q);
	radio(kind, SweepKind::Models, u"Every model with this backdrop"_q);
	Ui::AddSkip(box->verticalLayout());
	Ui::AddSubsectionTitle(
		box->verticalLayout(),
		rpl::single(Lower(u"Save as"_q)));
	radio(output, SweepOutput::Sheet, u"One contact sheet PNG"_q);
	radio(output, SweepOutput::Folder, u"A folder of PNGs"_q);
	box->addButton(rpl::single(Lower(u"Start"_q)), [=] {
		const auto chosenKind = kind->current();
		const auto chosenOutput = output->current();
		box->closeBox();
		start(chosenKind, chosenOutput);
	});
	box->addButton(tr::lng_cancel(), [=] {
		box->closeBox();
	});
}

void GiftStudioBox(
		not_null<Ui::GenericBox*> box,
		not_null<Window::SessionController*> controller,
		QString slug) {
	const auto state = box->lifetime().make_state<State>();
	box->lifetime().add([alive = state->alive] {
		*alive = false;
	});
	state->initialSlug = slug;
	const auto session = &controller->session();
	const auto show = controller->uiShow();
	state->toast = [=](QString text) {
		ShowTeleToast(show, text);
	};
	const auto previewWidth = int(st::boxWideWidth);
	const auto previewMaxHeight = style::ConvertScale(kPreviewMaxHeight);
	const auto column = st::boxWidth;
	const auto padding = st::boxRowPadding.left();
	const auto skip = padding / 2;
	const auto line = skip / 2;
	state->options.canvas = DefaultCanvas(
		LayoutKind::Cover,
		kScales[kDefaultScale]);
	state->aspect = state->options.canvas.height()
		/ float64(state->options.canvas.width());
	state->renderer.setOptions(state->options);

	box->setWidth(column + previewWidth + 2 * padding);
	box->setTitle(rpl::single(Lower(u"Gift studio"_q)));
	box->addButton(tr::lng_close(), [=] {
		box->closeBox();
	});

	const auto body = box->addRow(
		object_ptr<Ui::RpWidget>(box),
		style::margins());
	const auto tabs = Ui::CreateChild<Ui::SettingsSlider>(
		body,
		st::defaultTabsSlider);
	tabs->setSections({
		Lower(u"Collection"_q),
		Lower(u"Model"_q),
		Lower(u"Backdrop"_q),
		Lower(u"Symbol"_q),
	});
	const auto search = Ui::CreateChild<Ui::MultiSelect>(
		body,
		st::defaultMultiSelect,
		rpl::single(Lower(u"Search"_q)));
	const auto listInfo = Ui::CreateChild<Ui::FlatLabel>(
		body,
		QString(),
		st::boxDividerLabel);
	const auto lock = Ui::CreateChild<HintButton>(
		body,
		st::stickerSetBoxMenu,
		QString());
	lock->setIconOverride(&st::menuIconLock, &st::menuIconLock);
	const auto dice = Ui::CreateChild<HintButton>(
		body,
		st::stickerSetBoxMenu,
		QString());
	dice->setIconOverride(
		&st::menuIconCraftTraits,
		&st::menuIconCraftTraits);
	const auto scroll = Ui::CreateChild<Ui::ScrollArea>(body, st::boxScroll);
	const auto list = scroll->setOwnedWidget(
		object_ptr<PickerList>(scroll)).data();
	const auto titleField = Ui::CreateChild<Ui::InputField>(
		body,
		st::defaultInputField,
		rpl::single(Lower(u"Title"_q)),
		QString());
	titleField->setMaxLength(kMaxTitle);
	const auto numberField = Ui::CreateChild<Ui::InputField>(
		body,
		st::defaultInputField,
		rpl::single(Lower(u"Number"_q)),
		QString());
	numberField->setMaxLength(kMaxNumber);
	const auto linkField = Ui::CreateChild<Ui::InputField>(
		body,
		st::defaultInputField,
		rpl::single(Lower(u"Gift link or studio code"_q)),
		QString());
	linkField->setMaxLength(kMaxLink);
	const auto linkButton = MakeButton(
		body,
		rpl::single(Lower(u"Load"_q)),
		false);

	const auto rightScroll = Ui::CreateChild<Ui::ScrollArea>(
		body,
		st::boxScroll);
	const auto root = rightScroll->setOwnedWidget(
		object_ptr<Ui::VerticalLayout>(rightScroll)).data();
	root->resizeToWidth(previewWidth);
	const auto modes = root->add(
		object_ptr<Ui::SettingsSlider>(root, st::defaultTabsSlider),
		style::margins());
	modes->setSections({
		Lower(u"Studio"_q),
		Lower(u"Roll"_q),
		Lower(u"Grid"_q),
	});
	modes->setActiveSectionFast(0);
	const auto studioWrap = root->add(
		object_ptr<Ui::SlideWrap<Ui::VerticalLayout>>(
			root,
			object_ptr<Ui::VerticalLayout>(root)));
	const auto rollWrap = root->add(
		object_ptr<Ui::SlideWrap<Ui::VerticalLayout>>(
			root,
			object_ptr<Ui::VerticalLayout>(root)));
	rollWrap->hide(anim::type::instant);
	const auto panel = studioWrap->entity();
	panel->resizeToWidth(previewWidth);
	rollWrap->entity()->resizeToWidth(previewWidth);

	const auto addRow = [&](not_null<Ui::VerticalLayout*> to, int height) {
		const auto row = to->add(
			object_ptr<Ui::RpWidget>(to),
			style::margins(0, 0, 0, line));
		row->resize(previewWidth, height);
		return row;
	};
	const auto addNote = [&](
			not_null<Ui::VerticalLayout*> to,
			rpl::producer<QString> text) {
		const auto result = to->add(
			object_ptr<Ui::SlideWrap<Ui::FlatLabel>>(
				to,
				object_ptr<Ui::FlatLabel>(
					to,
					std::move(text),
					st::boxDividerLabel)),
			style::margins(0, 0, 0, line));
		result->hide(anim::type::instant);
		return result;
	};
	const auto addCheck = [&](
			not_null<Ui::VerticalLayout*> to,
			const QString &text,
			bool checked) {
		const auto row = addRow(to, st::defaultCheck.diameter);
		const auto result = Ui::CreateChild<Ui::Checkbox>(
			row,
			Lower(text),
			checked);
		row->resize(previewWidth, InnerHeight(result));
		PlaceCentered(result, 0, row->height());
		return result;
	};
	const auto sliderHeight = st::defaultContinuousSlider.seekSize.height()
		* 3;
	const auto addSlider = [&](
			not_null<Ui::VerticalLayout*> to,
			SliderSpec spec,
			Fn<int()> current,
			Fn<void(int)> apply) {
		const auto row = addRow(to, sliderHeight);
		const auto label = Ui::CreateChild<Ui::FlatLabel>(
			row,
			QString(),
			st::defaultFlatLabel);
		const auto slider = Ui::CreateChild<Ui::MediaSlider>(
			row,
			st::defaultContinuousSlider);
		const auto title = Lower(spec.title);
		const auto values = spec.values;
		const auto format = spec.format;
		const auto set = [=](int value) {
			label->setText(title + ' ' + format(value));
		};
		const auto count = int(values.size());
		slider->setPseudoDiscrete(
			count,
			[=](int index) { return values[index]; },
			current(),
			[=](int value) {
				set(value);
				apply(value);
			});
		set(current());
		row->resize(
			previewWidth,
			std::max(label->height(), sliderHeight));
		row->widthValue() | rpl::on_next([=](int width) {
			const auto half = width / 2;
			label->resizeToWidth(half - skip);
			PlaceCentered(label, 0, row->height());
			slider->setGeometry(
				half,
				(row->height() - sliderHeight) / 2,
				width - half,
				sliderHeight);
		}, row->lifetime());
		state->syncers.push_back([=] {
			const auto value = current();
			auto index = count - 1;
			for (auto i = 0; i != count; ++i) {
				if (values[i] >= value) {
					index = i;
					break;
				}
			}
			slider->setValue((count > 1) ? (index / float64(count - 1)) : 0.);
			set(value);
		});
		return slider;
	};
	const auto addSection = [&](
			const QString &id,
			const QString &title,
			Fn<QString()> summary) {
		Ui::AddSkip(panel, line);
		const auto header = panel->add(
			object_ptr<SectionHeader>(panel, Lower(title)),
			style::margins(0, 0, 0, line));
		const auto wrap = panel->add(
			object_ptr<Ui::SlideWrap<Ui::VerticalLayout>>(
				panel,
				object_ptr<Ui::VerticalLayout>(panel)));
		const auto expanded = SectionExpanded(id);
		wrap->toggle(expanded, anim::type::instant);
		header->setExpanded(expanded);
		header->setClickedCallback([=] {
			const auto now = !wrap->toggled();
			wrap->toggle(now, anim::type::normal);
			header->setExpanded(now);
			SetSectionExpanded(id, now);
		});
		state->summaries.push_back([=] {
			header->setSummary(summary());
		});
		const auto content = wrap->entity();
		content->resizeToWidth(previewWidth);
		return content;
	};

	const auto previewRow = addRow(panel, previewWidth / 2);
	const auto preview = Ui::CreateChild<Ui::RpWidget>(previewRow);

	const auto playRow = addRow(panel, st::defaultLightButton.height);
	const auto play = MakeButton(
		playRow,
		state->playing.value() | rpl::map([](bool playing) {
			return Lower(playing ? u"Pause"_q : u"Play"_q);
		}),
		false);
	{
		const auto &font = st::defaultLightButton.style.font;
		play->setFullWidth(std::max(
			font->width(Lower(u"Pause"_q)),
			font->width(Lower(u"Play"_q))) - st::defaultLightButton.width);
	}
	const auto slider = Ui::CreateChild<Ui::MediaSlider>(
		playRow,
		st::defaultContinuousSlider);
	slider->setAlwaysDisplayMarker(true);
	const auto frameLabel = Ui::CreateChild<Ui::FlatLabel>(
		playRow,
		QString(),
		st::boxDividerLabel);
	rpl::combine(
		playRow->widthValue(),
		frameLabel->heightValue()
	) | rpl::on_next([=](int width, int) {
		const auto height = playRow->height();
		play->moveToLeft(0, 0);
		const auto labelWidth = st::boxDividerLabel.style.font->width(
			u"0000 / 0000"_q);
		frameLabel->resizeToWidth(labelWidth);
		PlaceCentered(frameLabel, width - labelWidth, height);
		const auto left = play->width() + skip;
		slider->setGeometry(
			left,
			(height - sliderHeight) / 2,
			width - labelWidth - skip - left,
			sliderHeight);
	}, playRow->lifetime());

	const auto sourceNote = addNote(panel, rpl::single(QString()));
	const auto sourceLabel = sourceNote->entity();
	const auto refreshSource = [=] {
		const auto regular = IsRegularGift(state->gift);
		if (regular) {
			const auto source = RegularSource(state->gift);
			auto text = TextWithEntities{ source.isEmpty()
				? Lower(u"A regular gift: backdrops and symbols come from "
					"every collection. "_q)
				: Lower(u"A regular gift: backdrops and symbols come from "
					"%1. "_q).arg(source) };
			text.append(Ui::Text::Link(Lower(u"Change"_q)));
			sourceLabel->setMarkedText(text);
		}
		sourceNote->toggle(regular, anim::type::instant);
	};

	const auto layouts = panel->add(
		object_ptr<Ui::SettingsSlider>(panel, st::defaultSettingsSlider),
		style::margins(0, line, 0, line));
	layouts->setSections({
		Lower(u"Cover"_q),
		Lower(u"Tile"_q),
		Lower(u"Sticker"_q),
		Lower(u"Card"_q),
	});
	layouts->setActiveSectionFast(0);

	const auto presets = panel->add(
		object_ptr<Ui::SettingsSlider>(panel, st::defaultSettingsSlider),
		style::margins(0, 0, 0, line));
	auto presetSections = std::vector<QString>();
	for (const auto scale : kScales) {
		presetSections.push_back(QString::number(scale) + 'x');
	}
	presetSections.push_back(Lower(u"Custom"_q));
	presets->setSections(presetSections);
	presets->setActiveSectionFast(kDefaultScale);
	const auto sizeWrap = panel->add(
		object_ptr<Ui::SlideWrap<Ui::VerticalLayout>>(
			panel,
			object_ptr<Ui::VerticalLayout>(panel)));
	sizeWrap->hide(anim::type::instant);
	const auto sizeRow = addRow(
		sizeWrap->entity(),
		st::defaultInputField.heightMin);
	const auto widthField = Ui::CreateChild<Ui::InputField>(
		sizeRow,
		st::defaultInputField,
		rpl::single(Lower(u"Width"_q)),
		QString::number(state->options.canvas.width()));
	widthField->setMaxLength(kMaxDigits);
	const auto heightField = Ui::CreateChild<Ui::InputField>(
		sizeRow,
		st::defaultInputField,
		rpl::single(Lower(u"Height"_q)),
		QString::number(state->options.canvas.height()));
	heightField->setMaxLength(kMaxDigits);
	const auto keepAspect = Ui::CreateChild<Ui::Checkbox>(
		sizeRow,
		Lower(u"Keep aspect"_q),
		true);
	sizeRow->resize(previewWidth, widthField->height());
	sizeRow->widthValue() | rpl::on_next([=](int width) {
		const auto checkWidth = InnerWidth(keepAspect);
		const auto field = (width - checkWidth - 2 * skip) / 2;
		widthField->resizeToWidth(field);
		heightField->resizeToWidth(field);
		widthField->moveToLeft(0, 0);
		heightField->moveToLeft(field + skip, 0);
		PlaceCentered(keepAspect, 2 * (field + skip), sizeRow->height());
	}, sizeRow->lifetime());
	const auto mp4Note = addNote(panel, rpl::single(QString()));
	const auto mp4NoteLabel = mp4Note->entity();

	const auto exportsRow = addRow(
		panel,
		2 * st::defaultActiveButton.height + line);
	const auto more = Ui::CreateChild<HintButton>(
		exportsRow,
		st::stickerSetBoxMenu,
		Lower(u"More"_q));
	const auto tgsWrap = addNote(panel, rpl::single(QString()));
	const auto tgsInfo = tgsWrap->entity();

	const auto percents = Range(kMinPercent, kMaxPercent, kPercentStep);
	const auto scene = addSection(u"scene"_q, u"Scene"_q, [=] {
		return Lower(u"model %1, zoom %2"_q)
			.arg(PercentText(Percent(state->options.modelScale)))
			.arg(PercentText(Percent(state->options.zoom)));
	});
	addSlider(
		scene,
		{ u"Model size"_q, percents, PercentText },
		[=] { return Percent(state->options.modelScale); },
		[=](int value) {
			state->options.modelScale = value / 100.;
			state->applyOptions();
		});
	addSlider(
		scene,
		{ u"Zoom"_q, percents, PercentText },
		[=] { return Percent(state->options.zoom); },
		[=](int value) {
			state->options.zoom = value / 100.;
			state->applyOptions();
		});

	const auto background = addSection(
		u"background"_q,
		u"Background"_q,
		[=] {
			const auto &o = state->options;
			const auto &bg = o.background;
			auto result = (bg.kind == BackgroundKind::Backdrop)
				? Lower(u"backdrop"_q)
				: (bg.kind == BackgroundKind::Transparent)
				? Lower(u"none"_q)
				: bg.linear
				? Lower(u"custom linear %1\u00B0"_q).arg(bg.angle)
				: Lower(u"custom radial"_q);
			if (Percent(o.patternOpacity) != 100
				|| Percent(o.patternDensity) != 100) {
				result += Lower(u", pattern %1 \u00D7 %2"_q)
					.arg(PercentText(Percent(o.patternOpacity)))
					.arg(PercentText(Percent(o.patternDensity)));
			}
			if (o.rounded) {
				result += Lower(u", rounded"_q);
			}
			return result;
		});
	const auto backgrounds = background->add(
		object_ptr<Ui::SettingsSlider>(
			background,
			st::defaultSettingsSlider),
		style::margins(0, 0, 0, line));
	backgrounds->setSections({
		Lower(u"Backdrop"_q),
		Lower(u"Custom"_q),
		Lower(u"None"_q),
	});
	backgrounds->setActiveSectionFast(0);
	const auto customWrap = background->add(
		object_ptr<Ui::SlideWrap<Ui::VerticalLayout>>(
			background,
			object_ptr<Ui::VerticalLayout>(background)));
	const auto custom = customWrap->entity();
	const auto colorsRow = addRow(custom, st::defaultLightButton.height);
	const auto firstSwatch = Ui::CreateChild<ColorSwatch>(
		colorsRow,
		Lower(u"From"_q));
	const auto secondSwatch = Ui::CreateChild<ColorSwatch>(
		colorsRow,
		Lower(u"To"_q));
	colorsRow->widthValue() | rpl::on_next([=](int width) {
		const auto half = (width - skip) / 2;
		firstSwatch->setGeometry(0, 0, half, colorsRow->height());
		secondSwatch->setGeometry(
			half + skip,
			0,
			width - skip - half,
			colorsRow->height());
	}, colorsRow->lifetime());
	const auto linear = addCheck(custom, u"Linear"_q, false);
	addSlider(
		custom,
		{
			u"Angle"_q,
			Range(0, 360, kAngleStep),
			[](int value) { return QString::number(value) + u"\u00B0"_q; },
		},
		[=] { return state->options.background.angle; },
		[=](int value) {
			state->options.background.angle = value;
			state->applyOptions();
		});
	addSlider(
		background,
		{ u"Pattern opacity"_q, Range(0, 200, 10), PercentText },
		[=] { return Percent(state->options.patternOpacity); },
		[=](int value) {
			state->options.patternOpacity = value / 100.;
			state->applyOptions();
		});
	addSlider(
		background,
		{
			u"Pattern density"_q,
			{ 25, 50, 75, 100, 125, 150, 200, 300 },
			PercentText,
		},
		[=] { return Percent(state->options.patternDensity); },
		[=](int value) {
			state->options.patternDensity = value / 100.;
			state->applyOptions();
		});
	const auto rounded = addCheck(background, u"Rounded corners"_q, false);
	const auto roundedNote = addNote(background, rpl::single(
		Lower(u"MP4 stays square: H.264 has no transparency."_q)));

	const auto text = addSection(u"text"_q, u"Text"_q, [=] {
		const auto &o = state->options.text;
		auto shown = QStringList();
		if (o.title) {
			shown.push_back(Lower(u"title"_q));
		}
		if (o.number) {
			shown.push_back(Lower(u"number"_q));
		}
		if (o.subtitle) {
			shown.push_back(o.customSubtitle.isEmpty()
				? Lower(u"subtitle"_q)
				: Lower(u"custom subtitle"_q));
		}
		if (!o.customModel.isEmpty()
			|| !o.customBackdrop.isEmpty()
			|| !o.customSymbol.isEmpty()) {
			shown.push_back(Lower(u"custom names"_q));
		}
		auto result = shown.isEmpty()
			? Lower(u"hidden"_q)
			: shown.join(u", "_q);
		if (Percent(o.scale) != 100) {
			result += u", "_q + PercentText(Percent(o.scale));
		}
		return result;
	});
	const auto textRow = addRow(text, st::defaultCheck.diameter);
	const auto showTitle = Ui::CreateChild<Ui::Checkbox>(
		textRow,
		Lower(u"Title"_q),
		true);
	const auto showNumber = Ui::CreateChild<Ui::Checkbox>(
		textRow,
		Lower(u"Number"_q),
		true);
	const auto showSubtitle = Ui::CreateChild<Ui::Checkbox>(
		textRow,
		Lower(u"Subtitle"_q),
		true);
	textRow->resize(previewWidth, InnerHeight(showTitle));
	textRow->widthValue() | rpl::on_next([=](int width) {
		const auto third = width / 3;
		const auto height = textRow->height();
		PlaceCentered(showTitle, 0, height);
		PlaceCentered(showNumber, third, height);
		PlaceCentered(showSubtitle, 2 * third, height);
	}, textRow->lifetime());
	const auto showRarity = addCheck(text, u"Rarity row on the card"_q, true);
	const auto showTgsText = addCheck(text, u"Include text in TGS"_q, true);
	const auto subtitleField = text->add(
		object_ptr<Ui::InputField>(
			text,
			st::defaultInputField,
			rpl::single(Lower(u"Custom subtitle"_q)),
			QString()),
		style::margins(0, 0, 0, line));
	subtitleField->setMaxLength(kMaxTitle);
	const auto addNameField = [&](
			const rpl::variable<QString> &name,
			const QString &fallback) {
		const auto result = text->add(
			object_ptr<Ui::InputField>(
				text,
				st::defaultInputField,
				name.value() | rpl::map([=](const QString &value) {
					return value.isEmpty() ? Lower(fallback) : value;
				}),
				QString()),
			style::margins(0, 0, 0, line));
		result->setMaxLength(kMaxTitle);
		return result;
	};
	const auto modelNameField = addNameField(
		state->modelName,
		u"Model name"_q);
	const auto backdropNameField = addNameField(
		state->backdropName,
		u"Backdrop name"_q);
	const auto symbolNameField = addNameField(
		state->symbolName,
		u"Symbol name"_q);
	addNote(text, rpl::single(Lower(
		u"Renames the model, backdrop and symbol on the card. "
		"Leave empty to keep the real names."_q)))->show(
			anim::type::instant);
	addSlider(
		text,
		{ u"Text size"_q, Range(50, 200, 10), PercentText },
		[=] { return Percent(state->options.text.scale); },
		[=](int value) {
			state->options.text.scale = value / 100.;
			state->applyOptions();
		});

	const auto animation = addSection(
		u"animation"_q,
		u"Animation"_q,
		[=] {
			const auto &m = state->motion;
			auto result = SpeedText(Percent(m.speed));
			if (m.from > 0 || m.till >= 0) {
				const auto last = std::max(
					state->renderer.modelFrames(),
					1);
				result += Lower(u", frames %1\u2013%2"_q)
					.arg(m.from + 1)
					.arg((m.till < 0) ? last : (m.till + 1));
			}
			if (m.pingPong) {
				result += Lower(u", ping-pong"_q);
			}
			return result;
		});
	const auto motionChanged = [=] {
		state->renderer.setMotion(state->motion);
		state->frame = 0;
		state->updateFrame();
		state->refreshSummaries();
	};
	addSlider(
		animation,
		{ u"Speed"_q, { 25, 50, 75, 100, 150, 200, 300, 400 }, SpeedText },
		[=] { return Percent(state->motion.speed); },
		[=](int value) {
			state->motion.speed = value / 100.;
			motionChanged();
		});
	const auto frameSlider = [&](bool start) {
		const auto row = addRow(animation, sliderHeight);
		const auto label = Ui::CreateChild<Ui::FlatLabel>(
			row,
			QString(),
			st::defaultFlatLabel);
		const auto control = Ui::CreateChild<Ui::MediaSlider>(
			row,
			st::defaultContinuousSlider);
		control->setAlwaysDisplayMarker(true);
		const auto title = Lower(start ? u"From frame"_q : u"To frame"_q);
		const auto last = [=] {
			return std::max(state->renderer.modelFrames() - 1, 0);
		};
		const auto current = [=] {
			const auto value = start
				? state->motion.from
				: state->motion.till;
			return (value < 0) ? last() : std::clamp(value, 0, last());
		};
		const auto sync = [=] {
			label->setText(title + ' ' + QString::number(current() + 1));
			control->setValue(last() ? (current() / float64(last())) : 0.);
		};
		const auto changed = [=](float64 value) {
			const auto frame = int(base::SafeRound(value * last()));
			if (start) {
				state->motion.from = frame;
				if (state->motion.till >= 0 && state->motion.till < frame) {
					state->motion.till = frame;
				}
			} else {
				state->motion.till = (frame >= last()) ? -1 : frame;
				state->motion.from = std::min(
					state->motion.from,
					std::max(frame, 0));
			}
			motionChanged();
			state->syncControls();
		};
		control->setChangeProgressCallback(changed);
		control->setChangeFinishedCallback(changed);
		row->resize(previewWidth, std::max(label->height(), sliderHeight));
		row->widthValue() | rpl::on_next([=](int width) {
			const auto half = width / 2;
			label->resizeToWidth(half - skip);
			PlaceCentered(label, 0, row->height());
			control->setGeometry(
				half,
				(row->height() - sliderHeight) / 2,
				width - half,
				sliderHeight);
		}, row->lifetime());
		state->syncers.push_back(sync);
	};
	frameSlider(true);
	frameSlider(false);
	const auto pingPong = addCheck(animation, u"Ping-pong"_q, false);

	const auto combination = addSection(
		u"combination"_q,
		u"Rarity and randomizing"_q,
		[=] {
			const auto odds = state->renderer.texts().rarity;
			return odds.isEmpty() ? Lower(u"unknown rarity"_q) : odds;
		});
	const auto rarityLabel = combination->add(
		object_ptr<RarityLabel>(combination),
		style::margins(0, 0, 0, line));
	const auto ownedLabel = combination->add(
		object_ptr<Ui::FlatLabel>(
			combination,
			QString(),
			st::boxDividerLabel),
		style::margins(0, 0, 0, line));
	const auto randomizeRow = addRow(
		combination,
		st::defaultLightButton.height);
	const auto randomize = MakeButton(
		randomizeRow,
		rpl::single(Lower(u"Randomize all"_q)),
		false);
	const auto weighted = Ui::CreateChild<Ui::Checkbox>(
		randomizeRow,
		Lower(u"Weighted by rarity"_q),
		false);
	randomizeRow->widthValue() | rpl::on_next([=](int width) {
		randomize->moveToLeft(0, 0);
		PlaceCentered(
			weighted,
			randomize->width() + padding,
			randomizeRow->height());
	}, randomizeRow->lifetime());
	Ui::AddSkip(panel, skip);

	const auto fillExports = [=](
			std::vector<std::pair<QString, Fn<void()>>> entries) {
		const auto columns = kActionColumns;
		const auto gap = line;
		auto buttons = std::vector<not_null<Ui::RoundButton*>>();
		for (auto &[text, callback] : entries) {
			const auto button = MakeButton(
				exportsRow,
				rpl::single(Lower(text)),
				true);
			button->setClickedCallback(std::move(callback));
			buttons.push_back(button);
		}
		exportsRow->widthValue() | rpl::on_next([=](int width) {
			const auto count = int(buttons.size());
			const auto grid = width - more->width();
			for (auto i = 0; i != count; ++i) {
				const auto index = i / columns;
				const auto inRow = std::min(columns, count - index * columns);
				const auto cell = (grid - inRow * gap) / inRow;
				const auto button = buttons[i];
				button->setFullWidth(cell);
				button->moveToLeft(
					(i % columns) * (cell + gap),
					index * (button->height() + gap));
			}
			more->moveToLeft(
				width - more->width(),
				(exportsRow->height() - more->height()) / 2);
		}, exportsRow->lifetime());
	};

	const auto creditUrl = u"https://t.me/GiftChanges"_q;
	const auto creditParts = Lower(
		u"Parts from %1 (api.changes.tg)"_q).split(u"%1"_q);
	auto creditText = TextWithEntities{ creditParts.value(0) };
	creditText.append(Ui::Text::Link(u"@GiftChanges"_q, creditUrl));
	creditText.append(creditParts.value(1));
	const auto credit = Ui::CreateChild<Ui::FlatLabel>(
		body,
		rpl::single(creditText),
		st::boxDividerLabel);
	credit->setClickHandlerFilter([=](const auto &...) {
		UrlClickHandler::Open(
			creditUrl,
			QVariant::fromValue(ClickHandlerContext{
				.sessionWindow = base::make_weak(controller.get()),
				.show = show,
			}));
		return false;
	});

	const auto previewSize = [=] {
		const auto canvas = state->options.canvas;
		if (canvas.isEmpty()) {
			return QSize(previewWidth, previewWidth / 2);
		}
		const auto scale = std::min(
			previewWidth / float64(canvas.width()),
			previewMaxHeight / float64(canvas.height()));
		return QSize(
			std::max(int(base::SafeRound(canvas.width() * scale)), 1),
			std::max(int(base::SafeRound(canvas.height() * scale)), 1));
	};
	const auto currentTexts = [=] {
		auto result = Texts{
			.title = titleField->getLastText().trimmed(),
			.number = NumberText(numberField->getLastText()),
		};
		const auto &parts = state->parts;
		auto permilles = std::array<int, 3>{};
		if (state->model >= 0) {
			result.model = result.subtitle = parts.models[state->model].name;
			permilles[0] = RarityValue(parts.models[state->model]);
		}
		if (state->backdrop >= 0) {
			result.backdrop = parts.backdrops[state->backdrop].name;
			permilles[1] = parts.backdrops[state->backdrop].permille;
		}
		if (state->symbol >= 0) {
			result.symbol = parts.symbols[state->symbol].name;
			permilles[2] = parts.symbols[state->symbol].permille;
		}
		result.rarity = RarityOdds(permilles[0], permilles[1]);
		return result;
	};
	const auto updateRarity = [=] {
		const auto &parts = state->parts;
		if (state->model < 0 || state->backdrop < 0) {
			rarityLabel->setRarity(QString(), {});
			return;
		}
		const auto model = RarityValue(parts.models[state->model]);
		const auto backdrop = parts.backdrops[state->backdrop].permille;
		const auto odds = RarityOdds(model, backdrop);
		if (odds.isEmpty()) {
			rarityLabel->setRarity(
				Lower(u"Model + backdrop rarity: unknown"_q),
				{});
			return;
		}
		auto pills = std::vector<RarityPill>{
			{ .text = odds, .color = RarityColor(model) },
		};
		if (const auto chance = RarityChance(model, backdrop)
			; !chance.isEmpty()) {
			pills.push_back({ .text = chance });
		}
		rarityLabel->setRarity(
			Lower(u"Model + backdrop rarity:"_q),
			std::move(pills));
	};
	state->updateTexts = [=] {
		const auto texts = currentTexts();
		state->renderer.setTexts(texts);
		state->modelName = texts.model;
		state->backdropName = texts.backdrop;
		state->symbolName = texts.symbol;
		updateRarity();
		const auto &parts = state->parts;
		state->owned = OwnedQuery{
			.collection = IsVirtualCollection(state->gift)
				? QString()
				: state->gift,
			.model = (state->model >= 0)
				? parts.models[state->model].name
				: QString(),
			.backdrop = (state->backdrop >= 0)
				? parts.backdrops[state->backdrop].name
				: QString(),
			.symbol = (state->symbol >= 0)
				? parts.symbols[state->symbol].name
				: QString(),
		};
		if (state->options.layout == LayoutKind::Card) {
			state->applyOptions();
		}
		state->refreshSummaries();
		preview->update();
	};
	OwnedGiftCounts(
		session,
		state->owned.value()
	) | rpl::on_next([=](const OwnedCounts &counts) {
		const auto query = state->owned.current();
		if (!counts.ready || query.collection.isEmpty()) {
			ownedLabel->setText(QString());
			return;
		}
		auto text = TextWithEntities{ counts.collection
			? Lower(u"You own %1 %2: %3 with this model, %4 with this "
				"backdrop, %5 with this symbol, %6 exact. "_q)
				.arg(counts.collection)
				.arg(query.collection)
				.arg(counts.model)
				.arg(counts.backdrop)
				.arg(counts.symbol)
				.arg(counts.exact)
			: Lower(u"You don't own any %1. "_q).arg(query.collection) };
		if (counts.collection) {
			text.append(Ui::Text::Link(Lower(u"Show"_q)));
		}
		ownedLabel->setMarkedText(text);
	}, ownedLabel->lifetime());
	ownedLabel->setClickHandlerFilter([=](const auto &...) {
		ShowOwnedGifts(controller, state->owned.current());
		return false;
	});

	state->applyOptions = [=] {
		if (state->options.layout == LayoutKind::Card
			&& state->preset < int(kScales.size())) {
			const auto size = DefaultCanvas(
				LayoutKind::Card,
				kScales[state->preset],
				state->renderer.texts(),
				state->options);
			if (size != state->options.canvas) {
				state->options.canvas = size;
				state->aspect = size.height() / float64(size.width());
				const auto updating = std::exchange(state->updating, true);
				widthField->setText(QString::number(size.width()));
				heightField->setText(QString::number(size.height()));
				state->updating = updating;
			}
		}
		state->renderer.setOptions(state->options);
		const auto canvas = state->options.canvas;
		const auto mp4 = Mp4Size(canvas);
		const auto capped = (mp4.width() < (canvas.width() & ~1))
			|| (mp4.height() < (canvas.height() & ~1));
		mp4NoteLabel->setText(capped
			? Lower(u"MP4 is capped at %1 \u00D7 %2: H.264 level 5.1 allows "
				"36,864 macroblocks per frame."_q)
				.arg(mp4.width())
				.arg(mp4.height())
			: QString());
		mp4Note->toggle(capped, anim::type::instant);
		roundedNote->toggle(
			state->options.rounded
				&& state->options.layout == LayoutKind::Cover,
			anim::type::instant);
		customWrap->toggle(
			state->options.background.kind == BackgroundKind::Custom,
			anim::type::instant);
		sizeWrap->toggle(
			state->preset >= int(kScales.size()),
			anim::type::instant);
		firstSwatch->setColor(state->options.background.first);
		secondSwatch->setColor(state->options.background.second);
		state->refreshSummaries();
		const auto size = previewSize();
		if (preview->size() != size) {
			preview->resize(size);
			previewRow->resize(previewWidth, size.height());
			preview->moveToLeft((previewWidth - size.width()) / 2, 0);
		}
		preview->update();
	};
	const auto setFields = [=](QSize size) {
		state->updating = true;
		widthField->setText(QString::number(size.width()));
		heightField->setText(QString::number(size.height()));
		state->updating = false;
	};
	const auto setCanvas = [=](QSize size) {
		state->options.canvas = size;
		state->applyOptions();
	};
	const auto applyPreset = [=] {
		if (state->preset >= int(kScales.size())) {
			return;
		}
		const auto size = DefaultCanvas(
			state->options.layout,
			kScales[state->preset],
			state->renderer.texts(),
			state->options);
		state->aspect = size.height() / float64(size.width());
		setFields(size);
		setCanvas(size);
	};
	presets->sectionActivated() | rpl::on_next([=](int section) {
		state->preset = section;
		if (section >= int(kScales.size())) {
			state->applyOptions();
			widthField->setFocus();
			return;
		}
		applyPreset();
	}, presets->lifetime());
	layouts->sectionActivated() | rpl::on_next([=](int section) {
		state->options.layout = LayoutKind(section);
		applyPreset();
		state->applyOptions();
	}, layouts->lifetime());
	const auto parseSide = [](not_null<Ui::InputField*> field) {
		auto ok = false;
		const auto value = field->getLastText().trimmed().toInt(&ok);
		return (ok && value >= kMinSide && value <= kMaxSide) ? value : 0;
	};
	const auto sideChanged = [=](bool horizontal) {
		if (state->updating) {
			return;
		}
		const auto field = horizontal ? widthField : heightField;
		const auto other = horizontal ? heightField : widthField;
		const auto value = parseSide(field);
		if (!value) {
			return;
		}
		auto size = state->options.canvas;
		if (state->keepAspect) {
			const auto counter = int(base::SafeRound(horizontal
				? (value * state->aspect)
				: (value / state->aspect)));
			const auto clamped = std::clamp(counter, kMinSide, kMaxSide);
			size = horizontal
				? QSize(value, clamped)
				: QSize(clamped, value);
			state->updating = true;
			other->setText(QString::number(clamped));
			state->updating = false;
		} else {
			const auto counter = parseSide(other);
			if (!counter) {
				return;
			}
			size = horizontal
				? QSize(value, counter)
				: QSize(counter, value);
			state->aspect = size.height() / float64(size.width());
		}
		state->preset = int(kScales.size());
		presets->setActiveSectionFast(state->preset);
		setCanvas(size);
	};
	widthField->changes() | rpl::on_next([=] {
		sideChanged(true);
	}, widthField->lifetime());
	heightField->changes() | rpl::on_next([=] {
		sideChanged(false);
	}, heightField->lifetime());
	keepAspect->checkedChanges() | rpl::on_next([=](bool checked) {
		state->keepAspect = checked;
		const auto canvas = state->options.canvas;
		state->aspect = canvas.height() / float64(canvas.width());
	}, keepAspect->lifetime());
	rounded->checkedChanges() | rpl::on_next([=](bool checked) {
		state->options.rounded = checked;
		state->applyOptions();
	}, rounded->lifetime());
	backgrounds->sectionActivated() | rpl::on_next([=](int section) {
		state->options.background.kind = BackgroundKind(section);
		state->applyOptions();
	}, backgrounds->lifetime());
	const auto pickColor = [=](bool first) {
		auto &target = first
			? state->options.background.first
			: state->options.background.second;
		show->showBox(Box(
			ColorPickerBox,
			Lower(first ? u"From color"_q : u"To color"_q),
			target,
			crl::guard(box, [=](QColor color) {
				(first
					? state->options.background.first
					: state->options.background.second) = color;
				state->applyOptions();
			})));
	};
	firstSwatch->setClickedCallback([=] {
		pickColor(true);
	});
	secondSwatch->setClickedCallback([=] {
		pickColor(false);
	});
	linear->checkedChanges() | rpl::on_next([=](bool checked) {
		state->options.background.linear = checked;
		state->applyOptions();
	}, linear->lifetime());
	const auto textToggle = [=](
			not_null<Ui::Checkbox*> checkbox,
			bool TextOptions::*field) {
		checkbox->checkedChanges() | rpl::on_next([=](bool checked) {
			state->options.text.*field = checked;
			state->applyOptions();
		}, checkbox->lifetime());
	};
	textToggle(showTitle, &TextOptions::title);
	textToggle(showNumber, &TextOptions::number);
	textToggle(showSubtitle, &TextOptions::subtitle);
	textToggle(showRarity, &TextOptions::rarity);
	textToggle(showTgsText, &TextOptions::tgs);
	subtitleField->changes() | rpl::on_next([=] {
		if (!state->updating) {
			state->options.text.customSubtitle
				= subtitleField->getLastText().trimmed();
			state->applyOptions();
		}
	}, subtitleField->lifetime());
	const auto nameChanges = [=](
			not_null<Ui::InputField*> field,
			QString TextOptions::*option) {
		field->changes() | rpl::on_next([=] {
			if (!state->updating) {
				state->options.text.*option = field->getLastText().trimmed();
				state->applyOptions();
			}
		}, field->lifetime());
	};
	nameChanges(modelNameField, &TextOptions::customModel);
	nameChanges(backdropNameField, &TextOptions::customBackdrop);
	nameChanges(symbolNameField, &TextOptions::customSymbol);
	pingPong->checkedChanges() | rpl::on_next([=](bool checked) {
		state->motion.pingPong = checked;
		motionChanged();
	}, pingPong->lifetime());
	weighted->checkedChanges() | rpl::on_next([=](bool checked) {
		state->weighted = checked;
	}, weighted->lifetime());
	state->refreshLock = [=] {
		const auto tab = state->tab;
		const auto locked = state->locks[int(tab)];
		const auto hints = (tab == Tab::Model)
			? std::array{
				u"Unlock the model for randomize all"_q,
				u"Lock the model for randomize all"_q,
				u"Random model"_q }
			: (tab == Tab::Backdrop)
			? std::array{
				u"Unlock the backdrop for randomize all"_q,
				u"Lock the backdrop for randomize all"_q,
				u"Random backdrop"_q }
			: (tab == Tab::Symbol)
			? std::array{
				u"Unlock the symbol for randomize all"_q,
				u"Lock the symbol for randomize all"_q,
				u"Random symbol"_q }
			: std::array{
				u"Unlock the collection for randomize all"_q,
				u"Lock the collection for randomize all"_q,
				u"Random collection"_q };
		lock->setIconColorOverride(locked
			? std::make_optional(st::windowActiveTextFg->c)
			: std::nullopt);
		lock->setHint(Lower(hints[locked ? 0 : 1]));
		dice->setHint(Lower(hints[2]));
		lock->setVisible(tab != Tab::Collection);
	};
	lock->setClickedCallback([=] {
		auto &locked = state->locks[int(state->tab)];
		locked = !locked;
		state->refreshLock();
	});
	state->refreshSummaries = [=] {
		for (const auto &refresh : state->summaries) {
			refresh();
		}
	};

	state->syncControls = [=] {
		state->updating = true;
		const auto &o = state->options;
		layouts->setActiveSectionFast(int(o.layout));
		presets->setActiveSectionFast(state->preset);
		widthField->setText(QString::number(o.canvas.width()));
		heightField->setText(QString::number(o.canvas.height()));
		backgrounds->setActiveSectionFast(int(o.background.kind));
		firstSwatch->setColor(o.background.first);
		secondSwatch->setColor(o.background.second);
		linear->setChecked(o.background.linear);
		rounded->setChecked(o.rounded);
		showTitle->setChecked(o.text.title);
		showNumber->setChecked(o.text.number);
		showSubtitle->setChecked(o.text.subtitle);
		showRarity->setChecked(o.text.rarity);
		showTgsText->setChecked(o.text.tgs);
		subtitleField->setText(o.text.customSubtitle);
		modelNameField->setText(o.text.customModel);
		backdropNameField->setText(o.text.customBackdrop);
		symbolNameField->setText(o.text.customSymbol);
		pingPong->setChecked(state->motion.pingPong);
		for (const auto &sync : state->syncers) {
			sync();
		}
		state->updating = false;
	};

	titleField->changes() | rpl::on_next([=] {
		state->updateTexts();
	}, titleField->lifetime());
	numberField->changes() | rpl::on_next([=] {
		state->updateTexts();
	}, numberField->lifetime());

	state->updateFrame = [=] {
		const auto count = state->renderer.framesCount();
		if (count) {
			state->frame = std::clamp(state->frame, 0, count - 1);
		}
		frameLabel->setText(count
			? u"%1 / %2"_q.arg(state->frame + 1).arg(count)
			: QString());
		slider->setValue((count > 1)
			? (state->frame / float64(count - 1))
			: 0.);
		preview->update();
	};
	state->animation.init([=](crl::time now) {
		const auto count = state->renderer.framesCount();
		if (!count) {
			return;
		}
		const auto passed = now - state->started;
		const auto frames = int(passed * state->renderer.frameRate() / 1000.);
		state->frame = (state->startFrame + frames) % count;
		state->updateFrame();
	});
	const auto setPlaying = [=](bool playing) {
		state->playing = playing;
		if (playing && state->renderer.hasModel()) {
			state->startFrame = state->frame;
			state->started = crl::now();
			state->animation.start();
		} else {
			state->animation.stop();
		}
	};
	play->setClickedCallback([=] {
		setPlaying(!state->playing.current());
	});
	const auto seek = [=](float64 value) {
		const auto count = state->renderer.framesCount();
		if (!count) {
			return;
		}
		setPlaying(false);
		state->frame = std::clamp(
			int(base::SafeRound(value * (count - 1))),
			0,
			count - 1);
		state->updateFrame();
	};
	slider->setChangeProgressCallback(seek);
	slider->setChangeFinishedCallback(seek);

	preview->paintRequest() | rpl::on_next([=] {
		auto p = QPainter(preview);
		auto &renderer = state->renderer;
		renderer.paint(p, preview->size(), state->frame);
		const auto text = !state->status.isEmpty()
			? state->status
			: (!renderer.hasColors() || renderer.hasModel())
			? QString()
			: state->modelFailed
			? Lower(u"Couldn't load the model."_q)
			: Lower(u"Loading\u2026"_q);
		if (text.isEmpty()) {
			return;
		}
		p.setFont(st::normalFont->f);
		p.setPen(renderer.hasColors() && state->status.isEmpty()
			? renderer.colors().text
			: st::windowSubTextFg->c);
		p.drawText(
			preview->rect(),
			Qt::AlignCenter | Qt::TextWordWrap,
			text);
	}, preview->lifetime());

	state->selectBackdrop = [=](int index) {
		if (index < 0 || index >= int(state->parts.backdrops.size())) {
			return;
		}
		state->backdrop = index;
		state->renderer.setColors(state->parts.backdrops[index].colors);
		state->updateTexts();
	};
	state->selectModel = [=](int index) {
		if (index < 0 || index >= int(state->parts.models.size())) {
			return;
		}
		state->model = index;
		state->modelFailed = false;
		state->renderer.setModel(QByteArray());
		state->animation.stop();
		state->frame = 0;
		state->updateTexts();
		state->updateFrame();
		const auto request = ++state->modelRequest;
		RequestModel(
			state->gift,
			state->parts.models[index],
			crl::guard(box, [=](QByteArray json) {
				if (request != state->modelRequest) {
					return;
				}
				state->renderer.setModel(json);
				state->modelFailed = !state->renderer.hasModel();
				state->frame = 0;
				setPlaying(state->playing.current());
				state->updateFrame();
				state->syncControls();
			}),
			crl::guard(box, [=] {
				if (request == state->modelRequest) {
					state->modelFailed = true;
					preview->update();
				}
			}));
	};
	state->selectSymbol = [=](int index) {
		if (index < 0 || index >= int(state->parts.symbols.size())) {
			return;
		}
		state->symbol = index;
		state->renderer.setSymbol(QByteArray());
		state->updateTexts();
		const auto request = ++state->symbolRequest;
		RequestSymbol(
			state->gift,
			state->parts.symbols[index],
			crl::guard(box, [=](QByteArray json) {
				if (request == state->symbolRequest) {
					state->renderer.setSymbol(json);
					preview->update();
				}
			}),
			crl::guard(box, [=] {
				if (request == state->symbolRequest) {
					state->toast(Lower(u"Couldn't load this symbol."_q));
				}
			}));
	};
	state->applyPending = [=] {
		auto pending = base::take(state->pending);
		if (!pending.active) {
			return;
		}
		const auto &parts = state->parts;
		const auto name = [](const auto &item) {
			return item.name;
		};
		auto missing = QStringList();
		const auto pick = [&](
				int index,
				const QString &wanted,
				const QString &kind,
				Fn<void(int)> select) {
			if (index >= 0) {
				select(index);
			} else if (!wanted.isEmpty()) {
				missing.push_back(Lower(kind) + u" \u201C"_q
					+ wanted + u"\u201D"_q);
			}
		};
		const auto model = FindModel(parts.models, pending.model);
		const auto customMissing = (model < 0)
			&& IsCustomModel(pending.model);
		if (!customMissing) {
			pick(
				(model >= 0)
					? model
					: MatchName(parts.models, pending.model, name),
				pending.model,
				u"model"_q,
				state->selectModel);
		}
		pick(
			MatchName(parts.backdrops, pending.backdrop, name),
			pending.backdrop,
			u"backdrop"_q,
			state->selectBackdrop);
		pick(
			MatchName(parts.symbols, pending.symbol, name),
			pending.symbol,
			u"symbol"_q,
			state->selectSymbol);
		if (!pending.title.isEmpty() && !IsLegacyTitle(pending.title)) {
			titleField->setText(pending.title);
		}
		numberField->setText(pending.number);
		state->updateTexts();
		state->refreshList(true);
		if (customMissing) {
			state->toast(Lower(u"Model not found: the code uses a custom "
				".tgs model that isn't loaded on this device."_q));
		} else if (!missing.isEmpty()) {
			state->toast(Lower(u"Couldn't match %1, kept the current one."_q)
				.arg(missing.join(u", "_q)));
		}
	};
	state->selectGift = [=](QString name) {
		state->gift = name;
		state->parts = Parts();
		state->partsReady = false;
		state->model = state->backdrop = state->symbol = -1;
		++state->modelRequest;
		++state->symbolRequest;
		state->renderer.clear();
		state->animation.stop();
		state->frame = 0;
		state->status = Lower(u"Loading\u2026"_q);
		titleField->setText(CollectionTitle(name));
		refreshSource();
		state->updateTexts();
		state->updateFrame();
		const auto request = ++state->partsRequest;
		const auto random = base::take(state->randomParts);
		RequestParts(name, crl::guard(box, [=](Parts parts) {
			if (request != state->partsRequest) {
				return;
			}
			state->parts = std::move(parts);
			state->partsReady = true;
			state->status = QString();
			const auto pick = [&](const auto &items) {
				return random ? base::RandomIndex(int(items.size())) : 0;
			};
			state->selectBackdrop(pick(state->parts.backdrops));
			state->selectSymbol(pick(state->parts.symbols));
			state->selectModel(random
				? PickIndex(ModelPermilles(state->parts.models), false)
				: DefaultModel(state->parts.models));
			state->refreshList(random);
			state->applyPending();
		}), crl::guard(box, [=] {
			if (request == state->partsRequest) {
				state->pending = Pending();
				state->status = Lower(
					u"Couldn't load this gift from api.changes.tg."_q);
				preview->update();
			}
		}));
		state->refreshList(false);
	};

	state->refreshList = [=](bool scrollToSelected) {
		auto rows = std::vector<PickerRow>();
		const auto query = state->query.trimmed();
		const auto add = [&](
				const QString &name,
				std::optional<int> permille,
				int index) {
			if (query.isEmpty() || name.contains(query, Qt::CaseInsensitive)) {
				rows.push_back({
					.name = name,
					.rarity = permille ? RarityText(*permille) : QString(),
					.rarityColor = permille ? RarityColor(*permille) : QColor(),
					.index = index,
				});
			}
		};
		auto selected = -1;
		const auto &parts = state->parts;
		switch (state->tab) {
		case Tab::Collection: {
			rows = CollectionRows(state->gifts, query);
			const auto current = CollectionBase(state->gift);
			const auto i = ranges::find(state->gifts, current);
			if (i != end(state->gifts)) {
				selected = int(i - begin(state->gifts));
			}
		} break;
		case Tab::Model: {
			for (auto i = 0; i != int(parts.models.size()); ++i) {
				if (!parts.models[i].custom) {
					add(parts.models[i].name, RarityValue(parts.models[i]), i);
				}
			}
			if (!state->partsReady) {
				break;
			}
			const auto header = int(rows.size());
			for (auto i = 0; i != int(parts.models.size()); ++i) {
				if (parts.models[i].custom) {
					add(parts.models[i].name, std::nullopt, i);
				}
			}
			if (query.isEmpty() || int(rows.size()) > header) {
				rows.insert(begin(rows) + header, PickerRow{
					.name = Lower(u"My models"_q),
					.index = -1,
					.header = true,
				});
			}
			if (query.isEmpty()) {
				rows.push_back({
					.name = Lower(u"Load .tgs\u2026"_q),
					.index = kLoadModelIndex,
				});
			}
			selected = state->model;
		} break;
		case Tab::Backdrop:
			for (auto i = 0; i != int(parts.backdrops.size()); ++i) {
				add(parts.backdrops[i].name, parts.backdrops[i].permille, i);
			}
			selected = state->backdrop;
			break;
		case Tab::Symbol:
			for (auto i = 0; i != int(parts.symbols.size()); ++i) {
				add(parts.symbols[i].name, parts.symbols[i].permille, i);
			}
			selected = state->symbol;
			break;
		}
		const auto total = (state->tab == Tab::Collection)
			? int(state->gifts.size())
			: (state->tab == Tab::Model)
			? int(parts.models.size())
			: (state->tab == Tab::Backdrop)
			? int(parts.backdrops.size())
			: int(parts.symbols.size());
		const auto shown = int(ranges::count_if(rows, [](const PickerRow &row) {
			return (row.index >= 0);
		}));
		listInfo->setText((shown == total)
			? Lower(u"%1 in total"_q).arg(total)
			: Lower(u"%1 of %2"_q).arg(shown).arg(total));
		list->setRows(std::move(rows), selected);
		if (scrollToSelected) {
			scroll->scrollToY(
				list->selectedTop() - (scroll->height() - RowHeight()) / 2);
		}
	};
	list->setPreview([=](QPainter &p, QRect rect, int index) {
		const auto &parts = state->parts;
		if (index == kLoadModelIndex) {
			PaintLoadPreview(p, rect);
			return;
		}
		switch (state->tab) {
		case Tab::Collection:
			if (index < int(state->gifts.size())) {
				PaintImagePreview(
					p,
					rect,
					PreviewKind::Gift,
					state->gifts[index],
					QString(),
					list,
					std::nullopt);
			}
			break;
		case Tab::Model:
			if (index < int(parts.models.size())) {
				PaintImagePreview(
					p,
					rect,
					PreviewKind::Model,
					state->gift,
					parts.models[index].key(),
					list,
					std::nullopt);
			}
			break;
		case Tab::Backdrop:
			if (index < int(parts.backdrops.size())) {
				PaintBackdropPreview(p, rect, parts.backdrops[index].colors);
			}
			break;
		case Tab::Symbol:
			if (index < int(parts.symbols.size())) {
				PaintImagePreview(
					p,
					rect,
					PreviewKind::Symbol,
					AssetCollection(state->gift, parts.symbols[index]),
					parts.symbols[index].name,
					list,
					st::windowSubTextFg->c);
			}
			break;
		}
	});
	const auto syncCustom = [=] {
		if (!state->partsReady) {
			return;
		}
		const auto current = (state->model >= 0)
			? state->parts.models[state->model].key()
			: QString();
		SyncCustomModels(state->parts.models);
		const auto index = FindExactModel(state->parts.models, current);
		if (index >= 0) {
			state->model = index;
		} else {
			state->selectModel(DefaultModel(state->parts.models));
		}
		state->refreshList(false);
	};
	const auto loadCustom = [=] {
		FileDialog::GetOpenPath(
			Core::App().getFileDialogParent(),
			Lower(u"Load a .tgs model"_q),
			u"Telegram Sticker (*.tgs);;"_q + FileDialog::AllFilesFilter(),
			crl::guard(box, [=](FileDialog::OpenResult &&result) {
				if (result.paths.isEmpty()) {
					return;
				}
				const auto imported = ImportModel(result.paths.front());
				if (!imported.error.isEmpty()) {
					state->toast(imported.error);
					return;
				}
				syncCustom();
				const auto index = FindExactModel(
					state->parts.models,
					imported.key);
				if (index >= 0) {
					state->selectModel(index);
					state->refreshList(true);
				}
				state->toast(Lower(u"Added to my models."_q));
			}));
	};
	const auto listMenu = box->lifetime().make_state<
		base::unique_qptr<Ui::PopupMenu>>();
	list->contextRequests() | rpl::on_next([=](int index) {
		const auto &models = state->parts.models;
		if (state->tab != Tab::Model
			|| index < 0
			|| index >= int(models.size())
			|| !models[index].custom) {
			return;
		}
		const auto key = models[index].key();
		*listMenu = base::make_unique_q<Ui::PopupMenu>(
			list,
			st::popupMenuWithIcons);
		(*listMenu)->addAction(Lower(u"Remove from my models"_q), [=] {
			RemoveModel(key);
			syncCustom();
			state->toast(Lower(u"Removed from my models."_q));
		}, &st::menuIconDelete);
		(*listMenu)->popup(QCursor::pos());
	}, list->lifetime());
	const auto choose = [=](int index) {
		if (state->tab == Tab::Model && index == kLoadModelIndex) {
			loadCustom();
			return;
		}
		switch (state->tab) {
		case Tab::Collection:
			if (index >= 0
				&& index < int(state->gifts.size())
				&& state->gifts[index] != CollectionBase(state->gift)) {
				state->pending = Pending();
				state->selectGift(state->gifts[index]);
			}
			break;
		case Tab::Model: state->selectModel(index); break;
		case Tab::Backdrop: state->selectBackdrop(index); break;
		case Tab::Symbol: state->selectSymbol(index); break;
		}
		state->refreshList(false);
	};
	list->chosen() | rpl::on_next(choose, list->lifetime());
	search->setQueryChangedCallback([=](const QString &query) {
		state->query = query;
		state->refreshList(false);
		scroll->scrollToY(0);
	});
	search->setSubmittedCallback([=](Qt::KeyboardModifiers) {
		if (const auto first = list->firstIndex(); first >= 0) {
			choose(first);
		}
	});
	search->setCancelledCallback([=] {
		search->clearQuery();
	});
	tabs->sectionActivated() | rpl::on_next([=](int section) {
		state->tab = Tab(section);
		search->clearQuery();
		state->query = QString();
		state->refreshLock();
		state->refreshList(true);
	}, tabs->lifetime());
	lock->hide();

	const auto permilles = [](const auto &items) {
		auto result = std::vector<int>();
		result.reserve(items.size());
		for (const auto &item : items) {
			result.push_back(item.permille);
		}
		return result;
	};
	const auto roll = [=](Tab tab) {
		const auto &parts = state->parts;
		const auto weighted = state->weighted;
		switch (tab) {
		case Tab::Collection: {
			const auto current = CollectionBase(state->gift);
			auto candidates = std::vector<QString>();
			for (const auto &gift : state->gifts) {
				if (gift != current && !IsVirtualCollection(gift)) {
					candidates.push_back(gift);
				}
			}
			if (!candidates.empty()) {
				state->pending = Pending();
				state->selectGift(candidates[
					base::RandomIndex(int(candidates.size()))]);
			}
		} break;
		case Tab::Model:
			state->selectModel(
				PickIndex(ModelPermilles(parts.models), weighted));
			break;
		case Tab::Backdrop:
			state->selectBackdrop(
				PickIndex(permilles(parts.backdrops), weighted));
			break;
		case Tab::Symbol:
			state->selectSymbol(PickIndex(permilles(parts.symbols), weighted));
			break;
		}
		state->refreshList(true);
	};
	const auto randomizeAll = [=] {
		if (!state->partsReady) {
			state->toast(Lower(u"The parts are still loading."_q));
			return;
		}
		auto rolled = 0;
		for (const auto tab : { Tab::Model, Tab::Backdrop, Tab::Symbol }) {
			if (!state->locks[int(tab)]) {
				roll(tab);
				++rolled;
			}
		}
		if (!rolled) {
			state->toast(Lower(u"Everything is locked."_q));
		}
	};
	dice->setClickedCallback([=] {
		if (state->tab == Tab::Collection || state->partsReady) {
			roll(state->tab);
		}
	});
	randomize->setClickedCallback(randomizeAll);
	Shortcuts::Requests(
	) | rpl::on_next([=](not_null<Shortcuts::Request*> request) {
		using Command = Shortcuts::Command;
		if (!box->isVisible() || !box->window()->isActiveWindow()) {
			return;
		}
		const auto ours = request->check(Command::ReadChat, kShortcutPriority)
			|| request->check(Command::RecordVoice, kShortcutPriority);
		ours && request->handle([=] {
			randomizeAll();
			return true;
		});
	}, box->lifetime());

	const auto currentCombo = [=] {
		const auto texts = state->renderer.texts();
		return Combo{
			.collection = state->gift,
			.model = (state->model >= 0)
				? state->parts.models[state->model].key()
				: QString(),
			.backdrop = texts.backdrop,
			.symbol = texts.symbol,
			.title = titleField->getLastText().trimmed(),
			.number = numberField->getLastText().trimmed(),
			.options = state->options,
			.motion = state->motion,
		};
	};
	state->remember = [=] {
		if (!state->gift.isEmpty()) {
			AddHistory(currentCombo());
		}
	};
	const auto selectCollection = [=](const QString &collection) {
		if (collection == state->gift && state->partsReady) {
			state->applyPending();
		} else {
			state->selectGift(collection);
		}
	};
	const auto resolveCollection = [=](const QString &collection) {
		if (IsRegularGift(collection)) {
			return ranges::contains(state->gifts, CollectionBase(collection))
				? collection
				: QString();
		}
		const auto same = [](const QString &name) {
			return name;
		};
		const auto index = MatchName(state->gifts, collection, same);
		return (index >= 0) ? state->gifts[index] : QString();
	};
	const auto applyCombo = [=](const Combo &combo) {
		const auto collection = resolveCollection(combo.collection);
		if (collection.isEmpty()) {
			state->toast(Lower(u"Couldn't find the \u201C%1\u201D "
				"collection on api.changes.tg."_q).arg(combo.collection));
			return;
		}
		state->options = combo.options;
		if (state->options.canvas.isEmpty()) {
			state->options.canvas = DefaultCanvas(
				state->options.layout,
				kScales[kDefaultScale]);
		}
		state->preset = int(kScales.size());
		state->aspect = state->options.canvas.height()
			/ float64(state->options.canvas.width());
		state->motion = combo.motion;
		state->renderer.setMotion(state->motion);
		state->syncControls();
		state->applyOptions();
		state->pending = Pending{
			.model = combo.model,
			.backdrop = combo.backdrop,
			.symbol = combo.symbol,
			.title = combo.title,
			.number = combo.number,
			.active = true,
		};
		selectCollection(collection);
	};

	state->roll = SetupRoll(rollWrap->entity(), {
		.controller = controller,
		.collection = [=] { return state->gift; },
		.open = [=](Combo combo) {
			modes->setActiveSection(0);
			const auto collection = resolveCollection(combo.collection);
			if (collection.isEmpty()) {
				return;
			}
			state->pending = Pending{
				.model = combo.model,
				.backdrop = combo.backdrop,
				.symbol = combo.symbol,
				.title = combo.title,
				.number = combo.number,
				.active = true,
			};
			selectCollection(collection);
		},
		.width = previewWidth,
	});
	const auto openGrid = [=] {
		const auto weak = base::make_weak(box);
		ShowGiftGrid(controller, [=]() -> std::optional<Combo> {
			if (!weak || state->gift.isEmpty()) {
				return std::nullopt;
			}
			return currentCombo();
		});
	};
	modes->sectionActivated() | rpl::on_next([=](int section) {
		if (section == 2) {
			crl::on_main(box, [=] {
				modes->setActiveSectionFast(state->rollMode ? 1 : 0);
			});
			openGrid();
			return;
		} else if ((section == 1) == state->rollMode) {
			return;
		}
		state->rollMode = (section == 1);
		studioWrap->toggle(!state->rollMode, anim::type::instant);
		rollWrap->toggle(state->rollMode, anim::type::instant);
		if (state->rollMode) {
			tabs->setActiveSection(int(Tab::Collection));
		}
		rightScroll->scrollToY(0);
	}, modes->lifetime());
	base::install_event_filter(box, qApp, [=](not_null<QEvent*> e) {
		using Result = base::EventFilterResult;
		if (e->type() != QEvent::KeyPress
			|| !state->rollMode
			|| !box->isVisible()
			|| !box->window()->isActiveWindow()) {
			return Result::Continue;
		}
		const auto key = static_cast<QKeyEvent*>(e.get());
		const auto code = key->key();
		if ((code != Qt::Key_Space
				&& code != Qt::Key_Return
				&& code != Qt::Key_Enter)
			|| (key->modifiers()
				& ~(Qt::KeypadModifier | Qt::ShiftModifier))) {
			return Result::Continue;
		}
		const auto focused = QApplication::focusWidget();
		if (qobject_cast<QTextEdit*>(focused)
			|| qobject_cast<QLineEdit*>(focused)) {
			return Result::Continue;
		}
		state->roll();
		return Result::Cancel;
	});

	const auto findCollection = [=](
			const Data::UniqueGift &gift,
			const QString &slug,
			Fn<void(QString)> done) {
		const auto same = [](const QString &name) {
			return name;
		};
		if (const auto index = MatchName(state->gifts, gift.title, same)
			; index >= 0) {
			done(state->gifts[index]);
			return;
		}
		const auto prefix = slug.left(slug.lastIndexOf('-'));
		if (const auto index = MatchName(state->gifts, prefix, same)
			; index >= 0) {
			done(state->gifts[index]);
			return;
		}
		const auto id = gift.initialGiftId;
		RequestIds(crl::guard(box, [=](base::flat_map<uint64, QString> ids) {
			const auto i = ids.find(id);
			const auto index = (i != end(ids))
				? MatchName(state->gifts, i->second, same)
				: -1;
			done((index >= 0) ? state->gifts[index] : QString());
		}), crl::guard(box, [=] {
			done(QString());
		}));
	};
	const auto applyGift = [=](Data::UniqueGift gift, QString slug) {
		findCollection(gift, slug, [=](QString collection) {
			if (collection.isEmpty()) {
				state->toast(Lower(u"Couldn't find the \u201C%1\u201D "
					"collection on api.changes.tg."_q).arg(gift.title));
				return;
			}
			state->pending = Pending{
				.model = gift.model.name,
				.backdrop = gift.backdrop.name,
				.symbol = gift.pattern.name,
				.title = gift.title,
				.number = gift.number
					? QString::number(gift.number)
					: QString(),
				.active = true,
			};
			selectCollection(collection);
		});
	};
	const auto loadLink = [=](const QString &text) {
		if (const auto combo = ParseComboCode(text)) {
			if (state->gifts.empty()) {
				state->toast(Lower(u"The collections are still loading."_q));
			} else {
				applyCombo(*combo);
			}
			return true;
		}
		const auto slug = ParseSlug(text);
		if (slug.isEmpty()) {
			linkField->showError();
			state->toast(Lower(
				u"That's not a collectible gift link or a studio code."_q));
			return false;
		} else if (state->gifts.empty()) {
			state->toast(Lower(u"The collections are still loading."_q));
			return true;
		}
		session->api().request(base::take(state->linkRequest)).cancel();
		state->linkRequest = session->api().request(
			MTPpayments_GetUniqueStarGift(MTP_string(slug))
		).done(crl::guard(box, [=](const MTPpayments_UniqueStarGift &result) {
			state->linkRequest = 0;
			const auto &data = result.data();
			session->data().processUsers(data.vusers());
			const auto gift = Api::FromTL(session, data.vgift());
			if (!gift || !gift->unique) {
				state->toast(Lower(u"That gift isn't a collectible."_q));
				return;
			}
			applyGift(*gift->unique, slug);
		})).fail(crl::guard(box, [=](const MTP::Error &error) {
			state->linkRequest = 0;
			state->toast(Lower(u"Couldn't load the gift: %1"_q)
				.arg(error.type()));
		})).send();
		return true;
	};
	const auto submitLink = [=] {
		loadLink(linkField->getLastText());
	};
	linkButton->setClickedCallback(submitLink);
	linkField->submits() | rpl::on_next([=](Qt::KeyboardModifiers) {
		submitLink();
	}, linkField->lifetime());
	const auto paste = new QShortcut(QKeySequence::Paste, box.get());
	paste->setContext(Qt::WidgetWithChildrenShortcut);
	QObject::connect(paste, &QShortcut::activated, box.get(), [=] {
		const auto focused = QApplication::focusWidget();
		const auto inside = [&](not_null<QWidget*> widget) {
			return focused
				&& (focused == widget.get() || widget->isAncestorOf(focused));
		};
		const auto text = QGuiApplication::clipboard()->text();
		const auto plain = inside(titleField)
			|| inside(numberField)
			|| inside(subtitleField)
			|| inside(modelNameField)
			|| inside(backdropNameField)
			|| inside(symbolNameField)
			|| inside(widthField)
			|| inside(heightField);
		const auto ours = !ParseSlug(text).isEmpty()
			|| ParseComboCode(text).has_value();
		if (!plain && ours) {
			linkField->setText(text.trimmed());
			loadLink(text);
		} else if (const auto edit = qobject_cast<QTextEdit*>(focused)) {
			edit->paste();
		} else if (const auto line = qobject_cast<QLineEdit*>(focused)) {
			line->paste();
		}
	});

	const auto ready = [=](bool symbol) {
		const auto &renderer = state->renderer;
		if (renderer.hasColors()
			&& renderer.hasModel()
			&& (!symbol
				|| renderer.hasSymbol()
				|| state->options.layout == LayoutKind::Sticker)) {
			return true;
		}
		state->toast(Lower(u"The parts are still loading."_q));
		return false;
	};
	const auto initialPath = [=](const QString &extension) {
		const auto model = (state->model >= 0)
			? state->parts.models[state->model].name
			: QString();
		return filedialogDefaultName(
			FilePrefix(CollectionTitle(state->gift), model),
			extension);
	};
	const auto writeFile = [](const QString &path, const QByteArray &bytes) {
		auto file = QFile(path);
		return file.open(QIODevice::WriteOnly)
			&& (file.write(bytes) == bytes.size());
	};
	const auto saveBytes = [=](
			QByteArray bytes,
			const QString &format,
			const QString &filter,
			const QString &extension) {
		FileDialog::GetWritePath(
			Core::App().getFileDialogParent(),
			Lower(u"Save %1"_q).arg(LowerOnly(format)),
			filter + u";;"_q + FileDialog::AllFilesFilter(),
			initialPath(extension),
			crl::guard(box, [=](const QString &path) {
				if (path.isEmpty()) {
					return;
				}
				const auto ok = writeFile(path, bytes);
				state->toast(ok
					? Lower(u"Saved."_q)
					: Lower(u"Couldn't save the file."_q));
				if (ok) {
					state->remember();
				}
			}));
	};
	const auto transparent = [=] {
		const auto &o = state->options;
		return o.rounded
			|| o.layout != LayoutKind::Cover
			|| o.background.kind == BackgroundKind::Transparent;
	};
	const auto stillImage = [=] {
		auto image = state->renderer.render(state->frame);
		return transparent()
			? image
			: image.convertToFormat(QImage::Format_RGB32);
	};
	const auto pngBytes = [](const QImage &image) {
		auto bytes = QByteArray();
		auto buffer = QBuffer(&bytes);
		buffer.open(QIODevice::WriteOnly);
		image.save(&buffer, "PNG");
		return bytes;
	};
	const auto buildTgs = [=](bool fit) {
		const auto model = state->renderer.modelJson();
		const auto symbol = state->renderer.symbolJson();
		const auto colors = state->renderer.colors();
		const auto options = state->options;
		const auto texts = state->renderer.texts();
		const auto motion = state->motion;
		return fit
			? FitTgs(
				model,
				symbol,
				colors,
				options,
				texts,
				motion,
				kTgsStickerLimit)
			: BuildTgs(model, symbol, colors, options, texts, motion);
	};
	const auto stickerProblem = [](const Tgs &tgs) {
		return tgs.report.errors.isEmpty()
			? QString()
			: Lower(u"It can't be a sticker: %1."_q).arg(
				tgs.report.errors.join(u", "_q));
	};
	const auto showTgsReport = [=](const Tgs &tgs) {
		const auto &bytes = tgs.bytes;
		const auto kb = QString::number(bytes.size() / 1024., 'f', 1);
		auto lines = QStringList();
		lines.push_back(tgs.report.errors.isEmpty()
			? Lower(u"TGS: %1 KB, passes Telegram's sticker checks."_q)
				.arg(kb)
			: Lower(u"TGS: %1 KB, can't be a sticker: %2."_q)
				.arg(kb)
				.arg(tgs.report.errors.join(u", "_q)));
		if (!tgs.report.warnings.isEmpty()) {
			lines.push_back(Lower(u"Not allowed in stickers: %1."_q)
				.arg(tgs.report.warnings.join(u", "_q)));
		}
		if (!tgs.fixes.isEmpty()) {
			lines.push_back(Lower(u"Fixes applied: %1."_q)
				.arg(tgs.fixes.join(u", "_q)));
		}
		auto text = TextWithEntities{ lines.join('\n') };
		if (bytes.size() > kTgsStickerLimit) {
			text.append(' ').append(Ui::Text::Link(Lower(u"Fit to 64 KB"_q)));
		}
		tgsInfo->setMarkedText(text);
		tgsWrap->show(anim::type::instant);
	};
	tgsInfo->setClickHandlerFilter([=](const auto &...) {
		if (!ready(true)) {
			return false;
		}
		const auto tgs = buildTgs(true);
		if (tgs.bytes.isEmpty()) {
			state->toast(tgs.error);
			return false;
		}
		showTgsReport(tgs);
		saveBytes(
			tgs.bytes,
			u"TGS"_q,
			u"Telegram Sticker (*.tgs)"_q,
			u".tgs"_q);
		return false;
	});
	const auto stickerTooLong = [=] {
		const auto rate = state->renderer.frameRate();
		const auto frames = state->renderer.framesCount();
		return (rate > 0.) && (frames * 1000. / rate > kStickerDuration + 1);
	};
	const auto runAnimation = [=](
			QString format,
			QSize size,
			bool rounded,
			float64 fps,
			Fn<QByteArray(Animation, Fn<bool()>, bool&)> encode,
			Fn<void(QByteArray)> done) {
		if (state->busy) {
			state->toast(Lower(u"Still rendering the previous file."_q));
			return;
		}
		auto animation = state->renderer.prepareAnimation(
			size,
			rounded,
			fps);
		if (animation.base.isNull()) {
			return;
		}
		state->busy = true;
		state->toast(Lower(u"Rendering the %1\u2026"_q).arg(format));
		const auto alive = state->alive;
		crl::async([=, animation = std::move(animation)] {
			const auto check = [=] {
				return alive->load();
			};
			auto verified = true;
			auto bytes = encode(animation, check, verified);
			crl::on_main([=] {
				if (!alive->load()) {
					return;
				}
				state->busy = false;
				if (bytes.isEmpty()) {
					state->toast(
						Lower(u"Couldn't render the %1."_q).arg(format));
				} else if (!verified) {
					state->toast(Lower(u"The %1 failed the self-check, "
						"nothing was saved."_q).arg(format));
				} else {
					done(bytes);
				}
			});
		});
	};
	const auto saveVideo = [=](QString format, QSize size) {
		const auto extension = '.' + format.toLower();
		const auto filter = (format == u"MP4"_q)
			? u"MP4 Video (*.mp4)"_q
			: (format == u"GIF"_q)
			? u"GIF Image (*.gif)"_q
			: u"WebM Video (*.webm)"_q;
		return [=](QByteArray bytes) {
			saveBytes(
				bytes,
				format + u" (%1 \u00D7 %2)"_q
					.arg(size.width())
					.arg(size.height()),
				filter,
				extension);
		};
	};
	const auto modelFps = [=] {
		return state->renderer.frameRate();
	};
	const auto gifFps = [=] {
		const auto rate = modelFps();
		return (rate > 50.) ? (rate / 2.) : rate;
	};
	const auto sweepRun = [=](SweepKind kind, SweepOutput output) {
		if (!ready(false)) {
			return;
		}
		const auto start = [=](QString target) {
			if (target.isEmpty()) {
				return;
			}
			auto source = SweepSource{
				.collection = state->gift,
				.parts = state->parts,
				.model = state->model,
				.backdrop = state->backdrop,
				.symbol = state->symbol,
				.modelJson = state->renderer.modelJson(),
				.symbolJson = state->renderer.symbolJson(),
				.texts = state->renderer.texts(),
				.options = state->options,
				.motion = state->motion,
				.frame = state->frame,
			};
			state->sweep = std::make_unique<Sweep>(
				std::move(source),
				kind,
				output,
				target);
			const auto total = state->sweep->total();
			const auto progress = std::make_shared<
				base::weak_ptr<Ui::Toast::Instance>>();
			const auto cancelText = Ui::Text::Link(Lower(u"Cancel"_q));
			const auto updateToast = [=](int done) {
				if (const auto strong = progress->get()) {
					strong->hideAnimated();
				}
				auto text = TextWithEntities{ Lower(u"Sweep: %1 of %2. "_q)
					.arg(done)
					.arg(total) };
				text.append(cancelText);
				*progress = ShowTeleToast(show, {
					.text = std::move(text),
					.filter = crl::guard(box, [=](const auto &...) {
						state->sweep = nullptr;
						state->toast(Lower(u"Sweep cancelled."_q));
						return false;
					}),
					.duration = crl::time(60 * 1000),
				});
			};
			updateToast(0);
			state->sweep->start(crl::guard(box, [=](int done, int) {
				updateToast(done);
			}), crl::guard(box, [=](bool ok, QString text) {
				if (const auto strong = progress->get()) {
					strong->hideAnimated();
				}
				state->toast(text);
				crl::on_main(box, [=] {
					state->sweep = nullptr;
				});
			}));
		};
		if (output == SweepOutput::Folder) {
			FileDialog::GetFolder(
				Core::App().getFileDialogParent(),
				Lower(u"Choose a folder"_q),
				QString(),
				crl::guard(box, start));
		} else {
			FileDialog::GetWritePath(
				Core::App().getFileDialogParent(),
				Lower(u"Save sheet"_q),
				u"PNG Image (*.png);;"_q + FileDialog::AllFilesFilter(),
				initialPath(u".png"_q),
				crl::guard(box, start));
		}
	};
	const auto addToSet = [=](bool video) {
		if (!ready(!video)) {
			return;
		} else if (video && stickerTooLong()) {
			state->toast(Lower(u"Stickers can be up to 3 seconds long: "
				"raise the speed or shorten the frame range."_q));
			return;
		}
		const auto emoji = QString::fromUtf8("\xF0\x9F\x8E\x81");
		if (!video) {
			auto tgs = buildTgs(false);
			if (!tgs.bytes.isEmpty() && tgs.bytes.size() > kTgsStickerLimit) {
				tgs = buildTgs(true);
			}
			if (tgs.bytes.isEmpty()) {
				state->toast(tgs.error);
				return;
			}
			showTgsReport(tgs);
			if (const auto problem = stickerProblem(tgs); !problem.isEmpty()) {
				state->toast(problem);
				return;
			}
			const auto rate = modelFps();
			const auto duration = std::min(
				crl::time(base::SafeRound(
					state->renderer.framesCount() * 1000. / rate)),
				kStickerDuration);
			ShowAddToStickerSet(
				show,
				tgs.bytes,
				StickerKind::Tgs,
				duration,
				emoji);
			state->remember();
			return;
		}
		const auto size = StickerSize(state->options.canvas);
		const auto duration = std::min(
			crl::time(base::SafeRound(
				state->renderer.framesCount() * 1000. / modelFps())),
			kStickerDuration);
		runAnimation(
			u"WebM"_q,
			size,
			state->options.rounded,
			kStickerFps,
			[](Animation animation, Fn<bool()> alive, bool &verified) {
				return EncodeWebm(std::move(animation), true, alive);
			},
			[=](QByteArray bytes) {
				ShowAddToStickerSet(
					show,
					bytes,
					StickerKind::Webm,
					duration,
					emoji);
				state->remember();
			});
	};

	fillExports({
		{ u"Save PNG"_q, [=] {
			if (!ready(false)) {
				return;
			}
			const auto bytes = pngBytes(stillImage());
			if (bytes.isEmpty()) {
				state->toast(Lower(u"Couldn't render the PNG."_q));
				return;
			}
			saveBytes(bytes, u"PNG"_q, u"PNG Image (*.png)"_q, u".png"_q);
		} },
		{ u"Copy PNG"_q, [=] {
			if (!ready(false)) {
				return;
			}
			auto image = stillImage();
			if (image.isNull()) {
				return;
			}
			auto mime = std::make_unique<QMimeData>();
			mime->setData(u"image/png"_q, pngBytes(image));
			mime->setImageData(std::move(image));
			QGuiApplication::clipboard()->setMimeData(mime.release());
			state->toast(Lower(u"Copied to clipboard."_q));
			state->remember();
		} },
		{ u"Save GIF"_q, [=] {
			if (!ready(false)) {
				return;
			}
			const auto size = state->options.canvas;
			runAnimation(
				u"GIF"_q,
				size,
				state->options.rounded,
				gifFps(),
				[](Animation animation, Fn<bool()> alive, bool &verified) {
					const auto gif = EncodeGif(animation, alive);
					verified = gif.bytes.isEmpty() || VerifyGif(gif);
					return gif.bytes;
				},
				saveVideo(u"GIF"_q, size));
		} },
		{ u"Save MP4"_q, [=] {
			if (!ready(false)) {
				return;
			} else if (!VideoFormatAvailable(VideoFormat::Mp4)) {
				state->toast(Lower(u"This build has no H.264 encoder."_q));
				return;
			}
			const auto size = Mp4Size(state->options.canvas);
			runAnimation(
				u"MP4"_q,
				size,
				false,
				modelFps(),
				[](Animation animation, Fn<bool()> alive, bool &verified) {
					return EncodeMp4(animation, alive);
				},
				saveVideo(u"MP4"_q, size));
		} },
		{ u"Save WebM"_q, [=] {
			if (!ready(false)) {
				return;
			} else if (!VideoFormatAvailable(VideoFormat::Webm)) {
				state->toast(Lower(u"This build has no VP9 encoder."_q));
				return;
			}
			const auto sticker = (state->options.layout
				== LayoutKind::Sticker);
			const auto size = sticker
				? StickerSize(state->options.canvas)
				: Mp4Size(state->options.canvas);
			runAnimation(
				u"WebM"_q,
				size,
				state->options.rounded,
				sticker ? kStickerFps : modelFps(),
				[=](Animation animation, Fn<bool()> alive, bool &verified) {
					return EncodeWebm(std::move(animation), sticker, alive);
				},
				saveVideo(u"WebM"_q, size));
		} },
		{ u"Save TGS"_q, [=] {
			if (!ready(true)) {
				return;
			}
			const auto tgs = buildTgs(false);
			if (tgs.bytes.isEmpty()) {
				state->toast(tgs.error);
				return;
			}
			showTgsReport(tgs);
			saveBytes(
				tgs.bytes,
				u"TGS"_q,
				u"Telegram Sticker (*.tgs)"_q,
				u".tgs"_q);
		} },
	});
	const auto sourceMenu = box->lifetime().make_state<
		base::unique_qptr<Ui::PopupMenu>>();
	sourceLabel->setClickHandlerFilter([=](const auto &...) {
		if (!IsRegularGift(state->gift)) {
			return false;
		}
		*sourceMenu = base::make_unique_q<Ui::PopupMenu>(
			sourceLabel,
			st::popupMenuWithIcons);
		const auto menu = sourceMenu->get();
		const auto choose = [=](const QString &source) {
			const auto key = RegularCollection(state->gift, source);
			if (key == state->gift) {
				return;
			}
			state->pending = Pending{
				.model = (state->model >= 0)
					? state->parts.models[state->model].key()
					: QString(),
				.backdrop = (state->backdrop >= 0)
					? state->parts.backdrops[state->backdrop].name
					: QString(),
				.title = titleField->getLastText().trimmed(),
				.number = numberField->getLastText().trimmed(),
				.active = true,
			};
			state->selectGift(key);
		};
		menu->addAction(Lower(u"Every collection"_q), [=] {
			choose(QString());
		});
		menu->addSeparator();
		for (const auto &gift : state->gifts) {
			if (!IsVirtualCollection(gift)) {
				menu->addAction(gift, [=] {
					choose(gift);
				});
			}
		}
		menu->popup(QCursor::pos());
		return false;
	});
	const auto moreMenu = box->lifetime().make_state<
		base::unique_qptr<Ui::PopupMenu>>();
	more->setClickedCallback([=] {
		*moreMenu = base::make_unique_q<Ui::PopupMenu>(
			more,
			st::popupMenuWithIcons);
		const auto menu = moreMenu->get();
		menu->addAction(Lower(u"Add to sticker set as TGS"_q), [=] {
			addToSet(false);
		}, &st::menuIconStickerAdd);
		menu->addAction(Lower(u"Add to sticker set as WebM"_q), [=] {
			addToSet(true);
		}, &st::menuIconStickerAdd);
		menu->addSeparator();
		menu->addAction(Lower(u"Sweep\u2026"_q), [=] {
			if (state->sweep) {
				state->toast(Lower(u"A sweep is already running."_q));
				return;
			}
			show->showBox(Box(SweepBox, sweepRun));
		}, &st::menuIconPhoto);
		menu->addSeparator();
		menu->addAction(Lower(u"Copy studio code"_q), [=] {
			if (state->gift.isEmpty()) {
				return;
			}
			const auto code = ComboCode(currentCombo());
			QGuiApplication::clipboard()->setText(code);
			ShowCopiedToast(show, Lower(u"Studio code copied: paste it "
				"into the gift link field."_q), { code });
		}, &st::menuIconCopy);
		menu->addAction(Lower(u"Save to favorites"_q), [=] {
			if (state->gift.isEmpty()) {
				return;
			}
			const auto combo = currentCombo();
			show->showBox(Box(
				ChooseNameBox,
				Lower(u"Save to favorites"_q),
				ComboLabel(combo),
				[=](QString name) {
					AddFavorite({ .name = name, .combo = combo });
					state->toast(Lower(u"Saved to favorites."_q));
				}));
		}, &st::menuIconFave);
		menu->addAction(Lower(u"Favorites and history"_q), [=] {
			show->showBox(Box(FavoritesBox, [=](Combo combo) {
				applyCombo(combo);
			}));
		}, &st::menuIconArchive);
		menu->addAction(Lower(u"Gift grid"_q), openGrid, &st::menuIconPhotoSet);
		menu->setForcedOrigin(Ui::PanelAnimation::Origin::TopRight);
		menu->popup(more->mapToGlobal(QPoint(
			more->width(),
			more->height())));
	});

	state->relayout = [=] {
		const auto width = body->width();
		if (width <= 0) {
			return;
		}
		const auto right = column + padding;
		root->resizeToWidth(previewWidth);

		tabs->resizeToWidth(column);
		tabs->moveToLeft(0, 0);
		search->resizeToWidth(column);
		search->moveToLeft(0, tabs->height());
		const auto controlsTop = tabs->height() + search->height();
		const auto controls = dice->height();
		dice->moveToLeft(column - dice->width(), controlsTop);
		lock->moveToLeft(column - dice->width() - lock->width(), controlsTop);
		const auto infoRight = column - dice->width() - lock->width();
		listInfo->resizeToWidth(std::max(infoRight - padding - skip, 1));
		listInfo->moveToLeft(
			padding,
			controlsTop + (controls - InnerHeight(listInfo)) / 2);
		const auto listTop = controlsTop + controls;
		const auto fieldsWidth = column - 2 * padding;
		const auto halfField = (fieldsWidth - skip) / 2;
		titleField->resizeToWidth(halfField);
		numberField->resizeToWidth(fieldsWidth - skip - halfField);
		linkField->resizeToWidth(fieldsWidth - skip - linkButton->width());
		const auto fields = std::max(
			titleField->height(),
			numberField->height());
		const auto linkHeight = std::max(
			linkField->height(),
			linkButton->height());
		const auto below = skip + fields + skip + linkHeight + skip;

		credit->resizeToNaturalWidth(width - 2 * padding);
		const auto creditHeight = credit->height() + skip;
		const auto minimum = listTop + kListedRows * RowHeight() + below;
		const auto natural = std::max(
			skip + root->height(),
			style::ConvertScale(kPreferredHeight));
		const auto limit = state->maxHeight
			? std::max(state->maxHeight - creditHeight, minimum)
			: natural;
		const auto height = std::clamp(natural, minimum, limit);

		rightScroll->setGeometry(right, skip, width - right, height - skip);
		const auto fieldsTop = height - below + skip;
		titleField->moveToLeft(padding, fieldsTop);
		numberField->moveToLeft(padding + halfField + skip, fieldsTop);
		const auto linkTop = fieldsTop + fields + skip;
		linkField->moveToLeft(
			padding,
			linkTop + linkHeight - linkField->height());
		linkButton->moveToLeft(
			column - padding - linkButton->width(),
			linkTop + (linkHeight - linkButton->height()) / 2);
		scroll->setGeometry(0, listTop, column, height - below - listTop);
		list->resizeToWidth(column);

		credit->moveToLeft((width - credit->width()) / 2, height);
		body->resize(width, height + creditHeight);
		body->update();
	};
	body->widthValue() | rpl::on_next([=] {
		state->relayout();
	}, body->lifetime());
	scroll->heightValue() | rpl::filter(
		rpl::mappers::_1 > 0
	) | rpl::take(1) | rpl::on_next([=] {
		if (!state->gifts.empty()) {
			state->refreshList(true);
		}
	}, scroll->lifetime());
	root->heightValue() | rpl::on_next([=] {
		state->relayout();
	}, panel->lifetime());
	box->getDelegate()->contentHeightMaxValue(
	) | rpl::on_next([=](int height) {
		state->maxHeight = height;
		state->relayout();
	}, body->lifetime());
	body->paintRequest() | rpl::on_next([=] {
		auto p = QPainter(body);
		p.fillRect(
			column,
			0,
			st::lineWidth,
			credit->y(),
			st::shadowFg);
	}, body->lifetime());
	state->syncControls();
	state->applyOptions();
	state->refreshLock();

	box->setFocusCallback([=] {
		search->setInnerFocus();
	});

	state->status = Lower(u"Loading\u2026"_q);
	RequestGifts(crl::guard(box, [=](std::vector<QString> gifts) {
		state->gifts = std::move(gifts);
		const auto slug = base::take(state->initialSlug);
		if (slug.isEmpty()) {
			auto real = std::vector<QString>();
			for (const auto &gift : state->gifts) {
				if (!IsVirtualCollection(gift)) {
					real.push_back(gift);
				}
			}
			const auto &from = real.empty() ? state->gifts : real;
			state->randomParts = true;
			state->selectGift(from[base::RandomIndex(int(from.size()))]);
		} else {
			state->selectGift(state->gifts.front());
		}
		state->refreshList(true);
		if (!slug.isEmpty()) {
			loadLink(slug);
		}
	}), crl::guard(box, [=] {
		state->status = Lower(u"Couldn't load gifts from api.changes.tg."_q);
		preview->update();
	}));
}

} // namespace

void ShowGiftStudio(
		not_null<Window::SessionController*> controller,
		const QString &slug) {
	controller->show(Box(GiftStudioBox, controller, slug));
}

} // namespace Tele
