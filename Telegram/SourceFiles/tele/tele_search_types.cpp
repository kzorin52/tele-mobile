#include "tele/tele_search_types.h"

#include "base/event_filter.h"
#include "base/flat_map.h"
#include "data/data_peer.h"
#include "data/data_session.h"
#include "dialogs/dialogs_key.h"
#include "dialogs/ui/chat_search_in.h"
#include "history/history_item.h"
#include "main/main_session.h"
#include "storage/storage_shared_media.h"
#include "tele/tele_lowercase.h"
#include "tele/tele_options.h"
#include "ui/effects/ripple_animation.h"
#include "ui/widgets/buttons.h"
#include "ui/widgets/elastic_scroll.h"
#include "ui/widgets/popup_menu.h"
#include "ui/widgets/scroll_area.h"
#include "ui/painter.h"
#include "styles/style_dialogs.h"
#include "styles/style_info.h"
#include "styles/style_media_player.h"
#include "styles/style_menu_icons.h"
#include "styles/style_widgets.h"

namespace Tele {
namespace {

using Filter = Api::SearchFilter;

constexpr auto kComboPerPage = 100;
constexpr auto kComboPages = 5;
constexpr auto kComboTarget = 20;

[[nodiscard]] int Count(const MTPmessages_Messages &result) {
	return result.match([](const MTPDmessages_messages &data) {
		return int(data.vmessages().v.size());
	}, [](const MTPDmessages_messagesSlice &data) {
		return data.vcount().v;
	}, [](const MTPDmessages_channelMessages &data) {
		return data.vcount().v;
	}, [](const MTPDmessages_messagesNotModified &data) {
		return data.vcount().v;
	});
}

struct Type {
	Filter filter = Filter::NoFilter;
	const char *name = nullptr;
};

constexpr auto kTypes = std::array{
	Type{ Filter::NoFilter, "All messages" },
	Type{ Filter::Photo, "Photos" },
	Type{ Filter::Video, "Videos" },
	Type{ Filter::File, "Files" },
	Type{ Filter::Music, "Music" },
	Type{ Filter::Voice, "Voice messages" },
	Type{ Filter::RoundVideo, "Round videos" },
	Type{ Filter::Gif, "GIFs" },
	Type{ Filter::Url, "Links" },
};

[[nodiscard]] const style::icon &Icon(Filter filter) {
	switch (filter) {
	case Filter::Photo: return st::infoIconMediaPhoto;
	case Filter::Video:
	case Filter::RoundVideo: return st::infoIconMediaVideo;
	case Filter::File: return st::infoIconMediaFile;
	case Filter::Music: return st::infoIconMediaAudio;
	case Filter::Voice: return st::infoIconMediaVoice;
	case Filter::Gif: return st::infoIconMediaGif;
	case Filter::Url: return st::infoIconMediaLink;
	case Filter::NoFilter:
	case Filter::Pinned: break;
	}
	return st::menuIconTagFilter;
}

void FillMenu(
		not_null<Ui::PopupMenu*> menu,
		Filter current,
		Fn<void(Filter)> choose) {
	for (const auto &type : kTypes) {
		const auto filter = type.filter;
		menu->addAction(
			Lower(QString::fromLatin1(type.name)),
			[=] { choose(filter); },
			(current == filter) ? &st::mediaPlayerMenuCheck : nullptr);
	}
}

class DialogsTypeButton final : public Ui::AbstractButton {
public:
	explicit DialogsTypeButton(QWidget *parent);

