#include "tele/tele_title_box.h"

#include "base/event_filter.h"
#include "base/options.h"
#include "base/timer.h"
#include "lang/lang_keys.h"
#include "tele/tele_lowercase.h"
#include "tele/tele_file_names.h"
#include "tele/tele_options.h"
#include "tele/tele_title.h"
#include "tele/tele_title_template.h"
#include "ui/layers/generic_box.h"
#include "ui/painter.h"
#include "ui/ui_utility.h"
#include "ui/widgets/buttons.h"
#include "ui/widgets/fields/input_field.h"
#include "ui/widgets/labels.h"
#include "ui/widgets/popup_menu.h"
#include "ui/widgets/tooltip.h"
#include "ui/wrap/slide_wrap.h"
#include "styles/style_basic.h"
#include "styles/style_layers.h"
#include "styles/style_widgets.h"

#include <QtGui/QAbstractTextDocumentLayout>
#include <QtGui/QSyntaxHighlighter>
#include <QtGui/QTextBlock>
#include <QtWidgets/QScrollBar>
#include <QtWidgets/QTextEdit>

namespace Tele {
namespace {

using Variable = TemplateVariable;
using Group = TemplateGroup;

[[nodiscard]] std::vector<Group> Groups(bool window) {
	auto result = std::vector<Group>{
		{ u"App"_q, {
			{ u"build"_q, { QString() } },
			{ u"version"_q, { QString(), u"|short"_q } },
		} },
		{ u"Time"_q, {
			{ u"time"_q, { QString(), u":HH:mm:ss"_q, u":h:mm ap"_q } },
			{ u"date"_q, {
				QString(),
				u":dd MMM"_q,
				u":dd.MM.yyyy"_q,
				u":yyyy-MM-dd"_q,
			} },
			{ u"weekday"_q, {
				QString(),
				u"|short"_q,
				u"|lower"_q,
				u"|short|lower"_q,
			} },
			{ u"day"_q, { QString(), u"|pad:2"_q } },
			{ u"month"_q, {
				QString(),
				u"|short"_q,
				u"|lower"_q,
				u"|short|lower"_q,
			} },
		} },
		{ u"Account"_q, {
			{ u"name"_q, { QString(), u"|short"_q, u"|upper"_q } },
			{ u"username"_q, { QString(), u"|upper"_q } },
			{ u"id"_q, { QString() } },
			{ u"accounts"_q, { QString() } },
		} },
		{ u"Chat"_q, {
			{ u"chat"_q, {
				QString(),
				u"|short"_q,
				u"|max:20"_q,
				u"|max:30"_q,
			} },
			{ u"unread"_q, { QString(), u"|k"_q, u"|default:no"_q } },
			{ u"chat_unread"_q, { QString(), u"|k"_q } },
			{ u"status"_q, {
				QString(),
				u"|short"_q,
				u"|upper"_q,
				u"|default:online"_q,
			} },
		} },
	};
	if (window) {
		result.push_back({ u"Window"_q, { { u"label"_q, { QString() } } } });
	}
	return result;
}

[[nodiscard]] std::vector<QString> Presets(bool window) {
	return window
		? std::vector<QString>{
			QString(),
			u"{label}"_q,
			u"{chat|max:40}[ ({chat_unread|k})] \u2013 tele"_q,
			u"[({unread|k}) ]{name|short} \u2013 tele"_q,
			u"tele #{build} \u00B7 {time:HH:mm}"_q,
		}
		: std::vector<QString>{
			QString(),
			u"tele #{build}"_q,
			u"{time:HH:mm} \u00B7 {weekday|short}"_q,
			u"{name}[ \u00B7 {unread} unread]"_q,
			u"{weekday|short|lower} {day} {month|short|lower} \u00B7 {time}"_q,
			u"[{status} \u00B7 ]{chat|max:30}"_q,
			u"tele {version|short}[ \u00B7 {unread|k}]"_q,
		};
}

[[nodiscard]] std::vector<Group> FileGroups() {
	return {
		{ u"File"_q, {
			{ u"name"_q, { QString(), u"|lower"_q, u"|max:40"_q } },
			{ u"ext"_q, { QString(), u"|upper"_q } },
			{ u"type"_q, { QString(), u"|upper"_q } },
			{ u"size"_q, { QString(), u"|k"_q } },
		} },
		{ u"Message"_q, {
			{ u"date"_q, {
				QString(),
				u":yyyy-MM-dd"_q,
				u":yyyy-MM"_q,
				u":yyyy"_q,
				u":dd.MM.yyyy"_q,
			} },
			{ u"time"_q, { QString(), u":HH-mm"_q, u":h-mm ap"_q } },
			{ u"chat"_q, { QString(), u"|max:30"_q } },
			{ u"sender"_q, { QString(), u"|max:30"_q } },
			{ u"id"_q, { QString() } },
		} },
	};
}

[[nodiscard]] std::vector<QString> FilePresets() {
	return {
		QString(),
		u"{chat}/{name}"_q,
		u"{chat}/{type}/{name}"_q,
		u"{date:yyyy-MM}/{name}"_q,
		u"{date} {time} {name}"_q,
		u"[{sender} - ]{name}"_q,
		u"{type}/{date:yyyy}/{date}_{name}"_q,
	};
}

[[nodiscard]] QString FileTokenValue(const QString &token) {
	auto value = PreviewFileName(token, false);
	if (value.endsWith(u".pdf"_q)) {
		value.chop(4);
	}
	return value;
}

[[nodiscard]] QString MakeToken(const QString &name, const QString &variant) {
	return u"{"_q + name + variant + u"}"_q;
}

[[nodiscard]] QColor SpanColor(Titles::SpanType type) {
	return (type == Titles::SpanType::Invalid)
		? st::boxTextFgError->c
		: st::windowActiveTextFg->c;
}

class Highlighter final : public QSyntaxHighlighter {
public:
	Highlighter(not_null<QTextDocument*> document, Titles::Mode mode);

protected:
	void highlightBlock(const QString &text) override;

private:
	const Titles::Mode _mode = Titles::Mode::Title;

};

Highlighter::Highlighter(
	not_null<QTextDocument*> document,
	Titles::Mode mode)
: QSyntaxHighlighter(document.get())
, _mode(mode) {
}

void Highlighter::highlightBlock(const QString &text) {
	for (const auto &span : Titles::Parse(text, _mode).spans) {
		auto format = QTextCharFormat();
		format.setForeground(SpanColor(span.type));
		setFormat(span.from, span.till - span.from, format);
	}
}

void PaintChips(not_null<QTextEdit*> edit, Titles::Mode mode) {
	const auto document = edit->document();
	const auto layout = document->documentLayout();
	const auto shift = QPoint(
		-edit->horizontalScrollBar()->value(),
		-edit->verticalScrollBar()->value());
	const auto padding = style::ConvertScale(2);
	const auto radius = st::roundRadiusSmall;
	auto p = QPainter(edit->viewport());
	auto hq = PainterHighQualityEnabler(p);
	p.setPen(Qt::NoPen);
	for (auto block = document->begin(); block.isValid(); block = block.next()) {
		const auto lines = block.layout();
		if (!lines) {
			continue;
		}
		const auto origin = layout->blockBoundingRect(block).topLeft()
			+ QPointF(shift);
		const auto count = std::max(lines->lineCount(), 0);
		for (const auto &span : Titles::Parse(block.text(), mode).spans) {
			if (span.type == Titles::SpanType::Bracket) {
				continue;
			}
			auto color = SpanColor(span.type);
			color.setAlpha(40);
			p.setBrush(color);
			for (auto i = 0; i != count; ++i) {
				const auto line = lines->lineAt(i);
				const auto lineFrom = line.textStart();
				const auto lineTill = lineFrom + line.textLength();
				const auto from = std::max(span.from, lineFrom);
				const auto till = std::min(span.till, lineTill);
				if (from >= till) {
					continue;
				}
				const auto left = line.cursorToX(from);
				const auto right = line.cursorToX(till);
				p.drawRoundedRect(
					QRectF(
						origin.x() + left - padding,
						origin.y() + line.y(),
						right - left + 2 * padding,
						line.height()),
					radius,
					radius);
			}
		}
	}
}

class Palette final
	: public Ui::RpWidget
	, public Ui::AbstractTooltipShower {
public:
	Palette(
		QWidget *parent,
		std::vector<Group> groups,
		Fn<QString(const QString &token)> value,
		Fn<void(const QString &token)> insert);

	QString tooltipText() const override;
	QPoint tooltipPos() const override;
	bool tooltipWindowActive() const override;

protected:
	int resizeGetHeight(int newWidth) override;
	void paintEvent(QPaintEvent *e) override;
	void mouseMoveEvent(QMouseEvent *e) override;
	void mousePressEvent(QMouseEvent *e) override;
	void mouseReleaseEvent(QMouseEvent *e) override;
	void contextMenuEvent(QContextMenuEvent *e) override;
	void leaveEventHook(QEvent *e) override;

private:
	struct Chip {
		QString name;
		std::vector<QString> variants;
		int row = 0;
		int width = 0;
		QRect rect;
	};

	[[nodiscard]] int chipAt(QPoint point) const;
	void select(int index);
	void showMenu(int index);

	const style::font &_font;
	const int _height = 0;
	const int _padding = 0;
	const int _skip = 0;
	const int _rowSkip = 0;
	const Fn<QString(const QString &token)> _value;
	const Fn<void(const QString &token)> _insert;
	std::vector<QString> _titles;
	std::vector<int> _titleTops;
	std::vector<Chip> _chips;
	int _captionWidth = 0;
	int _selected = -1;
	int _pressed = -1;
	base::unique_qptr<Ui::PopupMenu> _menu;

};

Palette::Palette(
	QWidget *parent,
	std::vector<Group> groups,
	Fn<QString(const QString &token)> value,
	Fn<void(const QString &token)> insert)
: RpWidget(parent)
, _font(st::normalFont)
, _height(st::normalFont->height + style::ConvertScale(8))
, _padding(style::ConvertScale(10))
, _skip(style::ConvertScale(6))
, _rowSkip(style::ConvertScale(10))
, _value(std::move(value))
, _insert(std::move(insert)) {
	for (auto &group : groups) {
		const auto row = int(_titles.size());
		_titles.push_back(Lower(group.title));
		_captionWidth = std::max(_captionWidth, _font->width(_titles.back()));
		for (auto &variable : group.variables) {
			const auto width = _font->width(variable.name) + 2 * _padding;
			_chips.push_back({
				.name = std::move(variable.name),
				.variants = std::move(variable.variants),
				.row = row,
				.width = width,
			});
		}
	}
	_captionWidth += style::ConvertScale(14);
	_titleTops.resize(_titles.size());
	setMouseTracking(true);
}

int Palette::resizeGetHeight(int newWidth) {
	auto top = 0;
	auto left = _captionWidth;
	auto row = -1;
	for (auto &chip : _chips) {
		if (chip.row != row) {
			if (row >= 0) {
				top += _height + _rowSkip;
			}
			row = chip.row;
			_titleTops[row] = top;
			left = _captionWidth;
		} else if (left + chip.width > newWidth && left > _captionWidth) {
			top += _height + _skip;
			left = _captionWidth;
		}
		chip.rect = QRect(left, top, chip.width, _height);
		left += chip.width + _skip;
	}
	return _chips.empty() ? 0 : (top + _height);
}

void Palette::paintEvent(QPaintEvent *e) {
	auto p = QPainter(this);
	auto hq = PainterHighQualityEnabler(p);
	p.setFont(_font);
	const auto baseline = (_height - _font->height) / 2 + _font->ascent;
	p.setPen(st::windowSubTextFg);
	for (auto i = 0, count = int(_titles.size()); i != count; ++i) {
		p.drawText(0, _titleTops[i] + baseline, _titles[i]);
	}
	const auto radius = _height / 2.;
	for (auto i = 0, count = int(_chips.size()); i != count; ++i) {
		const auto &chip = _chips[i];
		p.setPen(Qt::NoPen);
		p.setBrush((i == _selected)
			? st::lightButtonBgRipple
			: st::lightButtonBgOver);
		p.drawRoundedRect(chip.rect, radius, radius);
		p.setPen(st::lightButtonFg);
		p.drawText(
			chip.rect.x() + _padding,
			chip.rect.y() + baseline,
			chip.name);
	}
}

int Palette::chipAt(QPoint point) const {
	for (auto i = 0, count = int(_chips.size()); i != count; ++i) {
		if (_chips[i].rect.contains(point)) {
			return i;
		}
	}
	return -1;
}

void Palette::select(int index) {
	if (_selected == index) {
		return;
	}
	_selected = index;
	setCursor((index >= 0) ? style::cur_pointer : style::cur_default);
	update();
	if (index >= 0) {
		Ui::Tooltip::Show(800, this);
	} else {
		Ui::Tooltip::Hide();
	}
}

void Palette::mouseMoveEvent(QMouseEvent *e) {
	select(chipAt(e->pos()));
}

void Palette::mousePressEvent(QMouseEvent *e) {
	_pressed = (e->button() == Qt::LeftButton) ? chipAt(e->pos()) : -1;
}

void Palette::mouseReleaseEvent(QMouseEvent *e) {
	const auto pressed = std::exchange(_pressed, -1);
	if (e->button() == Qt::LeftButton
		&& pressed >= 0
		&& pressed == chipAt(e->pos())) {
		_insert(MakeToken(_chips[pressed].name, QString()));
	}
}

void Palette::contextMenuEvent(QContextMenuEvent *e) {
	const auto index = chipAt(e->pos());
	if (index >= 0) {
		showMenu(index);
	}
}

void Palette::leaveEventHook(QEvent *e) {
	select(-1);
}

void Palette::showMenu(int index) {
	Ui::Tooltip::Hide();
	_menu = base::make_unique_q<Ui::PopupMenu>(this, st::defaultPopupMenu);
	const auto &chip = _chips[index];
	for (const auto &variant : chip.variants) {
		const auto token = MakeToken(chip.name, variant);
		const auto value = _value(token);
		const auto insert = _insert;
		_menu->addAction(
			(value.isEmpty() ? Lower(u"Empty now"_q) : value)
				+ QChar('\t')
				+ token,
			[=] { insert(token); });
	}
	_menu->popup(QCursor::pos());
}

QString Palette::tooltipText() const {
	if (_selected < 0) {
		return QString();
	}
	const auto value = _value(MakeToken(_chips[_selected].name, QString()));
	return value.isEmpty() ? Lower(u"Empty now"_q) : value;
}

QPoint Palette::tooltipPos() const {
	return QCursor::pos();
}

bool Palette::tooltipWindowActive() const {
	return Ui::AppInFocus() && Ui::InFocusChain(window());
}

[[nodiscard]] style::margins RowMargins(int top) {
	return style::margins(
		st::boxRowPadding.left(),
		top,
		st::boxRowPadding.right(),
		0);
}

} // namespace

void TitleTemplateBox(
		not_null<Ui::GenericBox*> box,
		not_null<Window::Controller*> window,
		bool windowTitle) {
	const auto option = &base::options::lookup<QString>(windowTitle
		? kOptionWindowTitleTemplate
		: kOptionTitleTemplate);
	box->setWidth(st::boxWideWidth);
	box->setTitle(rpl::single(Lower(windowTitle
		? u"Window title"_q
		: u"Title bar label"_q)));
	const auto field = box->addRow(object_ptr<Ui::InputField>(
		box,
		st::defaultInputField,
		rpl::single(Lower(u"Template"_q)),
		option->value()));
	const auto edit = field->rawTextEdit();
	const auto mode = windowTitle ? Titles::Mode::Window : Titles::Mode::Title;
	const auto highlighter = new Highlighter(edit->document(), mode);
	base::install_event_filter(edit->viewport(), [=](not_null<QEvent*> e) {
		if (e->type() == QEvent::Paint) {
			PaintChips(edit, mode);
		}
		return base::EventFilterResult::Continue;
	}, field->lifetime());
	style::PaletteChanged(
	) | rpl::on_next([=] {
		highlighter->rehighlight();
	}, field->lifetime());
	const auto preview = box->addRow(
		object_ptr<Ui::FlatLabel>(box, QString(), st::boxLabel),
		RowMargins(st::boxRowPadding.left() / 2));
	const auto error = box->addRow(
		object_ptr<Ui::SlideWrap<Ui::FlatLabel>>(
			box,
			object_ptr<Ui::FlatLabel>(box, QString(), st::boxDividerLabel)),
		RowMargins(st::boxRowPadding.left() / 3));
	error->entity()->setTextColorOverride(st::boxTextFgError->c);
	error->hide(anim::type::instant);
	const auto refreshPreview = [=] {
		const auto source = field->getLastText();
		const auto text = windowTitle
			? PreviewWindowTitleText(window, source)
			: PreviewTitleText(window, source);
		preview->setText(!text.isEmpty()
			? text
			: !windowTitle
			? Lower(u"No label"_q)
			: source.isEmpty()
			? Lower(u"Default title"_q)
			: Lower(u"Empty title"_q));
	};
	const auto refresh = [=] {
		refreshPreview();
		const auto errors = Titles::Parse(
			field->getLastText(),
			windowTitle).errors;
		if (!errors.isEmpty()) {
			error->entity()->setText(errors.join('\n'));
		}
		error->toggle(!errors.isEmpty(), anim::type::normal);
	};
	const auto setTemplate = [=](const QString &text) {
		field->setText(text);
		field->setCursorPosition(int(text.size()));
		field->setFocusFast();
		refresh();
	};
	const auto links = box->addRow(
		object_ptr<Ui::RpWidget>(box),
		RowMargins(st::boxRowPadding.left() / 2));
	const auto presets = Ui::CreateChild<Ui::LinkButton>(
		links,
		Lower(u"Presets"_q),
		st::boxLinkButton);
	links->resize(links->width(), presets->height());
	const auto menu = box->lifetime().make_state<
		base::unique_qptr<Ui::PopupMenu>>();
	presets->setClickedCallback([=] {
		*menu = base::make_unique_q<Ui::PopupMenu>(
			presets,
			st::defaultPopupMenu);
		for (const auto &preset : Presets(windowTitle)) {
			(*menu)->addAction(
				!preset.isEmpty()
					? preset
					: windowTitle
					? Lower(u"Default title"_q)
					: Lower(u"No label"_q),
				[=] { setTemplate(preset); });
		}
		(*menu)->popup(presets->mapToGlobal(QPoint(0, presets->height())));
	});
	box->addRow(
		object_ptr<Palette>(
			box,
			Groups(windowTitle),
			[=](const QString &token) {
				return windowTitle
					? PreviewWindowTitleText(window, token)
					: PreviewTitleText(window, token);
			},
			[=](const QString &token) {
				field->rawTextEdit()->insertPlainText(token);
				field->setFocusFast();
			}),
		RowMargins(st::boxRowPadding.left() / 2));
	box->addRow(
		object_ptr<Ui::FlatLabel>(
			box,
			Lower(u"Click a variable to insert it, right-click it for other "
				"forms. Modifiers go after |, left to right: lower, upper, "
				"title, cap, short, first, last, max:20, pad:2, k, "
				"default:text. [ \u2026 ] hides its part when a variable "
				"inside is empty or 0, doubled brackets are literal."_q),
			st::boxDividerLabel),
		RowMargins(st::boxRowPadding.left() / 2));
	if (windowTitle) {
		box->addRow(
			object_ptr<Ui::FlatLabel>(
				box,
				Lower(u"Empty keeps the default title, a template that "
					"renders to nothing leaves it blank."_q),
				st::boxDividerLabel),
			RowMargins(st::boxRowPadding.left() / 3));
	}
	const auto timer = box->lifetime().make_state<base::Timer>(
		refreshPreview);
	timer->callEach(crl::time(1000));
	field->changes(
	) | rpl::on_next(refresh, field->lifetime());
	refresh();
	const auto save = [=] {
		option->set(field->getLastText());
		box->closeBox();
	};
	field->submits(
	) | rpl::on_next([=](Qt::KeyboardModifiers) {
		save();
	}, field->lifetime());
	box->setFocusCallback([=] {
		field->setFocusFast();
	});
	box->addButton(tr::lng_settings_save(), save);
	box->addButton(tr::lng_cancel(), [=] {
		box->closeBox();
	});
	box->addLeftButton(rpl::single(Lower(u"Reset"_q)), [=] {
		setTemplate(option->defaultValue());
	});
}

void TemplateBox(
		not_null<Ui::GenericBox*> box,
		TemplateBoxArgs args) {
	box->setWidth(st::boxWideWidth);
	box->setTitle(rpl::single(args.title));
	const auto field = box->addRow(object_ptr<Ui::InputField>(
		box,
		st::defaultInputField,
		rpl::single(Lower(u"Template"_q)),
		args.initial));
	const auto edit = field->rawTextEdit();
	const auto mode = args.mode;
	const auto highlighter = new Highlighter(edit->document(), mode);
	base::install_event_filter(edit->viewport(), [=](not_null<QEvent*> e) {
		if (e->type() == QEvent::Paint) {
			PaintChips(edit, mode);
		}
		return base::EventFilterResult::Continue;
	}, field->lifetime());
	style::PaletteChanged(
	) | rpl::on_next([=] {
		highlighter->rehighlight();
	}, field->lifetime());
	const auto preview = box->addRow(
		object_ptr<Ui::FlatLabel>(box, QString(), st::boxLabel),
		RowMargins(st::boxRowPadding.left() / 2));
	const auto error = box->addRow(
		object_ptr<Ui::SlideWrap<Ui::FlatLabel>>(
			box,
			object_ptr<Ui::FlatLabel>(box, QString(), st::boxDividerLabel)),
		RowMargins(st::boxRowPadding.left() / 3));
	error->entity()->setTextColorOverride(st::boxTextFgError->c);
	error->hide(anim::type::instant);
	const auto previewFor = args.preview;
	const auto refresh = [=] {
		const auto source = field->getLastText();
		const auto errors = Titles::Parse(source, mode).errors;
		preview->setText(errors.isEmpty()
			? previewFor(source)
			: QString());
		if (!errors.isEmpty()) {
			error->entity()->setText(errors.join('\n'));
		}
		error->toggle(!errors.isEmpty(), anim::type::normal);
	};
	const auto setTemplate = [=](const QString &text) {
		field->setText(text);
		field->setCursorPosition(int(text.size()));
		field->setFocusFast();
		refresh();
	};
	const auto links = box->addRow(
		object_ptr<Ui::RpWidget>(box),
		RowMargins(st::boxRowPadding.left() / 2));
	const auto presetsLink = Ui::CreateChild<Ui::LinkButton>(
		links,
		Lower(u"Presets"_q),
		st::boxLinkButton);
	links->resize(links->width(), presetsLink->height());
	const auto menu = box->lifetime().make_state<
		base::unique_qptr<Ui::PopupMenu>>();
	const auto presets = args.presets;
	presetsLink->setClickedCallback([=] {
		*menu = base::make_unique_q<Ui::PopupMenu>(
			presetsLink,
			st::defaultPopupMenu);
		for (const auto &preset : presets) {
			(*menu)->addAction(
				!preset.isEmpty() ? preset : Lower(u"Default"_q),
				[=] { setTemplate(preset); });
		}
		(*menu)->popup(
			presetsLink->mapToGlobal(QPoint(0, presetsLink->height())));
	});
	box->addRow(
		object_ptr<Palette>(
			box,
			std::move(args.groups),
			args.value,
			[=](const QString &token) {
				field->rawTextEdit()->insertPlainText(token);
				field->setFocusFast();
			}),
		RowMargins(st::boxRowPadding.left() / 2));
	box->addRow(
		object_ptr<Ui::FlatLabel>(box, args.hint, st::boxDividerLabel),
		RowMargins(st::boxRowPadding.left() / 2));
	field->changes(
	) | rpl::on_next(refresh, field->lifetime());
	refresh();
	const auto saveCallback = args.save;
	const auto save = [=] {
		if (!Titles::Parse(field->getLastText(), mode).errors.isEmpty()) {
			field->showError();
			return;
		}
		saveCallback(field->getLastText());
		box->closeBox();
	};
	field->submits(
	) | rpl::on_next([=](Qt::KeyboardModifiers) {
		save();
	}, field->lifetime());
	box->setFocusCallback([=] {
		field->setFocusFast();
	});
	box->addButton(tr::lng_settings_save(), save);
	box->addButton(tr::lng_cancel(), [=] {
		box->closeBox();
	});
	const auto defaultValue = args.defaultValue;
	box->addLeftButton(rpl::single(Lower(u"Reset"_q)), [=] {
		setTemplate(defaultValue);
	});
}

void FileNameTemplateBox(
		not_null<Ui::GenericBox*> box,
		not_null<Window::Controller*> window) {
	const auto option = &base::options::lookup<QString>(
		kOptionFileNameTemplate);
	TemplateBox(box, {
		.title = Lower(u"File name template"_q),
		.initial = option->value(),
		.defaultValue = option->defaultValue(),
		.mode = Titles::Mode::Files,
		.groups = FileGroups(),
		.presets = FilePresets(),
		.hint = Lower(u"Click a variable to insert it, right-click it for "
			"other forms. A / makes a subfolder of the download folder. "
			"Without an extension the file's own one is added. [ \u2026 ] "
			"hides its part when a variable inside is empty, doubled "
			"brackets are literal. Size is in bytes."_q),
		.preview = [](const QString &source) {
			if (source.isEmpty()) {
				return Lower(u"Telegram's own names"_q);
			}
			const auto line = [&](const QString &title, bool photo) {
				const auto name = PreviewFileName(source, photo);
				return Lower(title)
					+ u": "_q
					+ (name.isEmpty() ? Lower(u"Telegram's name"_q) : name);
			};
			return line(u"Photo"_q, true)
				+ '\n'
				+ line(u"Document"_q, false);
		},
		.value = FileTokenValue,
		.save = [=](QString text) { option->set(text); },
	});
}

} // namespace Tele
