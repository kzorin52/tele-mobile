#include "tele/tele_side_menu_boxes.h"

#include "base/event_filter.h"
#include "base/timer.h"
#include "chat_helpers/message_field.h"
#include "chat_helpers/tabbed_panel.h"
#include "chat_helpers/tabbed_selector.h"
#include "core/application.h"
#include "data/data_document.h"
#include "data/data_session.h"
#include "data/data_user.h"
#include "data/stickers/data_custom_emoji.h"
#include "lang/lang_keys.h"
#include "main/main_session.h"
#include "tele/scripting/tele_script_icons.h"
#include "tele/tele_lowercase.h"
#include "tele/tele_menu_icon.h"
#include "tele/tele_side_menu.h"
#include "tele/tele_tray_menu.h"
#include "ui/controls/emoji_button.h"
#include "ui/controls/emoji_button_factory.h"
#include "ui/layers/generic_box.h"
#include "ui/painter.h"
#include "ui/rect.h"
#include "ui/ui_utility.h"
#include "ui/vertical_list.h"
#include "ui/widgets/buttons.h"
#include "ui/widgets/fields/input_field.h"
#include "ui/widgets/inner_dropdown.h"
#include "ui/widgets/multi_select.h"
#include "ui/widgets/tooltip.h"
#include "ui/wrap/slide_wrap.h"
#include "ui/wrap/vertical_layout.h"
#include "window/window_controller.h"
#include "window/window_session_controller.h"
#include "styles/style_basic.h"
#include "styles/style_chat_helpers.h"
#include "styles/style_edit_peer_members.h"
#include "styles/style_layers.h"
#include "styles/style_menu_icons.h"
#include "styles/style_settings.h"
#include "styles/style_widgets.h"

#include <QtCore/QRegularExpression>

namespace Tele {
namespace {

constexpr auto kBadgeLimit = 24;
constexpr auto kTextLimit = 64;
constexpr auto kIconPreviewDelay = crl::time(400);

class IconPreview final : public Ui::RpWidget {
public:
	explicit IconPreview(QWidget *parent);