	void setFilter(Filter filter);

protected:
	void paintEvent(QPaintEvent *e) override;
	void onStateChanged(State was, StateChangeSource source) override;

private:
	Filter _filter = Filter::NoFilter;

};

DialogsTypeButton::DialogsTypeButton(QWidget *parent)
: AbstractButton(parent) {
	resize(st::dialogsCalendar.width, st::dialogsCalendar.height);
	setCursor(style::cur_pointer);
}

void DialogsTypeButton::setFilter(Filter filter) {
	if (_filter != filter) {
		_filter = filter;
		update();
	}
}

void DialogsTypeButton::paintEvent(QPaintEvent *e) {
	auto p = QPainter(this);
	const auto active = (_filter != Filter::NoFilter);
	if (active) {
		auto hq = PainterHighQualityEnabler(p);
		const auto size = std::min(width(), height()) - 4 * st::lineWidth;
		p.setPen(Qt::NoPen);
		p.setBrush(st::lightButtonBgOver);
		p.drawEllipse(QRect(
			(width() - size) / 2,
			(height() - size) / 2,
			size,
			size));
	}
	Icon(_filter).paintInCenter(
		p,
		rect(),
		(active
			? st::lightButtonFg
			: isOver()
			? st::dialogsMenuIconFgOver
			: st::dialogsMenuIconFg)->c);
}

void DialogsTypeButton::onStateChanged(
		State was,
		StateChangeSource source) {
	update();
}

class DialogsSearchType final {
public:
	explicit DialogsSearchType(DialogsSearchTypeDescriptor &&descriptor);
	~DialogsSearchType();

	[[nodiscard]] Ui::RpWidget *button() const;
	void setState(const Dialogs::SearchState &state);
	void setBlocked(bool blocked);
	void reset();
	[[nodiscard]] bool chosen() const;
	[[nodiscard]] bool dirty() const;
	void invalidate();
	[[nodiscard]] bool combines(PeerData *from) const;
	[[nodiscard]] bool local() const;
	[[nodiscard]] MTPMessagesFilter takeFilter(PeerData *from);
	[[nodiscard]] MTPMessagesFilter requestedFilter() const;
	[[nodiscard]] bool sendsFrom() const;
	[[nodiscard]] int limit(int fallback) const;
	[[nodiscard]] bool more();
	void probe(SearchTypeParams params);
	[[nodiscard]] bool hold(const MTPmessages_Messages &result);
	[[nodiscard]] bool holdFailed();
	void cancel();
	[[nodiscard]] SearchTypeReceived received(
		std::vector<not_null<HistoryItem*>> &messages,
		HistoryItem *&inject,
		int &count,
		bool migrated,
		bool full);

private:
	[[nodiscard]] bool shown() const;
	bool clear();
	void choose(Filter filter);
	void showMenu();
	void updateVisibility();
	void resume();

