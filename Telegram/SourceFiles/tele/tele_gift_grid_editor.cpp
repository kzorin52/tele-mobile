#include "tele/tele_gift_grid_editor.h"

#include "chat_helpers/compose/compose_show.h"
#include "data/data_star_gift.h"
#include "lang/lang_keys.h"
#include "main/main_session.h"
#include "settings/settings_common.h"
#include "tele/tele_gift_fake_upgrade.h"
#include "tele/tele_gift_studio_widgets.h"
#include "tele/tele_lowercase.h"
#include "tele/tele_notices.h"
#include "tele/tele_translations.h"
#include "ui/layers/generic_box.h"
#include "ui/painter.h"
#include "ui/vertical_list.h"
#include "ui/widgets/buttons.h"
#include "ui/widgets/checkbox.h"
#include "ui/widgets/discrete_sliders.h"
#include "ui/widgets/fields/input_field.h"
#include "ui/widgets/labels.h"
#include "ui/widgets/multi_select.h"
#include "ui/widgets/scroll_area.h"
#include "ui/wrap/padding_wrap.h"
#include "ui/wrap/slide_wrap.h"
#include "ui/wrap/vertical_layout.h"
#include "styles/style_boxes.h"
#include "styles/style_credits.h"
#include "styles/style_layers.h"
#include "styles/style_menu_icons.h"
#include "styles/style_settings.h"
#include "styles/style_widgets.h"

namespace Tele::GiftGrid {
namespace {

using namespace GiftStudio;

constexpr auto kListedRows = 5;
constexpr auto kMaxRibbon = 32;
constexpr auto kMaxNumberLength = 11;
constexpr auto kPreloadRows = 2;

enum class Tab {
	Collection,
	Model,
	Backdrop,
	Symbol,
};

template <typename List>
[[nodiscard]] int IndexOf(const List &list, const QString &name) {
	for (auto i = 0; i != int(list.size()); ++i) {
		if (list[i].name == name) {
			return i;
		}
	}
	return -1;
}

void FixModel(QString &key, const std::vector<Attribute> &models) {
	const auto index = FindModel(models, key);
	const auto fixed = (index >= 0) ? index : DefaultModel(models);
	key = (fixed >= 0) ? models[fixed].key() : QString();
}

template <typename List>
void FixName(QString &name, const List &list) {
	if (list.empty()) {
		name = QString();
		return;
	}
	for (const auto &item : list) {
		if (!item.name.compare(name, Qt::CaseInsensitive)) {
			name = item.name;
			return;
		}
	}
	name = list.front().name;
}

[[nodiscard]] QString GiftLabel(const Data::StarGift &gift) {
	const auto title = gift.resellTitle.isEmpty()
		? Lower(u"Gift"_q)
		: gift.resellTitle;
	return title + u" \u00B7 "_q + Lower(Plural(
		u"%1 star"_q,
		u"%1 stars"_q,
		gift.stars)).arg(FormatStars(gift.stars));
}

class Preview final : public Ui::RpWidget {
public:
	Preview(QWidget *parent, std::shared_ptr<Library> library);

	void setCell(const Cell &cell);
	void setStatus(const QString &status);
	[[nodiscard]] const Resolved &resolved() const;

protected:
	int resizeGetHeight(int newWidth) override;
	void paintEvent(QPaintEvent *e) override;

private:
	void apply();
	void place();

