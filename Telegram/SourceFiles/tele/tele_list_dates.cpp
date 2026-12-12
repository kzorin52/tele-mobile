#include "tele/tele_list_dates.h"

#include "api/api_premium.h"
#include "base/unixtime.h"
#include "data/data_forum_topic.h"
#include "data/data_peer.h"
#include "data/data_saved_sublist.h"
#include "data/data_session.h"
#include "data/data_star_gift.h"
#include "info/info_controller.h"
#include "info/peer_gifts/info_peer_gifts_widget.h"
#include "lang/lang_keys.h"
#include "lang/lang_tag.h"
#include "main/main_session.h"
#include "mtproto/sender.h"
#include "storage/storage_facade.h"
#include "storage/storage_shared_media.h"
#include "tele/tele_lowercase.h"
#include "tele/tele_options.h"
#include "ui/boxes/calendar_box.h"
#include "ui/widgets/labels.h"
#include "ui/widgets/menu/menu_add_action_callback.h"
#include "ui/wrap/vertical_layout.h"
#include "ui/painter.h"
#include "ui/rp_widget.h"
#include "window/window_session_controller.h"
#include "styles/style_credits.h"
#include "styles/style_layers.h"
#include "styles/style_menu_icons.h"
#include "styles/style_widgets.h"

namespace Tele {
namespace {

constexpr auto kGiftsPerPage = 100;

struct DateRange {
	QDate from;
	QDate till;

	[[nodiscard]] bool empty() const {
		return !from.isValid();
	}
	[[nodiscard]] TimeId start() const {
		return base::unixtime::serialize(QDateTime(from, QTime(0, 0)));
	}
	[[nodiscard]] TimeId end() const {
		return base::unixtime::serialize(
			QDateTime(till.addDays(1), QTime(0, 0)));
	}
	[[nodiscard]] bool contains(TimeId date) const {
		return (date >= start()) && (date < end());
	}

	friend inline bool operator==(
		const DateRange &,
		const DateRange &) = default;
};

struct MediaKey {
	Main::Session *session = nullptr;
	PeerId peerId = 0;
	MsgId topicRootId = 0;
	PeerId monoforumPeerId = 0;
	Storage::SharedMediaType type = Storage::SharedMediaType::kCount;

	friend inline auto operator<=>(
		const MediaKey &,
		const MediaKey &) = default;
	friend inline bool operator==(
		const MediaKey &,
		const MediaKey &) = default;
};

[[nodiscard]] QString FormatDay(QDate date, bool year) {
	const auto month = Lang::MonthSmall(date.month())(tr::now);
	const auto day = QString::number(date.day());
	return year
		? tr::lng_month_day_year(
			tr::now,
			lt_month,
			month,
			lt_day,
			day,
			lt_year,
			QString::number(date.year()))
		: tr::lng_month_day(tr::now, lt_month, month, lt_day, day);
}

[[nodiscard]] QString FormatRange(DateRange range) {
	if (range.from == range.till) {
		return FormatDay(range.from, true);
	}
	const auto sameYear = (range.from.year() == range.till.year());
	return FormatDay(range.from, !sameYear)
		+ QString::fromUtf8(" \xe2\x80\x93 ")
		+ FormatDay(range.till, true);
}

void ChooseDateRange(
		std::shared_ptr<Ui::Show> show,
		DateRange current,
		Fn<void(DateRange)> done) {
	const auto today = QDate::currentDate();
	const auto highlighted = current.empty() ? today : current.till;
	const auto selected = std::make_shared<std::optional<bool>>();
	const auto selectionChanged = [=](
			not_null<Ui::CalendarBox*> box,
			std::optional<int> count) {
		if (!count.has_value()) {
			*selected = std::nullopt;
			return;
		}
		const auto has = (*count > 0);
		if (*selected == has) {
			return;
		}
		*selected = has;
		box->clearButtons();
		box->addButton(tr::lng_cancel() | rpl::map(Lower), [=] {
			box->toggleSelectionMode(false);
		});
		if (has) {
			box->addLeftButton(rpl::single(Lower(u"Show these days"_q)), [=] {
				const auto from = box->selectedFirstDate();
				const auto till = box->selectedLastDate();
				if (from.isValid() && till.isValid()) {
					done({ from, till });
					box->closeBox();
				}
			});
		}
	};
	show->show(Box<Ui::CalendarBox>(Ui::CalendarBoxArgs{
		.month = highlighted,
		.highlighted = highlighted,
		.callback = [=](QDate date, Fn<void()> close) {
			done({ date, date });
			close();
		},
		.maxDate = today,
		.allowsSelection = true,
		.selectionChanged = selectionChanged,
	}));
}

class DatesBar final : public Ui::RpWidget {
public:
	DatesBar(QWidget *parent, bool idleShown);