	const not_null<QWidget*> _widget;
	const Fn<void(bool)> _changed;
	const Fn<void()> _more;
	const SearchTypeCombo::Done _probed;
	const base::unique_qptr<DialogsTypeButton> _button;
	std::unique_ptr<SearchTypeCombo> _combo;
	int _count = 0;
	int _migratedCount = 0;
	FullMsgId _inject;
	bool _delivered = false;
	base::unique_qptr<Ui::PopupMenu> _menu;
	Dialogs::Key _key;
	Filter _filter = Filter::NoFilter;
	std::optional<Filter> _requested;
	bool _eligible = false;
	bool _blocked = false;
	rpl::lifetime _lifetime;

};

[[nodiscard]] auto Registry()
-> base::flat_map<not_null<QWidget*>, DialogsSearchType*> & {
	static auto result = base::flat_map<
		not_null<QWidget*>,
		DialogsSearchType*>();
	return result;
}

[[nodiscard]] DialogsSearchType *Lookup(not_null<QWidget*> widget) {
	const auto &registry = Registry();
	const auto i = registry.find(widget);
	return (i != end(registry)) ? i->second : nullptr;
}

DialogsSearchType::DialogsSearchType(DialogsSearchTypeDescriptor &&descriptor)
: _widget(descriptor.widget)
, _changed(std::move(descriptor.changed))
, _more(std::move(descriptor.more))
, _probed(std::move(descriptor.probed))
, _button(base::make_unique_q<DialogsTypeButton>(descriptor.parent)) {
	Registry().emplace(_widget, this);

	if (const auto scroll = descriptor.scroll) {
		base::install_event_filter(_button.get(), scroll, [=](
				not_null<QEvent*> e) {
			if (e->type() == QEvent::Wheel) {
				resume();
			}
			return base::EventFilterResult::Continue;
		});
		scroll->scrolls() | rpl::on_next([=] {
			resume();
		}, _lifetime);
	}

	_button->hide();
	_button->setAccessibleName(Lower(u"Message type"_q));
	_button->setClickedCallback([=] { showMenu(); });

	SearchTypesValue(
	) | rpl::skip(1) | rpl::on_next([=](bool enabled) {
		if (!enabled && clear()) {
			_changed(true);
		}
		updateVisibility();
	}, _lifetime);
}

DialogsSearchType::~DialogsSearchType() {
	Registry().remove(_widget);
}

Ui::RpWidget *DialogsSearchType::button() const {
	return _button.get();
}

void DialogsSearchType::setState(const Dialogs::SearchState &state) {
	using Tab = Dialogs::ChatSearchTab;
	_eligible = state.inChat.owningHistory()
		&& ((state.tab == Tab::ThisPeer) || (state.tab == Tab::ThisTopic));
	if (_key != state.inChat || !_eligible) {
		_key = state.inChat;
		clear();
	}
	updateVisibility();
}

void DialogsSearchType::setBlocked(bool blocked) {
	_blocked = blocked;
	if (blocked && clear()) {
		_changed(false);
	}
	updateVisibility();
}

void DialogsSearchType::reset() {
	if (clear()) {
		_changed(false);
	}
}

bool DialogsSearchType::chosen() const {
	return (_filter != Filter::NoFilter);
}

bool DialogsSearchType::dirty() const {
	return shown() && (_requested != _filter);
}

void DialogsSearchType::invalidate() {
	_requested = std::nullopt;
}

bool DialogsSearchType::combines(PeerData *from) const {
	return shown() && SearchTypeCombines(from, _filter);
}

bool DialogsSearchType::local() const {
	return (_combo != nullptr);
}

MTPMessagesFilter DialogsSearchType::takeFilter(PeerData *from) {
	_requested = _filter;
	_count = _migratedCount = 0;
	_inject = FullMsgId();
	_delivered = false;
	if (SearchTypeCombines(from, _filter)) {
		_combo = std::make_unique<SearchTypeCombo>(
			not_null<PeerData*>(from),
			_filter);
		return _combo->filter();
	}
	_combo = nullptr;
	return SearchTypeFilter(_filter);
}

MTPMessagesFilter DialogsSearchType::requestedFilter() const {
	return _combo
		? _combo->filter()
		: SearchTypeFilter(_requested.value_or(Filter::NoFilter));
}

bool DialogsSearchType::sendsFrom() const {
	return !_combo || _combo->sendsFrom();
}

int DialogsSearchType::limit(int fallback) const {
	return _combo ? _combo->limit() : fallback;
}

bool DialogsSearchType::more() {
	return !_combo || _combo->pages().take();
}

void DialogsSearchType::probe(SearchTypeParams params) {
	if (_combo) {
		_combo->probe(std::move(params), _probed);
	}
}

bool DialogsSearchType::hold(const MTPmessages_Messages &result) {
	return _combo && _combo->hold(result);
}

bool DialogsSearchType::holdFailed() {
	return _combo && _combo->holdFailed();
}

void DialogsSearchType::cancel() {
	if (_combo) {
		_combo->cancel();
	}
}

SearchTypeReceived DialogsSearchType::received(
		std::vector<not_null<HistoryItem*>> &messages,
		HistoryItem *&inject,
		int &count,
		bool migrated,
		bool full) {
	if (!_combo) {
		return {};
	}
	const auto combo = _combo.get();
	messages.erase(ranges::remove_if(messages, [&](
			not_null<HistoryItem*> item) {
		return !combo->matches(item);
	}), end(messages));
	const auto matches = int(messages.size());
	auto &total = migrated ? _migratedCount : _count;
	total += matches;
	count = total;
	const auto more = combo->pages().received(matches, full);
	const auto defer = more && !migrated && !_count;
	if (defer) {
		if (inject) {
			_inject = inject->fullId();
		}
		inject = nullptr;
	} else if (!migrated && !_delivered) {
		_delivered = true;
		if (!inject && _inject) {
			inject = combo->from()->owner().message(_inject);
		}
		_inject = FullMsgId();
	}
	return { .defer = defer, .more = more };
}

void DialogsSearchType::resume() {
	if (_combo && _combo->pages().resume() && _more) {
		_more();
	}
}

bool DialogsSearchType::shown() const {
	return SearchTypes() && _eligible && !_blocked;
}

bool DialogsSearchType::clear() {
	_menu = nullptr;
	_combo = nullptr;
	if (_filter == Filter::NoFilter) {
		return false;
	}
	_filter = Filter::NoFilter;
	_button->setFilter(_filter);
	return true;
}

void DialogsSearchType::choose(Filter filter) {
	if (_filter == filter || !shown()) {
		return;
	}
	_filter = filter;
	_button->setFilter(filter);
	_changed(true);
}

void DialogsSearchType::showMenu() {
	_menu = base::make_unique_q<Ui::PopupMenu>(
		_button.get(),
		st::popupMenuWithIcons);
	FillMenu(_menu.get(), _filter, [=](Filter filter) { choose(filter); });
	_menu->popup(_button->mapToGlobal(QPoint(0, _button->height())));
}

void DialogsSearchType::updateVisibility() {
	const auto visible = shown();
	if (!visible) {
		_menu = nullptr;
	}
	if (_button->isHidden() == visible) {
		_button->setVisible(visible);
	}
}

} // namespace

class ComposeSearchType::Button final : public Ui::RippleButton {
public:
	explicit Button(QWidget *parent);