	const std::shared_ptr<Library> _library;
	CellDelegate _delegate;
	std::unique_ptr<Info::PeerGifts::GiftButton> _button;
	Cell _cell;
	Cell _source;
	Resolved _resolved;
	QString _status;
	uint64 _token = 0;
	bool _ready = false;

};

Preview::Preview(QWidget *parent, std::shared_ptr<Library> library)
: RpWidget(parent)
, _library(std::move(library))
, _delegate(_library.get())
, _button(std::make_unique<Info::PeerGifts::GiftButton>(this, &_delegate)) {
	_button->setAttribute(Qt::WA_TransparentForMouseEvents);
	_button->hide();
	widthValue() | rpl::on_next([=] {
		place();
	}, lifetime());
}

const Resolved &Preview::resolved() const {
	return _resolved;
}

void Preview::setStatus(const QString &status) {
	++_token;
	_ready = false;
	_status = status;
	_button->hide();
	update();
}

void Preview::setCell(const Cell &cell) {
	_cell = cell;
	if (_ready && SameSource(cell, _source)) {
		apply();
		return;
	}
	const auto token = ++_token;
	_ready = false;
	_status = Lower(u"Loading\u2026"_q);
	_button->hide();
	update();
	_library->resolve(cell, crl::guard(this, [=](Resolved resolved) {
		if (_token != token) {
			return;
		}
		_source = cell;
		_resolved = std::move(resolved);
		_ready = true;
		apply();
	}));
}

void Preview::apply() {
	if (_cell.kind == CellKind::Empty) {
		_status = Lower(u"Pick a gift."_q);
		_button->hide();
	} else if (_resolved.failed || !_resolved.gift) {
		_status = (_cell.kind == CellKind::Regular && !_cell.giftId)
			? Lower(u"Choose a gift from the catalog."_q)
			: Lower(u"Couldn't load this gift."_q);
		_button->hide();
	} else {
		_status = QString();
		_delegate.setCell(_cell, _resolved);
		_button->setDescriptor(
			Descriptor(_cell, _resolved),
			Info::PeerGifts::GiftButtonMode::Minimal);
		place();
		_button->show();
		_button->update();
	}
	update();
}

void Preview::place() {
	const auto single = _library->single();
	_button->setGeometry(
		QRect(
			(width() - single.width()) / 2,
			st::giftBoxGiftSkip.y() * 2,
			single.width(),
			single.height()),
		_library->extend());
}

int Preview::resizeGetHeight(int newWidth) {
	return _library->single().height() + st::giftBoxGiftSkip.y() * 4;
}

void Preview::paintEvent(QPaintEvent *e) {
	auto p = QPainter(this);
	p.fillRect(rect(), st::boxDividerBg);
	if (!_status.isEmpty()) {
		p.setFont(st::normalFont);
		p.setPen(st::windowSubTextFg);
		p.drawText(rect(), _status, style::al_center);
	}
}

class CatalogList final : public Ui::RpWidget {
public:
	CatalogList(
		QWidget *parent,
		not_null<Main::Session*> session,
		Fn<void(Data::StarGift)> chosen);

	void setGifts(std::vector<Data::StarGift> gifts);

protected:
	int resizeGetHeight(int newWidth) override;
	void visibleTopBottomUpdated(int visibleTop, int visibleBottom) override;
	void paintEvent(QPaintEvent *e) override;

private:
	struct View {
		std::unique_ptr<Info::PeerGifts::GiftButton> button;
		int index = -1;
	};

	void refreshButtons();
	[[nodiscard]] QRect cellRect(int index) const;