	void setIdle();
	void setLoading(int count, TimeId oldest);
	void setActive(DateRange range);
	[[nodiscard]] int naturalWidth() const;

	Fn<void()> choose;
	Fn<void()> cancel;
	Fn<void()> clear;

protected:
	int resizeGetHeight(int newWidth) override;
	void paintEvent(QPaintEvent *e) override;
	void mouseMoveEvent(QMouseEvent *e) override;
	void mousePressEvent(QMouseEvent *e) override;
	void mouseReleaseEvent(QMouseEvent *e) override;
	void leaveEventHook(QEvent *e) override;

private:
	enum class Mode {
		Idle,
		Loading,
		Active,
	};
	enum class Part {
		None,
		Choose,
		Cancel,
		Clear,
	};

	void refresh();
	void layout(int width);
	void setOver(Part part);
	[[nodiscard]] Part partAt(QPoint point) const;
	[[nodiscard]] int chipHeight() const;

	const bool _idleShown = false;
	Mode _mode = Mode::Idle;
	QString _text;
	QString _link;
	QString _cross;
	QRect _icon;
	QRect _textRect;
	QRect _linkRect;
	QRect _chipRect;
	QRect _clearRect;
	Part _over = Part::None;
	Part _pressed = Part::None;

};

DatesBar::DatesBar(QWidget *parent, bool idleShown)
: RpWidget(parent)
, _idleShown(idleShown)
, _cross(QString::fromUtf8("\xe2\x9c\x95")) {
	setMouseTracking(true);
	setIdle();
}

void DatesBar::setIdle() {
	_mode = Mode::Idle;
	_text = Lower(u"Filter by date"_q);
	_link = QString();
	refresh();
}

void DatesBar::setLoading(int count, TimeId oldest) {
	_mode = Mode::Loading;
	_text = oldest
		? Lower(u"Loaded %1 \u00b7 now at %2"_q).arg(
			Lang::FormatCountDecimal(count),
			LowerOnly(FormatDay(base::unixtime::parse(oldest).date(), true)))
		: LowerOnly(tr::lng_contacts_loading(tr::now));
	_link = LowerOnly(tr::lng_cancel(tr::now));
	refresh();
}

void DatesBar::setActive(DateRange range) {
	_mode = Mode::Active;
	_text = FormatRange(range);
	_link = QString();
	refresh();
}

int DatesBar::chipHeight() const {
	const auto padding = st::giftBoxTabPadding;
	return st::normalFont->height + padding.top() + padding.bottom();
}

int DatesBar::naturalWidth() const {
	const auto margin = st::giftBoxResaleTabsMargin;
	const auto padding = st::giftBoxTabPadding;
	const auto &font = st::normalFont;
	auto result = margin.left() + margin.right();
	switch (_mode) {
	case Mode::Idle:
		result += st::menuIconSchedule.width() + font->width(_text);
		break;
	case Mode::Loading:
		result += font->width(_text) + font->spacew * 4 + font->width(_link);
		break;
	case Mode::Active:
		result += padding.left()
			+ font->width(_text)
			+ font->spacew * 2
			+ font->width(_cross)
			+ padding.right();
		break;
	}
	return result;
}

void DatesBar::refresh() {
	setOver(Part::None);
	resizeToWidth(width());
	setVisible(height() > 0);
	update();
}

int DatesBar::resizeGetHeight(int newWidth) {
	if (_mode == Mode::Idle && !_idleShown) {
		return 0;
	}
	layout(newWidth);
	const auto margin = st::giftBoxResaleTabsMargin;
	return margin.top() + chipHeight() + margin.top();
}

void DatesBar::layout(int width) {
	const auto margin = st::giftBoxResaleTabsMargin;
	const auto padding = st::giftBoxTabPadding;
	const auto &font = st::normalFont;
	const auto top = margin.top();
	const auto height = chipHeight();
	const auto left = margin.left();
	const auto available = std::max(width - left - margin.right(), 0);
	_icon = _textRect = _linkRect = _chipRect = _clearRect = QRect();
	switch (_mode) {
	case Mode::Idle: {
		const auto &icon = st::menuIconSchedule;
		_icon = QRect(
			left,
			top + (height - icon.height()) / 2,
			icon.width(),
			icon.height());
		_textRect = QRect(
			left + icon.width(),
			top,
			std::min(font->width(_text), available - icon.width()),
			height);
	} break;
	case Mode::Loading: {
		const auto linkWidth = font->width(_link);
		_linkRect = QRect(
			left + available - linkWidth,
			top,
			linkWidth,
			height);
		_textRect = QRect(
			left,
			top,
			std::max(available - linkWidth - font->spacew * 4, 0),
			height);
	} break;
	case Mode::Active: {
		const auto crossWidth = font->spacew * 2
			+ font->width(_cross)
			+ padding.right();
		const auto textWidth = std::min(
			font->width(_text),
			std::max(available - padding.left() - crossWidth, 0));
		_chipRect = QRect(
			left,
			top,
			padding.left() + textWidth + crossWidth,
			height);
		_textRect = QRect(left + padding.left(), top, textWidth, height);
		_clearRect = QRect(
			_textRect.x() + _textRect.width(),
			top,
			crossWidth,
			height);
	} break;
	}
}

void DatesBar::paintEvent(QPaintEvent *e) {
	auto p = QPainter(this);
	auto hq = PainterHighQualityEnabler(p);
	const auto &font = st::normalFont;
	const auto drawText = [&](
			const QRect &rect,
			const QString &text,
			bool underline,
			style::align align) {
		p.setFont(underline ? font->underline() : font);
		p.drawText(rect, font->elided(text, rect.width()), align);
	};
	switch (_mode) {
	case Mode::Idle: {
		st::menuIconSchedule.paint(p, _icon.topLeft(), width());
		p.setPen(st::windowActiveTextFg);
		drawText(_textRect, _text, _over == Part::Choose, style::al_left);
	} break;
	case Mode::Loading: {
		p.setPen(st::windowSubTextFg);
		drawText(_textRect, _text, false, style::al_left);
		p.setPen(st::windowActiveTextFg);
		drawText(_linkRect, _link, _over == Part::Cancel, style::al_left);
	} break;
	case Mode::Active: {
		p.setPen(Qt::NoPen);
		p.setBrush(st::giftBoxTabBgActive);
		const auto radius = _chipRect.height() / 2.;
		p.drawRoundedRect(_chipRect, radius, radius);
		p.setPen(st::giftBoxTabFgActive);
		drawText(_textRect, _text, _over == Part::Choose, style::al_left);
		p.setOpacity((_over == Part::Clear) ? 1. : 0.6);
		drawText(
			_clearRect.marginsRemoved(
				{ 0, 0, st::giftBoxTabPadding.right(), 0 }),
			_cross,
			false,
			style::al_right);
	} break;
	}
}

DatesBar::Part DatesBar::partAt(QPoint point) const {
	switch (_mode) {
	case Mode::Idle:
		return _icon.united(_textRect).contains(point)
			? Part::Choose
			: Part::None;
	case Mode::Loading:
		return _linkRect.contains(point) ? Part::Cancel : Part::None;
	case Mode::Active:
		return _clearRect.contains(point)
			? Part::Clear
			: _chipRect.contains(point)
			? Part::Choose
			: Part::None;
	}
	return Part::None;
}

void DatesBar::setOver(Part part) {
	if (_over == part) {
		return;
	}
	_over = part;
	setCursor((part == Part::None) ? style::cur_default : style::cur_pointer);
	update();
}

void DatesBar::mouseMoveEvent(QMouseEvent *e) {
	setOver(partAt(e->pos()));
}

void DatesBar::mousePressEvent(QMouseEvent *e) {
	if (e->button() == Qt::LeftButton) {
		_pressed = partAt(e->pos());
	}
}

void DatesBar::mouseReleaseEvent(QMouseEvent *e) {
	if (e->button() != Qt::LeftButton) {
		return;
	}
	const auto pressed = std::exchange(_pressed, Part::None);
	if (pressed == Part::None || pressed != partAt(e->pos())) {
		return;
	}
	const auto callback = (pressed == Part::Choose)
		? choose
		: (pressed == Part::Cancel)
		? cancel
		: clear;
	if (callback) {
		callback();
	}
}

void DatesBar::leaveEventHook(QEvent *e) {
	setOver(Part::None);
}

[[nodiscard]] base::flat_map<MediaKey, DateRange> &MediaRanges() {
	static auto result = base::flat_map<MediaKey, DateRange>();
	return result;
}

[[nodiscard]] rpl::event_stream<MediaKey> &MediaChanges() {
	static auto result = rpl::event_stream<MediaKey>();
	return result;
}

[[nodiscard]] DateRange LookupMedia(const MediaKey &key) {
	const auto &ranges = MediaRanges();
	const auto i = ranges.find(key);
	return (i != end(ranges)) ? i->second : DateRange();
}

[[nodiscard]] std::optional<MediaKey> MediaKeyFor(
		not_null<Info::AbstractController*> controller) {
	const auto section = controller->section();
	const auto key = controller->key();
	const auto peer = key.peer();
	if (section.type() != Info::Section::Type::Media || !peer) {
		return std::nullopt;
	}
	const auto topic = key.topic();
	const auto sublist = key.sublist();
	return MediaKey{
		.session = &peer->session(),
		.peerId = peer->id,
		.topicRootId = topic ? topic->rootId() : MsgId(),
		.monoforumPeerId = sublist ? sublist->sublistPeer()->id : PeerId(),
		.type = section.mediaType(),
	};
}

void SetMediaRange(const MediaKey &key, PeerId migratedId, DateRange range) {
	auto &ranges = MediaRanges();
	for (const auto peerId : { key.peerId, migratedId }) {
		if (!peerId) {
			continue;
		}
		auto copy = key;
		copy.peerId = peerId;
		if (range.empty()) {
			ranges.remove(copy);
		} else {
			ranges[copy] = range;
		}
		key.session->storage().unload(Storage::SharedMediaUnloadThread(
			peerId,
			key.topicRootId,
			key.monoforumPeerId));
	}
	MediaChanges().fire_copy(key);
}

void ChooseMediaRange(
		not_null<Ui::RpWidget*> widget,
		not_null<Info::AbstractController*> controller,
		const MediaKey &key) {
	const auto migratedId = controller->migratedPeerId();
	ChooseDateRange(
		controller->uiShow(),
		LookupMedia(key),
		crl::guard(widget, [=](DateRange range) {
			SetMediaRange(key, migratedId, range);
		}));
}

} // namespace

void ListDatesDelegate::peerListSetRowHidden(
		not_null<PeerListRow*> row,
		bool hidden) {
	if (hidden) {
		_hiddenByOthers.emplace(row->id());
	} else {
		_hiddenByOthers.remove(row->id());
	}
	PeerListContentDelegateShow::peerListSetRowHidden(
		row,
		hidden || (_hides && _hides(row)));
}

void ListDatesDelegate::peerListRefreshRows() {
	if (_hides) {
		const auto count = peerListFullRowsCount();
		for (auto i = 0; i != count; ++i) {
			const auto row = peerListRowAt(i);
			const auto hidden = _hiddenByOthers.contains(row->id())
				|| _hides(row);
			if (row->hidden() != hidden) {
				PeerListContentDelegateShow::peerListSetRowHidden(
					row,
					hidden);
			}
		}
	}
	PeerListContentDelegateShow::peerListRefreshRows();
	if (const auto pending = base::take(_slicePending)) {
		if (_sliceDone) {
			_sliceDone(*pending);
		}
	}
}

void ListDatesDelegate::setDatesFilter(
		Fn<bool(not_null<PeerListRow*>)> hides,
		Fn<void(bool)> sliceDone) {
	_hides = std::move(hides);
	_sliceDone = std::move(sliceDone);
}

void ListDatesDelegate::sliceStarted(bool allLoaded) {
	_slicePending = allLoaded;
}

void SetupCreditsDates(CreditsDatesDescriptor &&descriptor) {
	if (!ListDates()) {
		return;
	}
	struct State {
		DateRange range;
		bool loading = false;
		bool allLoaded = false;
	};
	const auto container = descriptor.container;
	const auto delegate = descriptor.delegate;
	const auto show = descriptor.show;
	const auto date = descriptor.date;
	const auto skipRequest = descriptor.skipRequest;
	const auto requestNext = descriptor.requestNext;
	const auto state = container->lifetime().make_state<State>();
	state->allLoaded = descriptor.allLoaded;

	const auto bar = container->insert(
		std::max(container->count() - 2, 0),
		object_ptr<DatesBar>(container, true));
	const auto rowDate = [=](not_null<PeerListRow*> row) {
		return base::unixtime::serialize(date(row));
	};
	const auto step = [=] {
		if (!state->loading) {
			return;
		}
		const auto count = delegate->peerListFullRowsCount();
		const auto oldest = count
			? rowDate(delegate->peerListRowAt(count - 1))
			: TimeId();
		if (state->allLoaded
			|| (count && oldest < state->range.start())) {
			state->loading = false;
			bar->setActive(state->range);
			return;
		}
		bar->setLoading(count, oldest);
		if (!skipRequest()) {
			requestNext();
		}
	};
	const auto apply = [=](DateRange range) {
		state->range = range;
		state->loading = !range.empty();
		delegate->peerListRefreshRows();
		if (range.empty()) {
			bar->setIdle();
		} else {
			step();
		}
	};
	delegate->setDatesFilter([=](not_null<PeerListRow*> row) {
		return !state->range.empty() && !state->range.contains(rowDate(row));
	}, [=](bool allLoaded) {
		state->allLoaded = allLoaded;
		step();
	});
	bar->choose = [=] {
		ChooseDateRange(show, state->range, crl::guard(bar, apply));
	};
	bar->cancel = bar->clear = [=] {
		apply({});
	};
}

void CreditsSliceStarted(
		not_null<PeerListDelegate*> delegate,
		bool allLoaded) {
	if (const auto dated = dynamic_cast<ListDatesDelegate*>(delegate.get())) {
		dated->sliceStarted(allLoaded);
	}
}

struct GiftListDates::State {
	State(
		not_null<Ui::RpWidget*> parent,
		not_null<Window::SessionController*> window,
		not_null<PeerData*> peer,
		Fn<void()> changed);