	void setFilter(Filter filter);

protected:
	void paintEvent(QPaintEvent *e) override;

	QImage prepareRippleMask() const override;
	QPoint prepareRippleStartPosition() const override;

private:
	Filter _filter = Filter::NoFilter;

};

ComposeSearchType::Button::Button(QWidget *parent)
: RippleButton(parent, st::dialogSearchFrom.ripple) {
	resize(st::dialogSearchFrom.width, st::dialogSearchFrom.height);
	setCursor(style::cur_pointer);
}

void ComposeSearchType::Button::setFilter(Filter filter) {
	if (_filter != filter) {
		_filter = filter;
		update();
	}
}

void ComposeSearchType::Button::paintEvent(QPaintEvent *e) {
	auto p = QPainter(this);
	const auto &st = st::dialogSearchFrom;
	const auto active = (_filter != Filter::NoFilter);
	if (active) {
		auto hq = PainterHighQualityEnabler(p);
		p.setPen(Qt::NoPen);
		p.setBrush(st::lightButtonBgOver);
		p.drawEllipse(QRect(
			st.rippleAreaPosition,
			QSize(st.rippleAreaSize, st.rippleAreaSize)));
	}
	paintRipple(p, st.rippleAreaPosition);
	Icon(_filter).paintInCenter(
		p,
		rect(),
		(isOver() ? st::lightButtonFgOver : st::lightButtonFg)->c);
}

QImage ComposeSearchType::Button::prepareRippleMask() const {
	const auto size = st::dialogSearchFrom.rippleAreaSize;
	return Ui::RippleAnimation::EllipseMask(QSize(size, size));
}

QPoint ComposeSearchType::Button::prepareRippleStartPosition() const {
	return mapFromGlobal(QCursor::pos())
		- st::dialogSearchFrom.rippleAreaPosition;
}

MTPMessagesFilter SearchTypeFilter(Api::SearchFilter filter) {
	switch (filter) {
	case Filter::Photo: return MTP_inputMessagesFilterPhotos();
	case Filter::Video: return MTP_inputMessagesFilterVideo();
	case Filter::File: return MTP_inputMessagesFilterDocument();
	case Filter::Music: return MTP_inputMessagesFilterMusic();
	case Filter::Voice: return MTP_inputMessagesFilterVoice();
	case Filter::RoundVideo: return MTP_inputMessagesFilterRoundVideo();
	case Filter::Gif: return MTP_inputMessagesFilterGif();
	case Filter::Url: return MTP_inputMessagesFilterUrl();
	case Filter::Pinned: return MTP_inputMessagesFilterPinned();
	case Filter::NoFilter: break;
	}
	return MTP_inputMessagesFilterEmpty();
}

QString SearchTypeToken(Api::SearchFilter filter) {
	return u"\ntype"_q + QString::number(int(filter));
}

bool MatchesSearchType(
		not_null<HistoryItem*> item,
		Api::SearchFilter filter) {
	using Type = Storage::SharedMediaType;
	const auto type = [&]() -> std::optional<Type> {
		switch (filter) {
		case Filter::Photo: return Type::Photo;
		case Filter::Video: return Type::Video;
		case Filter::File: return Type::File;
		case Filter::Music: return Type::MusicFile;
		case Filter::Voice: return Type::VoiceFile;
		case Filter::RoundVideo: return Type::RoundFile;
		case Filter::Gif: return Type::GIF;
		case Filter::Url: return Type::Link;
		case Filter::Pinned: return Type::Pinned;
		case Filter::NoFilter: break;
		}
		return std::nullopt;
	}();
	return !type || item->sharedMediaTypes().test(*type);
}

bool SearchTypeCombines(PeerData *from, Api::SearchFilter filter) {
	return from
		&& (filter != Filter::NoFilter)
		&& (filter != Filter::Pinned);
}

void SearchTypeUserScrolls(
		not_null<Ui::ScrollArea*> scroll,
		Fn<void()> callback) {
	base::install_event_filter(scroll, scroll->viewport(), [=](
			not_null<QEvent*> e) {
		if (e->type() == QEvent::Wheel) {
			callback();
		}
		return base::EventFilterResult::Continue;
	});
	scroll->scrolls() | rpl::on_next([=] {
		callback();
	}, scroll->lifetime());
}

void SearchTypePages::start() {
	_pages = _found = 0;
	_wanted = _full = false;
}

bool SearchTypePages::take() {
	if (_full) {
		return false;
	} else if (_pages >= kComboPages) {
		_wanted = true;
		return false;
	}
	++_pages;
	return true;
}

bool SearchTypePages::received(int matches, bool full) {
	_found += matches;
	_full = full;
	if (full) {
		return false;
	} else if (_found >= kComboTarget) {
		_pages = _found = 0;
		return false;
	}
	return (_pages < kComboPages);
}

bool SearchTypePages::resume() {
	_pages = _found = 0;
	return base::take(_wanted) && !_full;
}

SearchTypeCombo::SearchTypeCombo(
	not_null<PeerData*> from,
	Api::SearchFilter filter)
: _api(&from->session().mtp())
, _from(from)
, _filter(filter) {
	_pages.start();
	(void)_pages.take();
}

SearchTypeCombo::~SearchTypeCombo() = default;

not_null<PeerData*> SearchTypeCombo::from() const {
	return _from;
}

bool SearchTypeCombo::sendsFrom() const {
	return !_typeOnServer;
}

MTPMessagesFilter SearchTypeCombo::filter() const {
	return _typeOnServer
		? SearchTypeFilter(_filter)
		: MTP_inputMessagesFilterEmpty();
}

int SearchTypeCombo::limit() const {
	return kComboPerPage;
}

bool SearchTypeCombo::matches(not_null<HistoryItem*> item) const {
	return _typeOnServer
		? (item->from() == _from)
		: MatchesSearchType(item, _filter);
}

SearchTypePages &SearchTypeCombo::pages() {
	return _pages;
}

void SearchTypeCombo::probe(SearchTypeParams params, Done done) {
	_api.request(base::take(_typeRequest)).cancel();
	_done = std::move(done);
	_byFrom = _byType = std::nullopt;
	_typeOnServer = false;
	_probing = true;
	_fromDone = _typeDone = false;

	using Flag = MTPmessages_Search::Flag;
	const auto saved = params.saved;
	const auto topMsgId = params.topMsgId;
	_typeRequest = _api.request(MTPmessages_Search(
		MTP_flags((topMsgId ? Flag::f_top_msg_id : Flag())
			| (saved ? Flag::f_saved_peer_id : Flag())
			| (params.tags.empty() ? Flag() : Flag::f_saved_reaction)),
		params.peer->input(),
		MTP_string(params.query),
		MTP_inputPeerEmpty(),
		(saved ? saved->input() : MTP_inputPeerEmpty()),
		MTP_vector_from_range(params.tags | ranges::views::transform(
			Data::ReactionToMTP
		)),
		MTP_int(topMsgId),
		SearchTypeFilter(_filter),
		MTP_int(0), // min_date
		MTP_int(0), // max_date
		MTP_int(0), // offset_id
		MTP_int(0), // add_offset
		MTP_int(kComboPerPage),
		MTP_int(0), // max_id
		MTP_int(0), // min_id
		MTP_long(0) // hash
	)).done([=](const MTPmessages_Messages &result) {
		_typeRequest = 0;
		_typeDone = true;
		_byType = result;
		resolve();
	}).fail([=] {
		_typeRequest = 0;
		_typeDone = true;
		resolve();
	}).send();
}

bool SearchTypeCombo::hold(const MTPmessages_Messages &result) {
	if (!_probing || _fromDone) {
		return false;
	}
	_fromDone = true;
	_byFrom = result;
	resolve();
	return true;
}

bool SearchTypeCombo::holdFailed() {
	if (!_probing || _fromDone) {
		return false;
	}
	_fromDone = true;
	resolve();
	return true;
}

void SearchTypeCombo::cancel() {
	_api.request(base::take(_typeRequest)).cancel();
	if (_probing) {
		_probing = false;
		_done = nullptr;
		_byFrom = _byType = std::nullopt;
		_typeOnServer = false;
	}
}

void SearchTypeCombo::resolve() {
	if (!_fromDone || !_typeDone) {
		return;
	}
	_probing = false;
	auto chosen = std::optional<MTPmessages_Messages>();
	if (_byFrom && (!_byType || Count(*_byFrom) <= Count(*_byType))) {
		_typeOnServer = false;
		chosen = base::take(_byFrom);
	} else if (_byType) {
		_typeOnServer = true;
		chosen = base::take(_byType);
	}
	_byFrom = _byType = std::nullopt;
	if (const auto done = base::take(_done)) {
		done(chosen ? &*chosen : nullptr);
	}
}

ComposeSearchType::ComposeSearchType(not_null<Ui::RpWidget*> bar) {
	if (SearchTypes()) {
		_button = base::make_unique_q<Button>(bar.get());
		_button->setClickedCallback([=] { showMenu(); });
	}
}

ComposeSearchType::~ComposeSearchType() = default;

Ui::RpWidget *ComposeSearchType::button() const {
	return _button.get();
}

rpl::producer<bool> ComposeSearchType::shownValue() const {
	if (_button) {
		return _button->shownValue();
	}
	return rpl::single(false);
}

Api::SearchFilter ComposeSearchType::filter() const {
	return _filter;
}

rpl::producer<> ComposeSearchType::changes() const {
	return _changes.events();
}

void ComposeSearchType::setAvailable(bool available) {
	if (!_button) {
		return;
	}
	if (!available) {
		_menu = nullptr;
		if (_filter != Filter::NoFilter) {
			_filter = Filter::NoFilter;
			_button->setFilter(_filter);
		}
	}
	_button->setVisible(available);
}

void ComposeSearchType::showMenu() {
	_menu = base::make_unique_q<Ui::PopupMenu>(
		_button.get(),
		st::popupMenuWithIcons);
	FillMenu(_menu.get(), _filter, [=](Filter filter) { choose(filter); });
	_menu->setForcedOrigin(Ui::PanelAnimation::Origin::BottomLeft);
	_menu->popup(_button->mapToGlobal(QPoint()));
}

void ComposeSearchType::choose(Api::SearchFilter filter) {
	if (_filter == filter) {
		return;
	}
	_filter = filter;
	_button->setFilter(filter);
	_changes.fire({});
}

Ui::RpWidget *SetupDialogsSearchType(
		DialogsSearchTypeDescriptor &&descriptor) {
	const auto widget = descriptor.widget;
	return widget->lifetime().make_state<DialogsSearchType>(
		std::move(descriptor))->button();
}

void DialogsSearchTypeState(
		not_null<QWidget*> widget,
		const Dialogs::SearchState &state) {
	if (const auto type = Lookup(widget)) {
		type->setState(state);
	}
}

void DialogsSearchTypeBlock(not_null<QWidget*> widget, bool blocked) {
	if (const auto type = Lookup(widget)) {
		type->setBlocked(blocked);
	}
}

void DialogsSearchTypeReset(not_null<QWidget*> widget) {
	if (const auto type = Lookup(widget)) {
		type->reset();
	}
}

bool DialogsSearchTypeChosen(not_null<QWidget*> widget) {
	const auto type = Lookup(widget);
	return type && type->chosen();
}

bool DialogsSearchTypeChosenAbove(not_null<QWidget*> child) {
	for (auto w = child->parentWidget(); w; w = w->parentWidget()) {
		if (const auto type = Lookup(w)) {
			return type->chosen();
		}
	}
	return false;
}

bool DialogsSearchTypeDirty(not_null<QWidget*> widget) {
	const auto type = Lookup(widget);
	return type && type->dirty();
}

void DialogsSearchTypeInvalidate(not_null<QWidget*> widget) {
	if (const auto type = Lookup(widget)) {
		type->invalidate();
	}
}

bool DialogsSearchTypeCombines(not_null<QWidget*> widget, PeerData *from) {
	const auto type = Lookup(widget);
	return type && type->combines(from);
}

bool DialogsSearchTypeLocal(not_null<QWidget*> widget) {
	const auto type = Lookup(widget);
	return type && type->local();
}

MTPMessagesFilter DialogsSearchTypeTake(
		not_null<QWidget*> widget,
		PeerData *from) {
	const auto type = Lookup(widget);
	return type ? type->takeFilter(from) : MTP_inputMessagesFilterEmpty();
}

MTPMessagesFilter DialogsSearchTypeRequested(not_null<QWidget*> widget) {
	const auto type = Lookup(widget);
	return type ? type->requestedFilter() : MTP_inputMessagesFilterEmpty();
}

bool DialogsSearchTypeSendsFrom(not_null<QWidget*> widget) {
	const auto type = Lookup(widget);
	return !type || type->sendsFrom();
}

int DialogsSearchTypeLimit(not_null<QWidget*> widget, int limit) {
	const auto type = Lookup(widget);
	return type ? type->limit(limit) : limit;
}

bool DialogsSearchTypeMore(not_null<QWidget*> widget) {
	const auto type = Lookup(widget);
	return !type || type->more();
}

void DialogsSearchTypeProbe(
		not_null<QWidget*> widget,
		SearchTypeParams params) {
	if (const auto type = Lookup(widget)) {
		type->probe(std::move(params));
	}
}

bool DialogsSearchTypeHold(
		not_null<QWidget*> widget,
		const MTPmessages_Messages &result) {
	const auto type = Lookup(widget);
	return type && type->hold(result);
}

bool DialogsSearchTypeHoldFailed(not_null<QWidget*> widget) {
	const auto type = Lookup(widget);
	return type && type->holdFailed();
}

void DialogsSearchTypeCancel(not_null<QWidget*> widget) {
	if (const auto type = Lookup(widget)) {
		type->cancel();
	}
}

SearchTypeReceived DialogsSearchTypeReceived(
		not_null<QWidget*> widget,
		std::vector<not_null<HistoryItem*>> &messages,
		HistoryItem *&inject,
		int &count,
		bool migrated,
		bool full) {
	const auto type = Lookup(widget);
	return type
		? type->received(messages, inject, count, migrated, full)
		: SearchTypeReceived();
}

} // namespace Tele