	Info::PeerGifts::Delegate _delegate;
	Fn<void(Data::StarGift)> _chosen;
	std::vector<Data::StarGift> _gifts;
	std::vector<View> _views;
	QSize _single;
	int _visibleTop = 0;
	int _visibleBottom = 0;
	bool _loaded = false;

};

CatalogList::CatalogList(
	QWidget *parent,
	not_null<Main::Session*> session,
	Fn<void(Data::StarGift)> chosen)
: RpWidget(parent)
, _delegate(session, Info::PeerGifts::GiftButtonMode::Full)
, _chosen(std::move(chosen))
, _single(_delegate.buttonSize()) {
}

void CatalogList::setGifts(std::vector<Data::StarGift> gifts) {
	_gifts = std::move(gifts);
	_gifts.erase(ranges::remove_if(_gifts, [](const Data::StarGift &gift) {
		return (gift.unique != nullptr);
	}), end(_gifts));
	_loaded = true;
	resizeToWidth(width());
	refreshButtons();
	update();
}

QRect CatalogList::cellRect(int index) const {
	const auto skip = st::giftBoxGiftSkip;
	const auto full = kColumns * _single.width() + (kColumns - 1) * skip.x();
	const auto left = (width() - full) / 2;
	return QRect(
		left + (index % kColumns) * (_single.width() + skip.x()),
		skip.y() * 2 + (index / kColumns) * (_single.height() + skip.y()),
		_single.width(),
		_single.height());
}

int CatalogList::resizeGetHeight(int newWidth) {
	const auto rows = (int(_gifts.size()) + kColumns - 1) / kColumns;
	const auto skip = st::giftBoxGiftSkip.y();
	return skip * 4 + (rows
		? (rows * (_single.height() + skip) - skip)
		: _single.height());
}

void CatalogList::visibleTopBottomUpdated(int visibleTop, int visibleBottom) {
	_visibleTop = visibleTop;
	_visibleBottom = visibleBottom;
	refreshButtons();
}

void CatalogList::refreshButtons() {
	const auto skip = st::giftBoxGiftSkip.y();
	const auto row = _single.height() + skip;
	const auto top = skip * 2;
	const auto rows = (int(_gifts.size()) + kColumns - 1) / kColumns;
	const auto from = std::clamp(
		(_visibleTop - top) / row - kPreloadRows,
		0,
		rows) * kColumns;
	const auto till = std::clamp(
		(_visibleBottom - top) / row + 1 + kPreloadRows,
		0,
		rows) * kColumns;
	const auto count = std::min(till, int(_gifts.size()));
	auto free = std::vector<int>();
	for (auto i = 0; i != int(_views.size()); ++i) {
		auto &view = _views[i];
		if (view.index < from || view.index >= count) {
			view.index = -1;
			view.button->hide();
			free.push_back(i);
		}
	}
	for (auto index = from; index < count; ++index) {
		const auto shown = ranges::any_of(_views, [&](const View &view) {
			return (view.index == index);
		});
		if (shown) {
			continue;
		}
		auto slot = 0;
		if (!free.empty()) {
			slot = free.back();
			free.pop_back();
		} else {
			slot = int(_views.size());
			_views.push_back({
				.button = std::make_unique<Info::PeerGifts::GiftButton>(
					this,
					&_delegate),
			});
		}
		auto &view = _views[slot];
		view.index = index;
		const auto gift = _gifts[index];
		view.button->setDescriptor(
			Info::PeerGifts::GiftTypeStars{ .info = gift },
			Info::PeerGifts::GiftButtonMode::Full);
		view.button->setClickedCallback([=] {
			_chosen(gift);
		});
		view.button->setGeometry(cellRect(index), _delegate.buttonExtend());
		view.button->show();
	}
}

void CatalogList::paintEvent(QPaintEvent *e) {
	auto p = QPainter(this);
	p.fillRect(e->rect(), st::boxDividerBg);
	if (_gifts.empty()) {
		p.setFont(st::normalFont);
		p.setPen(st::windowSubTextFg);
		p.drawText(
			rect(),
			_loaded
				? Lower(u"Couldn't load the gift catalog."_q)
				: Lower(u"Loading\u2026"_q),
			style::al_center);
	}
}

[[nodiscard]] not_null<Ui::Radioenum<Ribbon>*> AddRadio(
		not_null<Ui::VerticalLayout*> container,
		const std::shared_ptr<Ui::RadioenumGroup<Ribbon>> &group,
		Ribbon value,
		const QString &text) {
	return container->add(
		object_ptr<Ui::Radioenum<Ribbon>>(
			container,
			group,
			value,
			Lower(text),
			st::defaultBoxCheckbox),
		st::boxRowPadding + QMargins(0, st::defaultVerticalListSkip, 0, 0));
}

} // namespace

Cell CellFromCombo(Cell cell, const GiftStudio::Combo &combo) {
	cell.kind = CellKind::Unique;
	cell.collection = combo.collection;
	cell.model = combo.model;
	cell.backdrop = combo.backdrop;
	cell.symbol = combo.symbol;
	cell.giftId = 0;
	if (const auto number = ParseNumber(combo.number); number >= 0) {
		cell.number = number;
	}
	if (cell.ribbon == Ribbon::Limited || cell.ribbon == Ribbon::SoldOut) {
		cell.ribbon = Ribbon::Auto;
	}
	return cell;
}

void EditCellBox(not_null<Ui::GenericBox*> box, EditorArgs &&args) {
	struct State {
		Cell draft;
		std::vector<QString> collections;
		Parts parts;
		QString partsFor;
		Tab tab = Tab::Collection;
		QString query;
		bool syncing = false;
		Fn<void()> loadParts;
		Fn<void(bool)> refreshList;
		Fn<void()> syncControls;
		Fn<void()> refresh;
		Fn<void(Cell)> applyUnique;
	};
	const auto state = box->lifetime().make_state<State>();
	state->draft = args.cell;
	if (state->draft.kind == CellKind::Empty) {
		state->draft.kind = CellKind::Unique;
	}
	const auto show = args.show;
	const auto library = args.library;
	const auto studio = args.studio;
	const auto done = args.done;
	const auto session = library->session();

	box->setTitle(rpl::single(Lower(u"Edit gift"_q)));
	box->setWidth(st::boxWideWidth);
	const auto content = box->verticalLayout();

	const auto preview = content->add(
		object_ptr<Preview>(content, library),
		style::margins());
	Ui::AddSkip(content);
	const auto kinds = content->add(
		object_ptr<Ui::SettingsSlider>(content, st::defaultTabsSlider),
		st::boxRowPadding);
	kinds->setSections({
		Lower(u"Collectible"_q),
		Lower(u"Gift"_q),
	});

	const auto uniqueWrap = content->add(
		object_ptr<Ui::SlideWrap<Ui::VerticalLayout>>(
			content,
			object_ptr<Ui::VerticalLayout>(content)));
	const auto unique = uniqueWrap->entity();
	const auto regularWrap = content->add(
		object_ptr<Ui::SlideWrap<Ui::VerticalLayout>>(
			content,
			object_ptr<Ui::VerticalLayout>(content)));
	const auto regular = regularWrap->entity();

	Ui::AddSkip(unique);
	if (studio) {
		Settings::AddButtonWithIcon(
			unique,
			rpl::single(Lower(u"From the studio"_q)),
			st::settingsButton,
			{ &st::menuIconPalette }
		)->setClickedCallback([=] {
			if (const auto combo = studio()) {
				state->applyUnique(CellFromCombo(state->draft, *combo));
			} else {
				ShowTeleToast(
					show,
					Lower(u"Pick a gift in the studio first."_q));
			}
		});
	}
	Settings::AddButtonWithIcon(
		unique,
		rpl::single(Lower(u"From favorites"_q)),
		st::settingsButton,
		{ &st::menuIconFave }
	)->setClickedCallback([=] {
		show->showBox(Box(FavoritesBox, crl::guard(box, [=](Combo combo) {
			state->applyUnique(CellFromCombo(state->draft, combo));
		})));
	});
	Settings::AddButtonWithIcon(
		unique,
		rpl::single(Lower(u"From roll history"_q)),
		st::settingsButton,
		{ &st::menuIconUnique }
	)->setClickedCallback([=] {
		show->showBox(Box(RollHistoryBox, session, crl::guard(box, [=](
				Cell cell) {
			auto copy = state->draft;
			copy.kind = CellKind::Unique;
			copy.collection = cell.collection;
			copy.model = cell.model;
			copy.backdrop = cell.backdrop;
			copy.symbol = cell.symbol;
			copy.number = cell.number;
			copy.giftId = 0;
			state->applyUnique(copy);
		})));
	});
	Ui::AddSkip(unique);

	const auto tabs = unique->add(
		object_ptr<Ui::SettingsSlider>(unique, st::defaultTabsSlider),
		st::boxRowPadding);
	tabs->setSections({
		Lower(u"Collection"_q),
		Lower(u"Model"_q),
		Lower(u"Backdrop"_q),
		Lower(u"Symbol"_q),
	});
	const auto search = unique->add(
		object_ptr<Ui::MultiSelect>(
			unique,
			st::defaultMultiSelect,
			rpl::single(Lower(u"Search"_q))),
		style::margins());
	const auto holder = unique->add(
		object_ptr<Ui::FixedHeightWidget>(
			unique,
			kListedRows * RowHeight()),
		style::margins());
	const auto scroll = Ui::CreateChild<Ui::ScrollArea>(
		holder,
		st::boxScroll);
	const auto list = scroll->setOwnedWidget(
		object_ptr<PickerList>(scroll)).data();
	holder->widthValue() | rpl::on_next([=](int width) {
		scroll->setGeometry(0, 0, width, holder->height());
		list->resizeToWidth(width);
	}, holder->lifetime());
	Ui::AddSkip(unique);
	const auto numberField = unique->add(
		object_ptr<Ui::InputField>(
			unique,
			st::defaultInputField,
			rpl::single(Lower(u"Number"_q)),
			QString::number(state->draft.number)),
		st::boxRowPadding);
	numberField->setMaxLength(kMaxNumberLength);

	const auto ribbon = std::make_shared<Ui::RadioenumGroup<Ribbon>>(
		state->draft.ribbon);
	Ui::AddSkip(unique);
	Ui::AddSubsectionTitle(unique, rpl::single(Lower(u"Ribbon"_q)));
	AddRadio(unique, ribbon, Ribbon::Auto, u"Number"_q);
	AddRadio(unique, ribbon, Ribbon::None, u"None"_q);
	AddRadio(unique, ribbon, Ribbon::Custom, u"Custom text"_q);
	Ui::AddSkip(unique);
	const auto pinned = unique->add(
		object_ptr<Ui::Checkbox>(
			unique,
			Lower(u"Pinned"_q),
			state->draft.pinned,
			st::defaultBoxCheckbox),
		st::boxRowPadding);

	Ui::AddSkip(regular);
	Settings::AddButtonWithIcon(
		regular,
		rpl::single(Lower(u"Choose a gift"_q)),
		st::settingsButton,
		{ &st::menuIconGiftPremium }
	)->setClickedCallback([=] {
		show->showBox(Box(CatalogBox, library, crl::guard(box, [=](
				Data::StarGift gift) {
			auto &draft = state->draft;
			draft.kind = CellKind::Regular;
			draft.giftId = gift.id;
			draft.ribbon = AutoRibbon(gift);
			state->syncControls();
			state->refresh();
		})));
	});
	const auto chosenLabel = regular->add(
		object_ptr<Ui::FlatLabel>(regular, QString(), st::boxDividerLabel),
		st::boxRowPadding);
	Ui::AddSkip(regular);
	const auto price = regular->add(
		object_ptr<Ui::Checkbox>(
			regular,
			Lower(u"Show the price"_q),
			state->draft.price,
			st::defaultBoxCheckbox),
		st::boxRowPadding);
	Ui::AddSkip(regular);
	Ui::AddSubsectionTitle(regular, rpl::single(Lower(u"Ribbon"_q)));
	AddRadio(regular, ribbon, Ribbon::None, u"None"_q);
	AddRadio(regular, ribbon, Ribbon::Limited, u"Limited"_q);
	AddRadio(regular, ribbon, Ribbon::SoldOut, u"Sold out"_q);
	AddRadio(regular, ribbon, Ribbon::Custom, u"Custom text"_q);

	const auto textWrap = content->add(
		object_ptr<Ui::SlideWrap<Ui::InputField>>(
			content,
			object_ptr<Ui::InputField>(
				content,
				st::defaultInputField,
				rpl::single(Lower(u"Ribbon text"_q)),
				state->draft.ribbonText),
			st::boxRowPadding));
	const auto ribbonField = textWrap->entity();
	ribbonField->setMaxLength(kMaxRibbon);
	Ui::AddSkip(content);
	const auto colorRow = content->add(
		object_ptr<Ui::FixedHeightWidget>(
			content,
			style::ConvertScale(36)),
		st::boxRowPadding);
	const auto swatch = Ui::CreateChild<ColorSwatch>(
		colorRow,
		Lower(u"Ribbon colour"_q));
	const auto reset = Ui::CreateChild<Ui::LinkButton>(
		colorRow,
		Lower(u"Default colour"_q));
	colorRow->widthValue() | rpl::on_next([=](int width) {
		const auto height = colorRow->height();
		swatch->setGeometry(0, 0, width / 2, height);
		reset->moveToRight(0, (height - reset->height()) / 2, width);
	}, colorRow->lifetime());
	Ui::AddSkip(content);
	const auto hidden = content->add(
		object_ptr<Ui::Checkbox>(
			content,
			Lower(u"Hidden from the profile"_q),
			state->draft.hidden,
			st::defaultBoxCheckbox),
		st::boxRowPadding);
	Ui::AddSkip(content);

	state->refresh = [=] {
		const auto &draft = state->draft;
		if (draft.kind == CellKind::Unique
			&& (state->partsFor != draft.collection
				|| draft.collection.isEmpty())) {
			preview->setStatus(Lower(u"Loading\u2026"_q));
		} else {
			preview->setCell(draft);
		}
		const auto custom = (draft.ribbon == Ribbon::Custom);
		textWrap->toggle(custom, anim::type::normal);
		const auto overridden = draft.ribbonColor.isValid();
		const auto look = ComputeRibbon(draft, preview->resolved());
		swatch->setColor(overridden
			? draft.ribbonColor
			: look.bg1.isValid()
			? look.bg1
			: st::windowActiveTextFg->c);
		reset->setVisible(overridden);
		const auto gift = draft.giftId
			? library->findGift(draft.giftId)
			: std::nullopt;
		chosenLabel->setText(gift
			? GiftLabel(*gift)
			: Lower(u"No gift chosen yet."_q));
	};

	state->syncControls = [=] {
		state->syncing = true;
		const auto &draft = state->draft;
		const auto isUnique = (draft.kind != CellKind::Regular);
		kinds->setActiveSectionFast(isUnique ? 0 : 1);
		uniqueWrap->toggle(isUnique, anim::type::instant);
		regularWrap->toggle(!isUnique, anim::type::instant);
		ribbon->setValue(draft.ribbon);
		pinned->setChecked(draft.pinned);
		price->setChecked(draft.price);
		hidden->setChecked(draft.hidden);
		if (ParseNumber(numberField->getLastText()) != draft.number) {
			numberField->setText(QString::number(draft.number));
		}
		state->syncing = false;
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
		const auto &draft = state->draft;
		const auto &parts = state->parts;
		const auto ready = (state->partsFor == draft.collection);
		auto selected = -1;
		switch (state->tab) {
		case Tab::Collection: {
			rows = CollectionRows(state->collections, query);
			const auto current = CollectionBase(draft.collection);
			const auto &collections = state->collections;
			const auto i = ranges::find(collections, current);
			if (i != end(collections)) {
				selected = int(i - begin(collections));
			}
		} break;
		case Tab::Model:
			if (ready) {
				for (auto i = 0; i != int(parts.models.size()); ++i) {
					const auto &model = parts.models[i];
					add(
						model.name,
						(model.custom
							? std::nullopt
							: std::make_optional(RarityValue(model))),
						i);
				}
				selected = FindModel(parts.models, draft.model);
			}
			break;
		case Tab::Backdrop:
			if (ready) {
				for (auto i = 0; i != int(parts.backdrops.size()); ++i) {
					add(
						parts.backdrops[i].name,
						parts.backdrops[i].permille,
						i);
				}
				selected = IndexOf(parts.backdrops, draft.backdrop);
			}
			break;
		case Tab::Symbol:
			if (ready) {
				for (auto i = 0; i != int(parts.symbols.size()); ++i) {
					add(parts.symbols[i].name, parts.symbols[i].permille, i);
				}
				selected = IndexOf(parts.symbols, draft.symbol);
			}
			break;
		}
		list->setRows(std::move(rows), selected);
		if (scrollToSelected) {
			scroll->scrollToY(
				list->selectedTop() - (scroll->height() - RowHeight()) / 2);
		}
	};
	list->setPreview([=](QPainter &p, QRect rect, int index) {
		const auto &parts = state->parts;
		const auto &collection = state->draft.collection;
		switch (state->tab) {
		case Tab::Collection:
			if (index < int(state->collections.size())) {
				PaintImagePreview(
					p,
					rect,
					PreviewKind::Gift,
					state->collections[index],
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
					collection,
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
					AssetCollection(collection, parts.symbols[index]),
					parts.symbols[index].name,
					list,
					st::windowSubTextFg->c);
			}
			break;
		}
	});

	state->loadParts = [=] {
		const auto collection = state->draft.collection;
		if (collection.isEmpty() || state->partsFor == collection) {
			return;
		}
		library->parts(collection, crl::guard(box, [=](const Parts &parts) {
			if (state->draft.collection != collection) {
				return;
			}
			state->parts = parts;
			state->partsFor = collection;
			auto &draft = state->draft;
			FixModel(draft.model, parts.models);
			FixName(draft.backdrop, parts.backdrops);
			FixName(draft.symbol, parts.symbols);
			state->refreshList(false);
			state->refresh();
		}), crl::guard(box, [=] {
			if (state->draft.collection == collection) {
				preview->setStatus(
					Lower(u"Couldn't load this gift from api.changes.tg."_q));
			}
		}));
	};

	state->applyUnique = [=](Cell cell) {
		state->draft = std::move(cell);
		state->syncControls();
		state->loadParts();
		state->refreshList(true);
		state->refresh();
	};

	const auto choose = [=](int index) {
		auto &draft = state->draft;
		const auto &parts = state->parts;
		switch (state->tab) {
		case Tab::Collection:
			if (index >= 0
				&& index < int(state->collections.size())
				&& (state->collections[index]
					!= CollectionBase(draft.collection))) {
				draft.collection = state->collections[index];
				state->loadParts();
			}
			break;
		case Tab::Model:
			if (index >= 0 && index < int(parts.models.size())) {
				draft.model = parts.models[index].key();
			}
			break;
		case Tab::Backdrop:
			if (index >= 0 && index < int(parts.backdrops.size())) {
				draft.backdrop = parts.backdrops[index].name;
			}
			break;
		case Tab::Symbol:
			if (index >= 0 && index < int(parts.symbols.size())) {
				draft.symbol = parts.symbols[index].name;
			}
			break;
		}
		state->refreshList(false);
		state->refresh();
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
		state->refreshList(true);
	}, tabs->lifetime());