	void setIcon(std::shared_ptr<const MenuIcon> icon);

protected:
	void paintEvent(QPaintEvent *e) override;

private:
	std::shared_ptr<const MenuIcon> _icon;
	MenuIcon::PaintFn _paint;

};

IconPreview::IconPreview(QWidget *parent) : RpWidget(parent) {
	resize(MenuIconSize());
	setAttribute(Qt::WA_TransparentForMouseEvents);
}

void IconPreview::setIcon(std::shared_ptr<const MenuIcon> icon) {
	_icon = std::move(icon);
	_paint = _icon ? _icon->bind([=] { update(); }) : nullptr;
	update();
}

void IconPreview::paintEvent(QPaintEvent *e) {
	if (_paint) {
		auto p = QPainter(this);
		auto hq = PainterHighQualityEnabler(p);
		_paint(p, rect(), st::menuIconColor->c);
	}
}

class IconsButton final : public Ui::AbstractButton {
public:
	using AbstractButton::AbstractButton;

protected:
	void paintEvent(QPaintEvent *e) override {
		auto p = QPainter(this);
		st::menuIconCustomize.paintInCenter(
			p,
			rect(),
			(isOver()
				? st::historyComposeIconFgOver
				: st::historyComposeIconFg)->c);
	}
	void onStateChanged(State was, StateChangeSource source) override {
		update();
	}

};

class IconGrid final
	: public Ui::RpWidget
	, public Ui::AbstractTooltipShower {
public:
	IconGrid(QWidget *parent, std::vector<QString> names);

	[[nodiscard]] rpl::producer<QString> chosen() const;
	void setFilter(const QString &query);

	QString tooltipText() const override;
	QPoint tooltipPos() const override;
	bool tooltipWindowActive() const override;

protected:
	int resizeGetHeight(int newWidth) override;
	void paintEvent(QPaintEvent *e) override;
	void mouseMoveEvent(QMouseEvent *e) override;
	void mousePressEvent(QMouseEvent *e) override;
	void leaveEventHook(QEvent *e) override;

private:
	[[nodiscard]] int cell() const;
	[[nodiscard]] int columns(int width) const;
	[[nodiscard]] QRect cellRect(int index) const;
	[[nodiscard]] int indexAt(QPoint point) const;

	const std::vector<QString> _names;
	std::vector<int> _shown;
	rpl::event_stream<QString> _chosen;
	int _hovered = -1;

};

IconGrid::IconGrid(QWidget *parent, std::vector<QString> names)
: RpWidget(parent)
, _names(std::move(names))
, _shown(ranges::views::iota(0, int(_names.size())) | ranges::to_vector) {
	setMouseTracking(true);
}

rpl::producer<QString> IconGrid::chosen() const {
	return _chosen.events();
}

void IconGrid::setFilter(const QString &query) {
	const auto words = query.toLower().split(
		QRegularExpression(u"\\s+"_q),
		Qt::SkipEmptyParts);
	_shown.clear();
	for (auto i = 0; i != int(_names.size()); ++i) {
		const auto name = _names[i].toLower();
		if (ranges::all_of(words, [&](const QString &word) {
			return name.contains(word);
		})) {
			_shown.push_back(i);
		}
	}
	_hovered = -1;
	resizeToWidth(width());
	update();
}

QString IconGrid::tooltipText() const {
	return (_hovered >= 0 && _hovered < int(_shown.size()))
		? _names[_shown[_hovered]]
		: QString();
}

QPoint IconGrid::tooltipPos() const {
	return QCursor::pos();
}

bool IconGrid::tooltipWindowActive() const {
	return Ui::AppInFocus() && Ui::InFocusChain(window());
}

int IconGrid::cell() const {
	return MenuIconSize().width() + st::boxRowPadding.left();
}

int IconGrid::columns(int width) const {
	return std::max(width / cell(), 1);
}

QRect IconGrid::cellRect(int index) const {
	const auto size = cell();
	const auto count = columns(width());
	const auto skip = (width() - count * size) / 2;
	return QRect(
		skip + (index % count) * size,
		(index / count) * size,
		size,
		size);
}

int IconGrid::indexAt(QPoint point) const {
	for (auto i = 0; i != int(_shown.size()); ++i) {
		if (cellRect(i).contains(point)) {
			return i;
		}
	}
	return -1;
}

int IconGrid::resizeGetHeight(int newWidth) {
	const auto count = columns(newWidth);
	const auto rows = (int(_shown.size()) + count - 1) / count;
	return std::max(rows, 1) * cell();
}

void IconGrid::paintEvent(QPaintEvent *e) {
	auto p = QPainter(this);
	const auto clip = e->rect();
	for (auto i = 0; i != int(_shown.size()); ++i) {
		const auto rect = cellRect(i);
		if (!rect.intersects(clip)) {
			continue;
		} else if (i == _hovered) {
			auto hq = PainterHighQualityEnabler(p);
			p.setPen(Qt::NoPen);
			p.setBrush(st::windowBgOver);
			p.drawRoundedRect(rect, st::roundRadiusSmall, st::roundRadiusSmall);
		}
		if (const auto icon = Scripting::MenuIconByName(_names[_shown[i]])) {
			icon->paintInCenter(p, rect);
		}
	}
}

void IconGrid::mouseMoveEvent(QMouseEvent *e) {
	const auto index = indexAt(e->pos());
	if (_hovered != index) {
		_hovered = index;
		setCursor((index >= 0) ? style::cur_pointer : style::cur_default);
		update();
		if (index >= 0) {
			Ui::Tooltip::Show(1000, this);
		} else {
			Ui::Tooltip::Hide();
		}
	}
}

void IconGrid::mousePressEvent(QMouseEvent *e) {
	if (e->button() != Qt::LeftButton) {
		return;
	} else if (const auto index = indexAt(e->pos()); index >= 0) {
		_chosen.fire_copy(_names[_shown[index]]);
	}
}

void IconGrid::leaveEventHook(QEvent *e) {
	Ui::Tooltip::Hide();
	if (_hovered >= 0) {
		_hovered = -1;
		update();
	}
}

class Swatches final : public Ui::RpWidget {
public:
	Swatches(QWidget *parent, std::vector<QString> colors, QString selected);