	void choose();
	void apply(DateRange value);
	void reset();
	void load();
	void done(const MTPpayments_SavedStarGifts &result);
	void applyUpdate(const Data::GiftUpdate &update);
	void applyUpdate(const Data::GiftsUpdate &update);

	const not_null<Window::SessionController*> window;
	const not_null<PeerData*> peer;
	const Fn<void()> changed;
	MTP::Sender api;
	DateRange range;
	std::optional<Info::PeerGifts::Descriptor> descriptor;
	std::vector<Data::SavedStarGift> items;
	QString offset;
	TimeId oldest = 0;
	mtpRequestId requestId = 0;
	bool loaded = false;
	base::unique_qptr<DatesBar> bar;
	rpl::lifetime lifetime;
};

GiftListDates::State::State(
	not_null<Ui::RpWidget*> parent,
	not_null<Window::SessionController*> window,
	not_null<PeerData*> peer,
	Fn<void()> changed)
: window(window)
, peer(peer)
, changed(std::move(changed))
, api(&peer->session().mtp())
, bar(base::make_unique_q<DatesBar>(parent, false)) {
	bar->choose = [=] {
		choose();
	};
	bar->cancel = bar->clear = [=] {
		apply({});
	};
	peer->owner().giftUpdates(
	) | rpl::on_next([=](const Data::GiftUpdate &update) {
		applyUpdate(update);
	}, lifetime);
	peer->owner().giftsUpdates(
	) | rpl::on_next([=](const Data::GiftsUpdate &update) {
		applyUpdate(update);
	}, lifetime);
}

void GiftListDates::State::choose() {
	ChooseDateRange(
		window->uiShow(),
		range,
		crl::guard(bar.get(), [=](DateRange value) { apply(value); }));
}

void GiftListDates::State::apply(DateRange value) {
	range = value;
	reset();
	if (range.empty()) {
		bar->setIdle();
	} else {
		bar->setActive(range);
	}
	changed();
}

void GiftListDates::State::reset() {
	api.request(base::take(requestId)).cancel();
	items.clear();
	offset = QString();
	oldest = 0;
	loaded = false;
}

void GiftListDates::State::load() {
	if (requestId || loaded || range.empty() || !descriptor) {
		return;
	}
	const auto filter = descriptor->filter;
	const auto collectionId = descriptor->collectionId;
	using Flag = MTPpayments_GetSavedStarGifts::Flag;
	requestId = api.request(MTPpayments_GetSavedStarGifts(
		MTP_flags((filter.sortByValue ? Flag::f_sort_by_value : Flag())
			| (filter.skipLimited ? Flag::f_exclude_unupgradable : Flag())
			| (filter.skipUpgradable ? Flag::f_exclude_upgradable : Flag())
			| (filter.skipUnlimited ? Flag::f_exclude_unlimited : Flag())
			| (filter.skipUnique ? Flag::f_exclude_unique : Flag())
			| (filter.skipSaved ? Flag::f_exclude_saved : Flag())
			| (filter.skipUnsaved ? Flag::f_exclude_unsaved : Flag())
			| (collectionId ? Flag::f_collection_id : Flag())),
		peer->input(),
		MTP_int(collectionId),
		MTP_string(offset),
		MTP_int(kGiftsPerPage)
	)).done([=](const MTPpayments_SavedStarGifts &result) {
		requestId = 0;
		done(result);
	}).fail([=] {
		requestId = 0;
		loaded = true;
		bar->setActive(range);
		changed();
	}).send();
	bar->setLoading(int(items.size()), oldest);
}

void GiftListDates::State::done(const MTPpayments_SavedStarGifts &result) {
	const auto &data = result.data();
	const auto owner = &peer->owner();
	owner->processUsers(data.vusers());
	owner->processChats(data.vchats());

	const auto &list = data.vgifts().v;
	auto pageOldest = TimeId();
	for (const auto &gift : list) {
		auto parsed = Api::FromTL(peer, gift);
		if (!parsed) {
			continue;
		}
		if (!parsed->pinned
			&& parsed->date
			&& (!pageOldest || parsed->date < pageOldest)) {
			pageOldest = parsed->date;
		}
		items.push_back(std::move(*parsed));
	}
	if (pageOldest) {
		oldest = pageOldest;
	}
	const auto next = data.vnext_offset()
		? qs(*data.vnext_offset())
		: QString();
	if (next.isEmpty() || list.isEmpty()) {
		loaded = true;
	} else {
		offset = next;
		if (!descriptor->filter.sortByValue
			&& pageOldest
			&& pageOldest < range.start()) {
			loaded = true;
		}
	}
	if (loaded) {
		bar->setActive(range);
	}
	changed();
}

void GiftListDates::State::applyUpdate(const Data::GiftUpdate &update) {
	const auto i = ranges::find_if(items, [&](const Data::SavedStarGift &gift) {
		return update.id
			? (gift.manageId == update.id)
			: (gift.info.unique && gift.info.unique->slug == update.slug);
	});
	if (i == end(items)) {
		return;
	}
	using Action = Data::GiftUpdate::Action;
	switch (update.action) {
	case Action::Convert:
	case Action::Transfer:
	case Action::Delete: items.erase(i); break;
	case Action::Save: i->hidden = false; break;
	case Action::Unsave: i->hidden = true; break;
	case Action::Pin: i->pinned = true; break;
	case Action::Unpin: i->pinned = false; break;
	default: return;
	}
	if (!range.empty()) {
		changed();
	}
}

void GiftListDates::State::applyUpdate(const Data::GiftsUpdate &update) {
	if (update.peer != peer) {
		return;
	}
	const auto id = update.collectionId;
	for (auto &gift : items) {
		auto &list = gift.collectionIds;
		if (ranges::contains(update.added, gift.manageId)) {
			if (!ranges::contains(list, id)) {
				list.push_back(id);
			}
		} else if (ranges::contains(update.removed, gift.manageId)) {
			list.erase(ranges::remove(list, id), end(list));
		}
	}
}

GiftListDates::GiftListDates(
	not_null<Ui::RpWidget*> parent,
	not_null<Window::SessionController*> window,
	not_null<PeerData*> peer,
	Fn<void()> changed)
: _state(std::make_unique<State>(
	parent,
	window,
	peer,
	std::move(changed))) {
}

GiftListDates::~GiftListDates() = default;

bool GiftListDates::active() const {
	return !_state->range.empty();
}

int GiftListDates::resizeGetHeight(int width, int top) {
	const auto bar = _state->bar.get();
	bar->resizeToWidth(width);
	bar->moveToLeft(0, top);
	return bar->isHidden() ? 0 : bar->height();
}

std::vector<Data::SavedStarGift> GiftListDates::found(
		const Info::PeerGifts::Descriptor &descriptor) {
	const auto state = _state.get();
	if (!state->descriptor || *state->descriptor != descriptor) {
		state->reset();
		state->descriptor = descriptor;
	}
	state->load();
	return state->items;
}

void GiftListDates::filter(std::vector<Data::SavedStarGift> &list) const {
	const auto range = _state->range;
	if (range.empty()) {
		return;
	}
	list.erase(ranges::remove_if(list, [&](const Data::SavedStarGift &gift) {
		return !range.contains(gift.date);
	}), end(list));
}

void GiftListDates::fillMenu(const Ui::Menu::MenuCallback &addAction) {
	const auto state = _state.get();
	addAction(Lower(u"Date range"_q), [=] {
		state->choose();
	}, &st::menuIconSchedule);
}

std::unique_ptr<Ui::RpWidget> GiftListDates::createAbout(
		not_null<Ui::RpWidget*> parent,
		bool empty) const {
	if (!empty || _state->requestId) {
		return nullptr;
	}
	auto result = std::make_unique<Ui::FlatLabel>(
		parent,
		Lower(u"No gifts in this date range."_q),
		st::giftListAbout);
	result->show();
	return result;
}

std::unique_ptr<GiftListDates> MakeGiftListDates(
		not_null<Ui::RpWidget*> parent,
		not_null<Window::SessionController*> window,
		not_null<PeerData*> peer,
		Fn<void()> changed) {
	return ListDates()
		? std::make_unique<GiftListDates>(
			parent,
			window,
			peer,
			std::move(changed))
		: nullptr;
}

std::pair<TimeId, TimeId> SharedMediaDates(
		not_null<PeerData*> peer,
		MsgId topicRootId,
		PeerId monoforumPeerId,
		Storage::SharedMediaType type) {
	if (MediaRanges().empty()) {
		return {};
	}
	const auto range = LookupMedia({
		.session = &peer->session(),
		.peerId = peer->id,
		.topicRootId = topicRootId,
		.monoforumPeerId = monoforumPeerId,
		.type = type,
	});
	return range.empty()
		? std::pair<TimeId, TimeId>()
		: std::pair<TimeId, TimeId>(range.start(), range.end() - 1);
}

rpl::producer<> SharedMediaDatesChanges(
		not_null<Info::AbstractController*> controller) {
	const auto key = MediaKeyFor(controller);
	if (!key) {
		return rpl::never<>();
	}
	return MediaChanges().events(
	) | rpl::filter([=](const MediaKey &changed) {
		return (changed == *key);
	}) | rpl::to_empty;
}

void SetupSharedMediaDates(
		not_null<Ui::RpWidget*> widget,
		not_null<Info::AbstractController*> controller) {
	if (!ListDates()) {
		return;
	}
	const auto key = MediaKeyFor(controller);
	if (!key) {
		return;
	}
	const auto bar = Ui::CreateChild<DatesBar>(widget.get(), false);
	const auto place = [=] {
		const auto range = LookupMedia(*key);
		if (range.empty()) {
			bar->setIdle();
			return;
		}
		bar->setActive(range);
		const auto width = std::min(bar->naturalWidth(), widget->width());
		bar->resizeToWidth(width);
		bar->moveToLeft(
			(widget->width() - width) / 2,
			widget->height() - bar->height());
		bar->raise();
	};
	widget->sizeValue(
	) | rpl::on_next(place, bar->lifetime());
	MediaChanges().events(
	) | rpl::filter([=](const MediaKey &changed) {
		return (changed == *key);
	}) | rpl::on_next(place, bar->lifetime());

	bar->choose = [=] {
		ChooseMediaRange(widget, controller, *key);
	};
	const auto migratedId = controller->migratedPeerId();
	bar->clear = [=] {
		SetMediaRange(*key, migratedId, {});
	};
	widget->lifetime().add([
			key = *key,
			migratedId,
			weak = base::make_weak(key->session)] {
		crl::on_main([=] {
			if (weak && !LookupMedia(key).empty()) {
				SetMediaRange(key, migratedId, {});
			}
		});
	});
}

void FillSharedMediaDatesMenu(
		not_null<Ui::RpWidget*> widget,
		not_null<Info::AbstractController*> controller,
		const Ui::Menu::MenuCallback &addAction) {
	if (!ListDates()) {
		return;
	}
	const auto key = MediaKeyFor(controller);
	if (!key) {
		return;
	}
	addAction(Lower(u"Date range"_q), [=] {
		ChooseMediaRange(widget, controller, *key);
	}, &st::menuIconSchedule);
}

} // namespace Tele