	kinds->sectionActivated() | rpl::on_next([=](int section) {
		if (state->syncing) {
			return;
		}
		auto &draft = state->draft;
		draft.kind = section ? CellKind::Regular : CellKind::Unique;
		if (draft.kind == CellKind::Regular) {
			if (draft.ribbon == Ribbon::Auto) {
				const auto gift = draft.giftId
					? library->findGift(draft.giftId)
					: std::nullopt;
				draft.ribbon = gift ? AutoRibbon(*gift) : Ribbon::None;
			}
			draft.pinned = false;
		} else if (draft.ribbon == Ribbon::Limited
			|| draft.ribbon == Ribbon::SoldOut) {
			draft.ribbon = Ribbon::Auto;
		}
		state->syncControls();
		state->refresh();
	}, kinds->lifetime());

	ribbon->setChangedCallback([=](Ribbon value) {
		if (!state->syncing) {
			state->draft.ribbon = value;
			state->refresh();
		}
	});
	ribbonField->changes() | rpl::on_next([=] {
		state->draft.ribbonText = ribbonField->getLastText().trimmed();
		state->refresh();
	}, ribbonField->lifetime());
	numberField->changes() | rpl::on_next([=] {
		if (state->syncing) {
			return;
		}
		const auto number = ParseNumber(numberField->getLastText());
		if (number >= 0 && number != state->draft.number) {
			state->draft.number = number;
			state->refresh();
		}
	}, numberField->lifetime());
	pinned->checkedChanges() | rpl::on_next([=](bool checked) {
		if (!state->syncing) {
			state->draft.pinned = checked;
			state->refresh();
		}
	}, pinned->lifetime());
	price->checkedChanges() | rpl::on_next([=](bool checked) {
		if (!state->syncing) {
			state->draft.price = checked;
			state->refresh();
		}
	}, price->lifetime());
	hidden->checkedChanges() | rpl::on_next([=](bool checked) {
		if (!state->syncing) {
			state->draft.hidden = checked;
			state->refresh();
		}
	}, hidden->lifetime());
	swatch->setClickedCallback([=] {
		show->showBox(Box(
			ColorPickerBox,
			Lower(u"Ribbon colour"_q),
			swatch->color(),
			crl::guard(box, [=](QColor color) {
				state->draft.ribbonColor = color;
				state->refresh();
			})));
	});
	reset->setClickedCallback([=] {
		state->draft.ribbonColor = QColor();
		state->refresh();
	});