	[[nodiscard]] rpl::producer<QString> chosen() const;
	void setSelected(const QString &color);

protected:
	int resizeGetHeight(int newWidth) override;
	void paintEvent(QPaintEvent *e) override;
	void mouseMoveEvent(QMouseEvent *e) override;
	void mousePressEvent(QMouseEvent *e) override;

private:
	[[nodiscard]] int side() const;
	[[nodiscard]] int perRow(int width) const;
	[[nodiscard]] QRect swatchRect(int index) const;
	[[nodiscard]] int indexAt(QPoint point) const;

	const std::vector<QString> _colors;
	QString _selected;
	rpl::event_stream<QString> _chosen;

};

Swatches::Swatches(
	QWidget *parent,
	std::vector<QString> colors,
	QString selected)
: RpWidget(parent)
, _colors(std::move(colors))
, _selected(std::move(selected)) {
	setMouseTracking(true);
}

rpl::producer<QString> Swatches::chosen() const {
	return _chosen.events();
}

void Swatches::setSelected(const QString &color) {
	if (_selected != color) {
		_selected = color;
		update();
	}
}

int Swatches::side() const {
	return MenuIconSize().width() + st::lineWidth * 8;
}

int Swatches::perRow(int width) const {
	const auto size = side();
	const auto gap = size / 6;
	return std::clamp(
		(width + gap) / (size + gap),
		1,
		std::max(int(_colors.size()), 1));
}

QRect Swatches::swatchRect(int index) const {
	const auto size = side();
	const auto count = perRow(width());
	const auto gap = (count > 1)
		? std::min((width() - count * size) / (count - 1), size / 3)
		: 0;
	return QRect(
		(index % count) * (size + gap),
		(index / count) * (size + size / 3),
		size,
		size);
}

int Swatches::indexAt(QPoint point) const {
	for (auto i = 0; i != int(_colors.size()); ++i) {
		if (swatchRect(i).contains(point)) {
			return i;
		}
	}
	return -1;
}

int Swatches::resizeGetHeight(int newWidth) {
	const auto size = side();
	const auto count = perRow(newWidth);
	const auto rows = (int(_colors.size()) + count - 1) / count;
	return std::max(rows, 1) * (size + size / 3) - size / 3;
}

void Swatches::paintEvent(QPaintEvent *e) {
	auto p = QPainter(this);
	auto hq = PainterHighQualityEnabler(p);
	const auto ring = st::lineWidth * 2;
	for (auto i = 0; i != int(_colors.size()); ++i) {
		const auto rect = swatchRect(i);
		const auto selected = (_colors[i] == _selected)
			|| (_selected.isEmpty() && i == 0);
		p.setPen(Qt::NoPen);
		p.setBrush(SideMenuBadgeColor(_colors[i]));
		if (selected) {
			p.drawEllipse(rect.marginsRemoved(
				{ ring * 2, ring * 2, ring * 2, ring * 2 }));
			auto pen = QPen(SideMenuBadgeColor(_colors[i]));
			pen.setWidthF(ring);
			p.setPen(pen);
			p.setBrush(Qt::NoBrush);
			p.drawEllipse(QRectF(rect).marginsRemoved(
				{ ring / 2., ring / 2., ring / 2., ring / 2. }));
		} else {
			p.drawEllipse(rect);
		}
	}
}

void Swatches::mouseMoveEvent(QMouseEvent *e) {
	setCursor((indexAt(e->pos()) >= 0)
		? style::cur_pointer
		: style::cur_default);
}

void Swatches::mousePressEvent(QMouseEvent *e) {
	if (e->button() != Qt::LeftButton) {
		return;
	} else if (const auto index = indexAt(e->pos()); index >= 0) {
		_chosen.fire_copy(_colors[index]);
	}
}

[[nodiscard]] not_null<Ui::InputField*> AddField(
		not_null<Ui::GenericBox*> box,
		const QString &placeholder,
		const QString &value,
		int limit) {
	const auto field = box->addRow(object_ptr<Ui::InputField>(
		box,
		st::defaultInputField,
		rpl::single(placeholder),
		value));
	field->setMaxLength(limit);
	return field;
}

[[nodiscard]] Window::SessionController *FindSessionController(
		not_null<QWidget*> widget) {
	const auto found = Core::App().findWindow(widget);
	const auto window = found ? found : Core::App().activeWindow();
	return window ? window->sessionController() : nullptr;
}

[[nodiscard]] QString IconSpec(not_null<Ui::InputField*> field) {
	const auto value = field->getTextWithTags();
	for (const auto &tag : value.tags) {
		for (const auto &part : TextUtilities::SplitTags(tag.id)) {
			if (!Ui::InputField::IsCustomEmojiLink(part)) {
				continue;
			}
			const auto id = Data::ParseCustomEmojiData(
				Ui::InputField::CustomEmojiEntityData(part));
			if (id) {
				return QString::number(id);
			}
		}
	}
	return value.text.trimmed();
}

void SetIconSpec(
		not_null<Ui::InputField*> field,
		const QString &spec,
		Main::Session *session) {
	auto number = false;
	const auto id = spec.toULongLong(&number);
	const auto document = (number && id && session)
		? session->data().document(id).get()
		: nullptr;
	const auto sticker = document ? document->sticker() : nullptr;
	if (sticker && !sticker->alt.isEmpty()) {
		field->setTextWithTags({
			sticker->alt,
			{ { 0, int(sticker->alt.size()), Ui::InputField::CustomEmojiLink(
				Data::SerializeCustomEmojiId(document)) } },
		});
	} else {
		field->setText(spec);
	}
	field->setCursorPosition(field->getLastText().size());
}

[[nodiscard]] bool IsHexColor(const QString &text) {
	static const auto hex = QRegularExpression(u"^#?[0-9a-fA-F]{6}$"_q);
	return hex.match(text).hasMatch();
}

[[nodiscard]] QString HexColor(const QString &text) {
	return text.startsWith('#') ? text : (u"#"_q + text);
}

struct ItemBoxFields {
	QString title;
	QString text;
	QString second;
	bool icon = true;
	bool focusIcon = false;
	const style::icon *fallback = nullptr;
};

[[nodiscard]] not_null<Ui::InputField*> AddIconField(
		not_null<Ui::GenericBox*> box,
		const QString &initial,
		const style::icon *fallback) {
	const auto window = FindSessionController(box);
	const auto icon = box->addRow(object_ptr<Ui::InputField>(
		box,
		st::notesFieldWithEmoji,
		Ui::InputField::Mode::SingleLine,
		rpl::single(Lower(u"Icon name, emoji or custom emoji"_q)),
		QString()));
	icon->setMaxLength(kTextLimit);
	const auto container = icon->parentWidget();
	const auto buttonShift = st::sendGifWithCaptionEmojiPosition;
	const auto preview = Ui::CreateChild<IconPreview>(container);
	const auto buttonsMargin = window ? -buttonShift.x() : 0;
	const auto previewMargin = preview->width() + st::normalFont->spacew;
	const auto previewShown = box->lifetime().make_state<bool>(true);
	icon->setAdditionalMargins({ 0, 0, buttonsMargin + previewMargin, 0 });
	icon->geometryValue() | rpl::on_next([=](QRect inner) {
		const auto &st = icon->st();
		preview->moveToLeft(
			(rect::right(inner)
				+ buttonShift.x()
				- buttonsMargin
				- previewMargin),
			(inner.y()
				+ inner.height()
				- st.textMargins.bottom()
				- (st.style.font->height + preview->height()) / 2),
			container->width());
	}, preview->lifetime());

	const auto refresh = [=] {
		const auto spec = IconSpec(icon);
		const auto shown = spec.isEmpty()
			|| (Scripting::MenuIconByName(spec) != nullptr);
		if (*previewShown != shown) {
			*previewShown = shown;
			preview->setVisible(shown);
			icon->setAdditionalMargins({
				0,
				0,
				buttonsMargin + (shown ? previewMargin : 0),
				0,
			});
		}
		preview->setIcon(!spec.isEmpty()
			? SideMenuIcon(spec)
			: fallback
			? MakeStyleMenuIcon(fallback)
			: nullptr);
	};
	const auto delayed = box->lifetime().make_state<base::Timer>(refresh);
	icon->changes() | rpl::on_next([=] {
		delayed->callOnce(kIconPreviewDelay);
	}, icon->lifetime());

	if (window) {
		using Selector = ChatHelpers::TabbedSelector;
		const auto panel = box->lifetime().make_state<
			base::unique_qptr<ChatHelpers::TabbedPanel>>(
				base::make_unique_q<ChatHelpers::TabbedPanel>(
					box->getDelegate()->outerContainer(),
					window,
					object_ptr<Selector>(
						nullptr,
						window->uiShow(),
						Window::GifPauseReason::Layer,
						Selector::Mode::EmojiOnly)));
		const auto raw = panel->get();
		raw->setDesiredHeightValues(
			1.,
			st::emojiPanMinHeight / 2,
			st::emojiPanMinHeight);
		raw->hide();
		raw->selector()->setCurrentPeer(window->session().user());
		raw->selector()->emojiChosen(
		) | rpl::on_next([=](ChatHelpers::EmojiChosen data) {
			icon->setText(data.emoji->text());
			icon->setCursorPosition(icon->getLastText().size());
			refresh();
		}, icon->lifetime());
		raw->selector()->customEmojiChosen(
		) | rpl::on_next([=](ChatHelpers::FileChosen data) {
			icon->clear();
			Data::InsertCustomEmoji(icon, data.document);
			refresh();
		}, icon->lifetime());
		Ui::AddEmojiToggleToField(
			icon,
			box,
			window,
			raw,
			buttonShift,
			false)->show();
	}
	SetIconSpec(icon, initial, window ? &window->session() : nullptr);
	refresh();

	const auto teleIcons = Ui::CreateChild<IconsButton>(container);
	teleIcons->resize(
		st::boxAttachEmoji.inner.width,
		st::boxAttachEmoji.inner.height);
	icon->geometryValue() | rpl::on_next([=](QRect inner) {
		teleIcons->moveToLeft(
			(rect::right(inner)
				+ buttonShift.x()
				- (window ? teleIcons->width() : 0)),
			inner.y() + buttonShift.y(),
			container->width());
	}, teleIcons->lifetime());
	teleIcons->show();

	const auto dropdown = box->lifetime().make_state<
		base::unique_qptr<Ui::InnerDropdown>>(
			base::make_unique_q<Ui::InnerDropdown>(
				box->getDelegate()->outerContainer()));
	const auto icons = dropdown->get();
	const auto content = icons->setOwnedWidget(
		object_ptr<Ui::VerticalLayout>(icons));
	const auto search = content->add(
		object_ptr<Ui::MultiSelect>(
			content,
			st::defaultMultiSelect,
			rpl::single(Lower(u"Search"_q))),
		style::margins(0, st::innerDropdownRadius, 0, 0));
	const auto grid = content->add(object_ptr<IconGrid>(
		content,
		Scripting::MenuIconNames()));
	icons->setMaxHeight(st::emojiPanMinHeight);
	icons->resizeToWidth(st::emojiPanWidth);
	icons->hide();
	search->setQueryChangedCallback([=](const QString &query) {
		grid->setFilter(query);
		icons->resizeToWidth(icons->width());
	});
	grid->chosen(
	) | rpl::on_next([=](const QString &name) {
		icon->setText(name);
		icon->setCursorPosition(name.size());
		refresh();
		icons->hideAnimated();
	}, grid->lifetime());
	const auto placeIcons = [=] {
		const auto parent = icons->parentWidget();
		const auto local = parent->mapFromGlobal(
			teleIcons->mapToGlobal(QPoint()));
		const auto right = local.x() + teleIcons->width() * 3;
		const auto down = (local.y() < parent->height() / 2);
		icons->raise();
		icons->setOrigin(down
			? Ui::PanelAnimation::Origin::TopRight
			: Ui::PanelAnimation::Origin::BottomRight);
		icons->moveToLeft(
			right - icons->width(),
			(down
				? (local.y() + teleIcons->height())
				: (local.y() - icons->height())));
	};
	teleIcons->installEventFilter(icons);
	base::install_event_filter(teleIcons, [=](not_null<QEvent*> e) {
		if (e->type() == QEvent::Enter
			|| e->type() == QEvent::MouseButtonRelease) {
			placeIcons();
		}
		return base::EventFilterResult::Continue;
	});

	return icon;
}

void FillItemBox(
		not_null<Ui::GenericBox*> box,
		MenuEntry entry,
		Fn<void(MenuEntry)> done,
		ItemBoxFields fields) {
	const auto link = (SideMenuExtraOf(entry.key) == SideMenuExtra::Link);
	box->setTitle(rpl::single(fields.title));
	const auto text = AddField(box, fields.text, entry.title, kTextLimit);
	const auto second = fields.second.isEmpty()
		? nullptr
		: AddField(box, fields.second, entry.secondTitle, kTextLimit).get();
	const auto target = link
		? AddField(
			box,
			Lower(u"Link or @username"_q),
			entry.target,
			1024).get()
		: nullptr;
	const auto icon = fields.icon
		? AddIconField(box, entry.icon, fields.fallback).get()
		: nullptr;

	const auto focused = (fields.focusIcon && icon) ? icon : text.get();
	box->setFocusCallback([=] {
		focused->setFocusFast();
	});
	const auto save = [=] {
		auto result = entry;
		result.title = text->getLastText().trimmed();
		if (second) {
			result.secondTitle = second->getLastText().trimmed();
		}
		if (target) {
			result.target = target->getLastText().trimmed();
			if (SideMenuNormalizedLink(result.target).isEmpty()) {
				target->showError();
				return;
			}
		}
		if (icon) {
			result.icon = IconSpec(icon);
			if (!result.icon.isEmpty() && !SideMenuIcon(result.icon)) {
				icon->showError();
				return;
			}
		}
		done(std::move(result));
		box->closeBox();
	};
	text->submits() | rpl::on_next(save, text->lifetime());
	if (second) {
		second->submits() | rpl::on_next(save, second->lifetime());
	}
	if (icon) {
		icon->submits() | rpl::on_next(save, icon->lifetime());
	}
	if (target) {
		target->submits() | rpl::on_next(save, target->lifetime());
	}
	box->addButton(tr::lng_settings_save(), save);
	box->addButton(tr::lng_cancel(), [=] { box->closeBox(); });
}

void FillSideItemBox(
		not_null<Ui::GenericBox*> box,
		MenuEntry entry,
		Fn<void(MenuEntry)> done,
		bool focusIcon) {
	const auto link = (SideMenuExtraOf(entry.key) == SideMenuExtra::Link);
	auto plain = entry;
	plain.icon = QString();
	auto fields = ItemBoxFields{
		.title = (link
			? Lower(u"Custom button"_q)
			: SideMenuDefaultTitle(entry)),
		.text = link ? Lower(u"Text"_q) : SideMenuDefaultTitle(entry),
		.focusIcon = focusIcon,
		.fallback = SideMenuEntryIcon(plain),
	};
	FillItemBox(box, std::move(entry), std::move(done), std::move(fields));
}

} // namespace

void SideMenuItemBox(
		not_null<Ui::GenericBox*> box,
		MenuEntry entry,
		Fn<void(MenuEntry)> done) {
	FillSideItemBox(box, std::move(entry), std::move(done), false);
}

void SideMenuItemIconBox(
		not_null<Ui::GenericBox*> box,
		MenuEntry entry,
		Fn<void(MenuEntry)> done) {
	FillSideItemBox(box, std::move(entry), std::move(done), true);
}

void TrayMenuItemBox(
		not_null<Ui::GenericBox*> box,
		MenuEntry entry,
		Fn<void(MenuEntry)> done) {
	const auto link = (SideMenuExtraOf(entry.key) == SideMenuExtra::Link);
	const auto states = TrayMenuTwoStates(entry.key)
		? TrayMenuDefaultStates(entry.key)
		: std::pair<QString, QString>();
	auto fields = ItemBoxFields{
		.title = (link
			? Lower(u"Custom button"_q)
			: TrayMenuDefaultTitle(entry)),
		.text = (link
			? Lower(u"Text"_q)
			: !states.first.isEmpty()
			? states.first
			: TrayMenuDefaultTitle(entry)),
		.second = states.second,
		.icon = TrayMenuIcons(),
	};
	FillItemBox(box, std::move(entry), std::move(done), std::move(fields));
}

void SideMenuBadgeBox(
		not_null<Ui::GenericBox*> box,
		MenuEntry entry,
		Fn<void(MenuEntry)> done) {
	const auto news = (entry.key == u"news"_q);
	box->setTitle(rpl::single(Lower(u"Badge"_q)));
	const auto fallback = news
		? tr::lng_premium_summary_new_badge(tr::now)
		: QString();
	const auto text = AddField(
		box,
		Lower(u"Badge text"_q),
		entry.badge.value_or(fallback),
		kBadgeLimit);
	Ui::AddSkip(box->verticalLayout());
	const auto presets = SideMenuBadgePresets();
	const auto custom = entry.badgeColor.startsWith('#');
	const auto color = box->lifetime().make_state<rpl::variable<QString>>(
		entry.badgeColor);
	const auto swatches = box->addRow(object_ptr<Swatches>(
		box,
		presets,
		custom ? u"-"_q : entry.badgeColor));
	const auto hex = AddField(
		box,
		Lower(u"Hex color"_q),
		custom ? entry.badgeColor : QString(),
		7);
	Ui::AddSkip(box->verticalLayout());
	const auto sample = box->addRow(object_ptr<Ui::RpWidget>(box));
	sample->resize(sample->width(), SideMenuBadgeSize(u"X"_q).height());
	sample->paintRequest(
	) | rpl::on_next([=] {
		const auto shown = text->getLastText().trimmed();
		if (!shown.isEmpty()) {
			auto p = QPainter(sample);
			PaintSideMenuBadge(p, QPoint(), shown, color->current());
		}
	}, sample->lifetime());
	text->changes() | rpl::on_next([=] {
		sample->update();
	}, text->lifetime());
	color->changes() | rpl::on_next([=] {
		sample->update();
	}, sample->lifetime());

	swatches->chosen(
	) | rpl::on_next([=](const QString &chosen) {
		swatches->setSelected(chosen);
		hex->setText(QString());
		*color = (chosen == presets.front()) ? QString() : chosen;
	}, swatches->lifetime());
	hex->changes() | rpl::on_next([=] {
		const auto value = hex->getLastText().trimmed();
		if (IsHexColor(value)) {
			swatches->setSelected(u"-"_q);
			*color = HexColor(value);
		}
	}, hex->lifetime());

	box->setFocusCallback([=] {
		text->setFocusFast();
	});
	const auto save = [=] {
		auto result = entry;
		const auto value = text->getLastText().trimmed();
		const auto typed = hex->getLastText().trimmed();
		if (!typed.isEmpty() && !IsHexColor(typed)) {
			hex->showError();
			return;
		}
		if (value.isEmpty()) {
			result.badge = news ? std::make_optional(QString()) : std::nullopt;
			result.badgeColor = QString();
		} else if (!entry.badge
			&& value == fallback
			&& color->current().isEmpty()) {
			result.badge = std::nullopt;
			result.badgeColor = QString();
		} else {
			result.badge = value;
			result.badgeColor = color->current();
		}
		done(std::move(result));
		box->closeBox();
	};
	text->submits() | rpl::on_next(save, text->lifetime());
	hex->submits() | rpl::on_next(save, hex->lifetime());
	box->addButton(tr::lng_settings_save(), save);
	box->addButton(tr::lng_cancel(), [=] { box->closeBox(); });
	if (entry.badge || news) {
		box->addLeftButton(rpl::single(Lower(u"Remove"_q)), [=] {
			auto result = entry;
			result.badge = news ? std::make_optional(QString()) : std::nullopt;
			result.badgeColor = QString();
			done(std::move(result));
			box->closeBox();
		});
	}
}

void SideMenuOptionBox(
		not_null<Ui::GenericBox*> box,
		base::flat_set<QString> taken,
		Fn<void(QString)> chosen) {
	box->setWidth(st::boxWideWidth);
	box->setNoContentMargin(true);
	box->setMinHeight(st::boxMaxListHeight);
	box->setMaxHeight(st::boxMaxListHeight);
	box->setTitle(rpl::single(Lower(u"Tele option"_q)));
	const auto search = box->setPinnedToTopContent(
		object_ptr<Ui::MultiSelect>(
			box,
			st::defaultMultiSelect,
			rpl::single(Lower(u"Search"_q))));
	const auto list = box->verticalLayout();
	struct Row {
		not_null<Ui::SlideWrap<Ui::SettingsButton>*> wrap;
		QString title;
		QString key;
	};
	const auto rows = box->lifetime().make_state<std::vector<Row>>();
	for (const auto &choice : SideMenuOptionChoices()) {
		if (taken.contains(choice.key)) {
			continue;
		}
		const auto wrap = list->add(
			object_ptr<Ui::SlideWrap<Ui::SettingsButton>>(
				list,
				object_ptr<Ui::SettingsButton>(
					list,
					rpl::single(choice.title),
					st::settingsButtonNoIcon)));
		const auto key = choice.key;
		wrap->entity()->setClickedCallback([=] {
			chosen(key);
			box->closeBox();
		});
		rows->push_back({ wrap, choice.title.toLower(), key });
	}
	search->setQueryChangedCallback([=](const QString &query) {
		const auto words = query.toLower().split(
			QRegularExpression(u"\\s+"_q),
			Qt::SkipEmptyParts);
		for (const auto &row : *rows) {
			const auto shown = ranges::all_of(words, [&](const QString &w) {
				return row.title.contains(w);
			});
			row.wrap->toggle(shown, anim::type::instant);
		}
	});
	search->setSubmittedCallback([=](Qt::KeyboardModifiers) {
		for (const auto &row : *rows) {
			if (row.wrap->toggled()) {
				chosen(row.key);
				box->closeBox();
				return;
			}
		}
	});
	box->setFocusCallback([=] {
		search->setInnerFocus();
	});
	box->addButton(tr::lng_cancel(), [=] { box->closeBox(); });
}

} // namespace Tele