	box->addButton(tr::lng_settings_save(), [=] {
		const auto &draft = state->draft;
		if (draft.kind == CellKind::Regular && !draft.giftId) {
			ShowTeleToast(show, Lower(u"Choose a gift from the catalog."_q));
			return;
		} else if (draft.kind == CellKind::Unique
			&& (draft.collection.isEmpty()
				|| draft.model.isEmpty()
				|| draft.backdrop.isEmpty()
				|| draft.symbol.isEmpty())) {
			ShowTeleToast(show, Lower(u"The parts are still loading."_q));
			return;
		}
		auto result = draft;
		if (result.kind == CellKind::Regular) {
			result.collection = result.model = QString();
			result.backdrop = result.symbol = QString();
			result.pinned = false;
		} else {
			result.giftId = 0;
		}
		done(result);
		box->closeBox();
	});
	box->addButton(tr::lng_cancel(), [=] {
		box->closeBox();
	});

	state->syncControls();
	textWrap->toggle(
		state->draft.ribbon == Ribbon::Custom,
		anim::type::instant);
	state->refresh();
	library->catalog(crl::guard(box, [=](const std::vector<Data::StarGift> &) {
		state->refresh();
	}));
	library->collections(crl::guard(box, [=](
			const std::vector<QString> &collections) {
		state->collections = collections;
		auto &draft = state->draft;
		if (draft.collection.isEmpty() && !collections.empty()) {
			draft.collection = collections.front();
		}
		state->loadParts();
		state->refreshList(true);
		state->refresh();
	}), crl::guard(box, [=] {
		if (state->draft.kind == CellKind::Unique) {
			preview->setStatus(
				Lower(u"Couldn't load gifts from api.changes.tg."_q));
		}
	}));
}

void CatalogBox(
		not_null<Ui::GenericBox*> box,
		std::shared_ptr<Library> library,
		Fn<void(Data::StarGift)> chosen) {
	box->setTitle(rpl::single(Lower(u"Choose a gift"_q)));
	box->setWidth(st::boxWideWidth);
	const auto list = box->addRow(
		object_ptr<CatalogList>(
			box,
			library->session(),
			crl::guard(box, [=](Data::StarGift gift) {
				chosen(gift);
				box->closeBox();
			})),
		style::margins());
	library->catalog(crl::guard(list, [=](
			const std::vector<Data::StarGift> &gifts) {
		list->setGifts(gifts);
	}));
	box->addButton(tr::lng_cancel(), [=] {
		box->closeBox();
	});
}

void RollHistoryBox(
		not_null<Ui::GenericBox*> box,
		not_null<Main::Session*> session,
		Fn<void(Cell)> chosen) {
	box->setTitle(rpl::single(Lower(u"Roll history"_q)));
	box->setWidth(st::boxWideWidth);
	const auto content = box->verticalLayout();
	const auto list = FakeUpgrades(session);
	if (list.empty()) {
		content->add(
			object_ptr<Ui::FlatLabel>(
				content,
				Lower(u"Fake upgrades show up here."_q),
				st::boxDividerLabel),
			st::boxRowPadding);
	}
	for (const auto &unique : list) {
		const auto cell = CellFromUnique(*unique);
		const auto button = content->add(object_ptr<Ui::SettingsButton>(
			content,
			rpl::single(Data::UniqueGiftName(*unique)),
			st::settingsButtonNoIcon));
		button->setClickedCallback([=] {
			chosen(cell);
			box->closeBox();
		});
		content->add(
			object_ptr<Ui::FlatLabel>(
				content,
				QStringList{
					cell.model,
					cell.backdrop,
					cell.symbol,
				}.join(u", "_q),
				st::boxDividerLabel),
			st::boxRowPadding);
	}
	box->addButton(tr::lng_close(), [=] {
		box->closeBox();
	});
}

void RibbonTextBox(
		not_null<Ui::GenericBox*> box,
		QString text,
		Fn<void(QString)> done) {
	box->setTitle(rpl::single(Lower(u"Ribbon text"_q)));
	const auto field = box->addRow(object_ptr<Ui::InputField>(
		box,
		st::defaultInputField,
		rpl::single(Lower(u"Empty brings the default back"_q)),
		text));
	field->setMaxLength(kMaxRibbon);
	const auto save = [=] {
		done(field->getLastText().trimmed());
		box->closeBox();
	};
	field->submits() | rpl::on_next([=](Qt::KeyboardModifiers) {
		save();
	}, field->lifetime());
	box->setFocusCallback([=] {
		field->setFocusFast();
	});
	box->addButton(tr::lng_settings_save(), save);
	box->addButton(tr::lng_cancel(), [=] {
		box->closeBox();
	});
}

} // namespace Tele::GiftGrid
