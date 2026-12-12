#include "tele/tele_regex_search.h"

#include "apiwrap.h"
#include "base/event_filter.h"
#include "base/timer.h"
#include "base/unique_qptr.h"
#include "base/weak_ptr.h"
#include "data/data_forum_topic.h"
#include "data/data_history_messages.h"
#include "data/data_messages.h"
#include "data/data_peer.h"
#include "data/data_saved_sublist.h"
#include "data/data_session.h"
#include "dialogs/dialogs_key.h"
#include "dialogs/ui/chat_search_in.h"
#include "history/history.h"
#include "history/history_item.h"
#include "history/view/history_view_element.h"
#include "lang/lang_keys.h"
#include "main/main_session.h"
#include "tele/tele_lowercase.h"
#include "tele/tele_options.h"
#include "tele/tele_search_types.h"
#include "tele/tele_translations.h"
#include "ui/widgets/buttons.h"
#include "ui/widgets/fields/input_field.h"
#include "ui/widgets/labels.h"
#include "ui/wrap/fade_wrap.h"
#include "ui/painter.h"
#include "ui/ui_utility.h"
#include "styles/style_boxes.h"
#include "styles/style_dialogs.h"
#include "styles/style_dialogs_widget.h"
#include "styles/style_info.h"
#include "styles/style_widgets.h"

#include <QtCore/QCoreApplication>
#include <QtCore/QRegularExpression>

namespace Tele {
namespace {

constexpr auto kLoadPages = 4;
constexpr auto kLoadTimeout = 15 * crl::time(1000);
constexpr auto kSliceLimit = (1 << 30);

struct Hit {
	FullMsgId id;
	QString quote;
};

struct Scope {
	MsgId topicRootId = 0;
	PeerData *from = nullptr;
	bool pinnedOnly = false;

	friend inline bool operator==(const Scope &, const Scope &) = default;
};

class Engine final : public base::has_weak_ptr {
public:
	explicit Engine(not_null<History*> history);

	[[nodiscard]] not_null<History*> history() const;
	void setScope(Scope scope);
	void setPattern(const QString &pattern);
	void loadOlder();

	[[nodiscard]] bool empty() const;
	[[nodiscard]] bool valid() const;
	[[nodiscard]] bool loading() const;
	[[nodiscard]] bool loadedAll() const;
	[[nodiscard]] const std::vector<Hit> &hits() const;
	[[nodiscard]] int indexOf(FullMsgId id) const;
	[[nodiscard]] rpl::producer<> updates() const;

private:
	[[nodiscard]] Storage::SparseIdsListResult bottomSlice() const;
	[[nodiscard]] MsgId bottomMinId() const;
	[[nodiscard]] bool inScope(not_null<HistoryItem*> item) const;
	void rescan();
	void sliceUpdated();
	void requestPage();
	void finishLoading();

	const not_null<History*> _history;
	Scope _scope;
	QString _pattern;
	QRegularExpression _regex;
	bool _valid = true;
	std::vector<Hit> _hits;
	int _pages = 0;
	MsgId _requestedBefore = 0;
	base::Timer _timeout;
	rpl::event_stream<> _updates;
	rpl::lifetime _lifetime;

};

Engine::Engine(not_null<History*> history)
: _history(history)
, _timeout([=] { finishLoading(); }) {
	_history->messages().sliceUpdated(
	) | rpl::on_next([=] {
		sliceUpdated();
	}, _lifetime);

	_history->owner().itemRemoved(
	) | rpl::filter([=](not_null<const HistoryItem*> item) {
		return (item->history() == _history);
	}) | rpl::on_next([=] {
		crl::on_main(this, [=] {
			rescan();
			_updates.fire({});
		});
	}, _lifetime);
}

not_null<History*> Engine::history() const {
	return _history;
}

void Engine::setScope(Scope scope) {
	if (_scope == scope) {
		return;
	}
	_scope = scope;
	rescan();
}

void Engine::setPattern(const QString &pattern) {
	_pattern = pattern;
	_regex = QRegularExpression(
		pattern,
		(QRegularExpression::CaseInsensitiveOption
			| QRegularExpression::UseUnicodePropertiesOption));
	_valid = pattern.isEmpty() || _regex.isValid();
	if (_valid && !pattern.isEmpty()) {
		_regex.optimize();
	}
	rescan();
}

void Engine::loadOlder() {
	if (loading() || loadedAll() || !_valid) {
		return;
	}
	_pages = kLoadPages;
	requestPage();
}

bool Engine::empty() const {
	return _pattern.isEmpty();
}

bool Engine::valid() const {
	return _valid;
}

bool Engine::loading() const {
	return (_pages > 0);
}

bool Engine::loadedAll() const {
	const auto slice = bottomSlice();
	return slice.skippedBefore && !*slice.skippedBefore;
}

const std::vector<Hit> &Engine::hits() const {
	return _hits;
}

int Engine::indexOf(FullMsgId id) const {
	const auto i = ranges::find(_hits, id, &Hit::id);
	return (i != end(_hits)) ? int(i - begin(_hits)) : -1;
}

rpl::producer<> Engine::updates() const {
	return _updates.events();
}

Storage::SparseIdsListResult Engine::bottomSlice() const {
	return _history->messages().snapshot({
		ServerMaxMsgId - 1,
		kSliceLimit,
		0,
	});
}

MsgId Engine::bottomMinId() const {
	const auto slice = bottomSlice();
	return slice.messageIds.empty() ? MsgId() : slice.messageIds.front();
}

bool Engine::inScope(not_null<HistoryItem*> item) const {
	if (_scope.topicRootId && !item->inThread(_scope.topicRootId)) {
		return false;
	} else if (_scope.pinnedOnly && !item->isPinned()) {
		return false;
	} else if (const auto from = _scope.from) {
		const auto sublist = item->sublistPeerId();
		if (sublist ? (sublist != from->id) : (item->from() != from)) {
			return false;
		}
	}
	return true;
}

void Engine::rescan() {
	_hits.clear();
	if (_pattern.isEmpty() || !_valid) {
		return;
	}
	auto ids = std::vector<MsgId>();
	for (const auto &block : _history->blocks) {
		for (const auto &view : block->messages) {
			const auto item = view->data();
			if (item->isRegular()) {
				ids.push_back(item->id);
			}
		}
	}
	const auto slice = bottomSlice();
	ids.insert(end(ids), begin(slice.messageIds), end(slice.messageIds));
	ranges::sort(ids, ranges::greater());
	ids.erase(ranges::unique(ids), end(ids));

	const auto &owner = _history->owner();
	const auto peerId = _history->peer->id;
	for (const auto id : ids) {
		const auto item = owner.message(peerId, id);
		if (!item || item->isService() || !inScope(item)) {
			continue;
		}
		const auto &text = item->originalText().text;
		if (text.isEmpty()) {
			continue;
		}
		const auto match = _regex.match(text);
		if (match.hasMatch()) {
			_hits.push_back({ item->fullId(), match.captured(0) });
		}
	}
}

void Engine::sliceUpdated() {
	rescan();
	if (_pages > 0) {
		const auto min = bottomMinId();
		if (loadedAll()) {
			finishLoading();
			return;
		} else if (min && min < _requestedBefore) {
			if (--_pages > 0) {
				requestPage();
			} else {
				finishLoading();
				return;
			}
		}
	}
	_updates.fire({});
}

void Engine::requestPage() {
	const auto min = bottomMinId();
	_requestedBefore = min ? min : (ServerMaxMsgId - 1);
	_timeout.callOnce(kLoadTimeout);
	_history->session().api().requestHistory(
		_history,
		_requestedBefore,
		Data::LoadDirection::Before);
}

void Engine::finishLoading() {
	_pages = 0;
	_timeout.cancel();
	_updates.fire({});
}

class RegexToggle final : public Ui::AbstractButton {
public:
	RegexToggle(QWidget *parent, QSize size);

	void setChecked(bool checked);
	void setError(bool error);

protected:
	void paintEvent(QPaintEvent *e) override;
	void onStateChanged(State was, StateChangeSource source) override;

private:
	bool _checked = false;
	bool _error = false;

};

RegexToggle::RegexToggle(QWidget *parent, QSize size)
: AbstractButton(parent) {
	resize(size);
	setCursor(style::cur_pointer);
}

void RegexToggle::setChecked(bool checked) {
	if (_checked != checked) {
		_checked = checked;
		update();
	}
}

void RegexToggle::setError(bool error) {
	if (_error != error) {
		_error = error;
		update();
	}
}

void RegexToggle::paintEvent(QPaintEvent *e) {
	auto p = QPainter(this);
	const auto &font = st::semiboldFont;
	const auto text = u".*"_q;
	if (_checked) {
		auto hq = PainterHighQualityEnabler(p);
		const auto w = font->width(text) + 2 * font->spacew + 4;
		const auto h = font->height + 4;
		const auto rect = QRect(
			(width() - w) / 2,
			(height() - h) / 2,
			w,
			h);
		p.setPen(Qt::NoPen);
		p.setBrush(st::lightButtonBgOver);
		p.drawRoundedRect(rect, h / 3., h / 3.);
	}
	p.setFont(font);
	p.setPen(_error
		? st::attentionButtonFg
		: _checked
		? st::lightButtonFg
		: isOver()
		? st::dialogsMenuIconFgOver
		: st::dialogsMenuIconFg);
	p.drawText(rect(), text, style::al_center);
}

void RegexToggle::onStateChanged(State was, StateChangeSource source) {
	update();
}

class DialogsRegex final {
public:
	explicit DialogsRegex(DialogsRegexDescriptor &&descriptor);
	~DialogsRegex();

	void setState(const Dialogs::SearchState &state);
	[[nodiscard]] bool search(const Dialogs::SearchState &state);
	[[nodiscard]] bool searchMore();
	[[nodiscard]] QWidget *bottom() const;
	[[nodiscard]] QString quote(FullMsgId id, const QString &query) const;

private:
	[[nodiscard]] bool eligible() const;
	[[nodiscard]] bool active() const;
	void toggle();
	void refresh();
	void apply();
	void loadOlder();
	void updateToggle();
	void updateGeometry();
	void updateMargins();
	void updateBottom();

	const not_null<QWidget*> _widget;
	const not_null<Ui::InputField*> _field;
	const not_null<Ui::FadeWrapScaled<Ui::IconButton>*> _from;
	const not_null<Ui::FadeWrapScaled<Ui::IconButton>*> _date;
	Ui::RpWidget * const _type = nullptr;
	const Fn<void(std::vector<not_null<HistoryItem*>>, int)> _apply;
	const Fn<void()> _rerun;
	const Fn<void()> _relayout;
	const base::unique_qptr<RegexToggle> _toggle;
	const base::unique_qptr<Ui::FlatButton> _bottom;

	History *_history = nullptr;
	Scope _scope;
	QString _query;
	bool _stateEligible = false;
	bool _checked = false;
	bool _toggleShown = false;
	bool _fromShown = false;
	bool _marginsOverridden = false;
	std::optional<QMargins> _appliedMargins;
	bool _bottomShown = false;
	bool _autoLoad = false;
	bool _loadRequested = false;
	int _hitsBeforeLoad = 0;
	std::unique_ptr<Engine> _engine;
	rpl::lifetime _engineLifetime;
	rpl::lifetime _lifetime;

};

[[nodiscard]] base::flat_map<not_null<QWidget*>, DialogsRegex*> &Registry() {
	static auto result = base::flat_map<not_null<QWidget*>, DialogsRegex*>();
	return result;
}

[[nodiscard]] DialogsRegex *Lookup(not_null<QWidget*> widget) {
	const auto &registry = Registry();
	const auto i = registry.find(widget);
	return (i != end(registry)) ? i->second : nullptr;
}

DialogsRegex::DialogsRegex(DialogsRegexDescriptor &&descriptor)
: _widget(descriptor.widget)
, _field(descriptor.field)
, _from(descriptor.from)
, _date(descriptor.date)
, _type(descriptor.type)
, _apply(std::move(descriptor.apply))
, _rerun(std::move(descriptor.rerun))
, _relayout(std::move(descriptor.relayout))
, _toggle(base::make_unique_q<RegexToggle>(
	_field->parentWidget(),
	QSize(st::dialogsCalendar.width, st::dialogsCalendar.height)))
, _bottom(base::make_unique_q<Ui::FlatButton>(
	_widget,
	QString(),
	st::dialogsLoadMoreButton)) {
	Registry().emplace(_widget, this);

	_toggle->hide();
	_toggle->setClickedCallback([=] { toggle(); });
	_bottom->hide();
	_bottom->setClickedCallback([=] { loadOlder(); });

	rpl::merge(
		_from->geometryValue() | rpl::to_empty,
		_from->toggledValue() | rpl::to_empty,
		_date->geometryValue() | rpl::to_empty,
		_date->toggledValue() | rpl::to_empty
	) | rpl::on_next([=] {
		updateGeometry();
	}, _lifetime);
	if (_type) {
		_type->shownValue() | rpl::skip(1) | rpl::on_next([=] {
			updateGeometry();
		}, _lifetime);
	}

	RegexSearchInChatsValue(
	) | rpl::skip(1) | rpl::on_next([=] {
		const auto wasActive = active();
		if (!RegexSearchInChats()) {
			_checked = false;
			_engine = nullptr;
			_engineLifetime.destroy();
		}
		updateToggle();
		updateBottom();
		if (wasActive != active()) {
			_rerun();
		}
	}, _lifetime);
}

DialogsRegex::~DialogsRegex() {
	Registry().remove(_widget);
}

bool DialogsRegex::eligible() const {
	return _stateEligible && RegexSearchInChats();
}

bool DialogsRegex::active() const {
	return _checked && eligible() && !_query.isEmpty();
}

void DialogsRegex::setState(const Dialogs::SearchState &state) {
	using Tab = Dialogs::ChatSearchTab;
	if (_fromShown != _from->toggled()) {
		_fromShown = _from->toggled();
		_marginsOverridden = true;
	}
	const auto history = state.inChat.owningHistory();
	_stateEligible = history
		&& state.tags.empty()
		&& ((state.tab == Tab::ThisPeer) || (state.tab == Tab::ThisTopic));
	if (_history != history) {
		_history = history;
		_engine = nullptr;
		_engineLifetime.destroy();
	}
	const auto topic = state.inChat.topic();
	const auto sublist = state.inChat.sublist();
	_scope = Scope{
		.topicRootId = topic ? topic->rootId() : MsgId(),
		.from = (sublist
			? sublist->sublistPeer().get()
			: state.fromPeer),
	};
	_query = state.query;
	updateToggle();
	if (_marginsOverridden) {
		updateGeometry();
	}
	updateBottom();
}

bool DialogsRegex::search(const Dialogs::SearchState &state) {
	setState(state);
	if (!active()) {
		return false;
	}
	if (!_engine) {
		_engine = std::make_unique<Engine>(not_null(_history));
		_engine->updates() | rpl::on_next([=] {
			refresh();
		}, _engineLifetime);
	}
	_engine->setScope(_scope);
	_engine->setPattern(_query);
	_autoLoad = false;
	_loadRequested = false;
	apply();
	updateBottom();
	return true;
}

bool DialogsRegex::searchMore() {
	if (!active()) {
		return false;
	} else if (_autoLoad && _engine && !_engine->loading()) {
		_autoLoad = false;
		loadOlder();
	}
	return true;
}

QWidget *DialogsRegex::bottom() const {
	return _bottom.get();
}

QString DialogsRegex::quote(FullMsgId id, const QString &query) const {
	if (!active() || !_engine) {
		return query;
	}
	const auto index = _engine->indexOf(id);
	return (index >= 0) ? _engine->hits()[index].quote : query;
}

void DialogsRegex::toggle() {
	_checked = !_checked;
	if (!_checked) {
		_engine = nullptr;
		_engineLifetime.destroy();
	}
	updateToggle();
	updateBottom();
	_rerun();
}

void DialogsRegex::refresh() {
	if (!active() || !_engine) {
		return;
	}
	if (_loadRequested && !_engine->loading()) {
		_loadRequested = false;
		_autoLoad = (int(_engine->hits().size()) > _hitsBeforeLoad);
	}
	apply();
	updateBottom();
}

void DialogsRegex::apply() {
	auto items = std::vector<not_null<HistoryItem*>>();
	const auto &owner = _history->owner();
	for (const auto &hit : _engine->hits()) {
		if (const auto item = owner.message(hit.id)) {
			items.push_back(item);
		}
	}
	const auto count = int(items.size());
	_toggle->setError(!_engine->valid());
	_apply(std::move(items), count);
}

void DialogsRegex::loadOlder() {
	if (!_engine || _engine->loading()) {
		return;
	}
	_hitsBeforeLoad = int(_engine->hits().size());
	_loadRequested = true;
	_engine->loadOlder();
	updateBottom();
}

void DialogsRegex::updateToggle() {
	const auto shown = eligible();
	DialogsSearchTypeBlock(_widget, _checked && shown);
	_toggle->setChecked(_checked);
	_toggle->setError(active() && _engine && !_engine->valid());
	if (_toggleShown != shown) {
		_toggleShown = shown;
		_toggle->setVisible(shown);
		updateGeometry();
	}
}

void DialogsRegex::updateGeometry() {
	auto right = _from->toggled()
		? _from->x()
		: _date->toggled()
		? _date->x()
		: (_date->x() + _date->width());
	const auto top = [&](QWidget *widget) {
		return _field->y() + (_field->height() - widget->height()) / 2;
	};
	if (_type) {
		_type->move(right - _type->width(), top(_type));
		if (!_type->isHidden()) {
			right = _type->x();
		}
	}
	_toggle->move(right - _toggle->width(), top(_toggle.get()));
	updateMargins();
}

void DialogsRegex::updateMargins() {
	const auto typeShown = _type && !_type->isHidden();
	const auto shown = _toggleShown || typeShown;
	if (!shown && !_appliedMargins) {
		return;
	}
	auto margins = QMargins();
	if (shown) {
		const auto left = _toggleShown ? _toggle->x() : _type->x();
		const auto right = _field->x() + _field->width() - left;
		margins.setRight(
			std::max(right - _field->st().textMargins.right(), 0));
	} else if (_from->toggled()) {
		margins.setRight(_from->width());
	}
	const auto applied = shown
		? std::make_optional(margins)
		: std::nullopt;
	if (!_marginsOverridden && _appliedMargins == applied) {
		return;
	}
	_marginsOverridden = false;
	_appliedMargins = applied;
	_field->setAdditionalMargins(margins);
}

void DialogsRegex::updateBottom() {
	const auto shown = active()
		&& _engine
		&& !_engine->empty()
		&& (!_engine->valid() || !_engine->loadedAll());
	if (shown) {
		const auto invalid = !_engine->valid();
		const auto loading = _engine->loading();
		_bottom->setText(Lower(invalid
			? u"Invalid regular expression"_q
			: loading
			? u"Loading..."_q
			: u"Load older messages"_q));
		_bottom->setDisabled(invalid || loading);
	}
	if (_bottomShown != shown) {
		_bottomShown = shown;
		_bottom->setVisible(shown);
		_relayout();
	}
}

} // namespace

void SetupDialogsRegexSearch(DialogsRegexDescriptor &&descriptor) {
	const auto widget = descriptor.widget;
	widget->lifetime().make_state<DialogsRegex>(std::move(descriptor));
}

void DialogsRegexState(
		not_null<QWidget*> widget,
		const Dialogs::SearchState &state) {
	if (const auto regex = Lookup(widget)) {
		regex->setState(state);
	}
}

bool DialogsRegexSearch(
		not_null<QWidget*> widget,
		const Dialogs::SearchState &state) {
	const auto regex = Lookup(widget);
	return regex && regex->search(state);
}

bool DialogsRegexSearchMore(not_null<QWidget*> widget) {
	const auto regex = Lookup(widget);
	return regex && regex->searchMore();
}

QWidget *DialogsRegexBottom(not_null<QWidget*> widget) {
	const auto regex = Lookup(widget);
	return regex ? regex->bottom() : nullptr;
}

QString DialogsRegexQuote(
		not_null<QWidget*> widget,
		FullMsgId id,
		const QString &query) {
	const auto regex = Lookup(widget);
	return regex ? regex->quote(id, query) : query;
}

class ComposeRegexSearch::Impl final {
public:
	explicit Impl(ComposeRegexDescriptor &&descriptor);

	[[nodiscard]] bool active() const;
	void setTopMsgId(MsgId topMsgId);
	void setPinnedOnly(bool pinnedOnly);
	[[nodiscard]] auto serverRequests() const
	-> rpl::producer<Api::MessagesSearch::Request>;

private:
	void toggle();
	void search();
	void refresh();
	void show(int index);
	void navigate(int delta);
	void loadOlder();
	void updateControls();
	void updateGeometry();
	[[nodiscard]] int currentIndex() const;
	[[nodiscard]] bool canLoadOlder() const;
	[[nodiscard]] bool handleKey(not_null<QKeyEvent*> e);

	const not_null<Ui::RpWidget*> _bar;
	const not_null<Ui::RpWidget*> _field;
	const not_null<History*> _history;
	const Fn<void(not_null<HistoryItem*>, QString)> _activate;
	const base::unique_qptr<Ui::RpWidget> _overlay;
	const not_null<Ui::FlatLabel*> _counter;
	const not_null<Ui::LinkButton*> _load;
	const not_null<Ui::IconButton*> _newer;
	const not_null<Ui::IconButton*> _older;
	const base::unique_qptr<RegexToggle> _toggle;

	Scope _scope;
	Api::MessagesSearch::Request _request;
	std::unique_ptr<Engine> _engine;
	rpl::lifetime _engineLifetime;
	FullMsgId _current;
	bool _checked = false;
	bool _pendingOlder = false;
	rpl::event_stream<Api::MessagesSearch::Request> _serverRequests;
	rpl::lifetime _lifetime;

};

ComposeRegexSearch::Impl::Impl(ComposeRegexDescriptor &&descriptor)
: _bar(descriptor.bar)
, _field(descriptor.field)
, _history(descriptor.history)
, _activate(std::move(descriptor.activate))
, _overlay(base::make_unique_q<Ui::RpWidget>(_bar))
, _counter(Ui::CreateChild<Ui::FlatLabel>(
	_overlay.get(),
	st::defaultSettingsRightLabel))
, _load(Ui::CreateChild<Ui::LinkButton>(
	_overlay.get(),
	Lower(u"Load older"_q)))
, _newer(Ui::CreateChild<Ui::IconButton>(_overlay.get(), st::calendarNext))
, _older(Ui::CreateChild<Ui::IconButton>(
	_overlay.get(),
	st::calendarPrevious))
, _toggle(base::make_unique_q<RegexToggle>(
	_bar,
	QSize(st::dialogsCalendar.width, st::dialogsCalendar.height))) {
	_request.query = descriptor.query;

	_overlay->hide();
	_counter->setAttribute(Qt::WA_TransparentForMouseEvents);
	_overlay->paintRequest(
	) | rpl::on_next([=](const QRect &r) {
		QPainter(_overlay.get()).fillRect(r, st::dialogsBg);
	}, _overlay->lifetime());

	_toggle->show();
	_toggle->setClickedCallback([=] { toggle(); });
	_load->setClickedCallback([=] { loadOlder(); });
	_newer->setClickedCallback([=] { navigate(-1); });
	_older->setClickedCallback([=] { navigate(1); });

	_bar->sizeValue(
	) | rpl::on_next([=] {
		updateGeometry();
	}, _lifetime);

	std::move(
		descriptor.requests
	) | rpl::on_next([=](Api::MessagesSearch::Request request) {
		_request = request;
		if (_scope.from != request.from) {
			_scope.from = request.from;
		}
		if (_checked) {
			search();
		}
	}, _lifetime);

	base::install_event_filter(
		_overlay.get(),
		QCoreApplication::instance(),
		[=](not_null<QEvent*> e) {
			return (e->type() == QEvent::KeyPress
				&& handleKey(static_cast<QKeyEvent*>(e.get())))
				? base::EventFilterResult::Cancel
				: base::EventFilterResult::Continue;
		});
}

bool ComposeRegexSearch::Impl::active() const {
	return _checked;
}

void ComposeRegexSearch::Impl::setTopMsgId(MsgId topMsgId) {
	_scope.topicRootId = topMsgId;
	if (_checked) {
		search();
	}
}

void ComposeRegexSearch::Impl::setPinnedOnly(bool pinnedOnly) {
	_scope.pinnedOnly = pinnedOnly;
	if (_checked) {
		search();
	}
}

auto ComposeRegexSearch::Impl::serverRequests() const
-> rpl::producer<Api::MessagesSearch::Request> {
	return _serverRequests.events();
}

void ComposeRegexSearch::Impl::toggle() {
	_checked = !_checked;
	_toggle->setChecked(_checked);
	if (_checked) {
		_engine = std::make_unique<Engine>(_history);
		_engine->updates() | rpl::on_next([=] {
			refresh();
		}, _engineLifetime);
		_overlay->show();
		_toggle->raise();
		search();
	} else {
		_engineLifetime.destroy();
		_engine = nullptr;
		_current = FullMsgId();
		_pendingOlder = false;
		_toggle->setError(false);
		_overlay->hide();
		_serverRequests.fire_copy(_request);
	}
}

void ComposeRegexSearch::Impl::search() {
	_engine->setScope(_scope);
	_engine->setPattern(_request.query);
	_current = FullMsgId();
	_pendingOlder = false;
	if (!_engine->hits().empty()) {
		show(0);
	} else {
		updateControls();
	}
}

void ComposeRegexSearch::Impl::refresh() {
	const auto index = currentIndex();
	if (index < 0) {
		_current = FullMsgId();
	}
	if (_pendingOlder) {
		const auto next = index + 1;
		if (next < int(_engine->hits().size())) {
			_pendingOlder = false;
			show(next);
			return;
		} else if (!_engine->loading()) {
			_pendingOlder = false;
		}
	}
	updateControls();
}

void ComposeRegexSearch::Impl::show(int index) {
	const auto &hit = _engine->hits()[index];
	_current = hit.id;
	const auto quote = hit.quote;
	updateControls();
	if (const auto item = _history->owner().message(_current)) {
		_activate(item, quote);
	}
}

void ComposeRegexSearch::Impl::navigate(int delta) {
	if (!_engine) {
		return;
	}
	const auto index = currentIndex();
	const auto size = int(_engine->hits().size());
	if (delta < 0) {
		if (index > 0) {
			show(index - 1);
		}
	} else if (index + 1 < size) {
		show(index + 1);
	} else if (canLoadOlder()) {
		_pendingOlder = true;
		loadOlder();
	}
}

void ComposeRegexSearch::Impl::loadOlder() {
	if (!canLoadOlder()) {
		return;
	}
	_engine->loadOlder();
	updateControls();
}

int ComposeRegexSearch::Impl::currentIndex() const {
	return (_engine && _current) ? _engine->indexOf(_current) : -1;
}

bool ComposeRegexSearch::Impl::canLoadOlder() const {
	return _engine
		&& !_engine->empty()
		&& _engine->valid()
		&& !_engine->loading()
		&& !_engine->loadedAll();
}

void ComposeRegexSearch::Impl::updateControls() {
	if (!_engine) {
		return;
	}
	const auto invalid = !_engine->valid();
	const auto size = int(_engine->hits().size());
	const auto index = currentIndex();
	_toggle->setError(invalid);
	_counter->setTextColorOverride(invalid
		? std::make_optional(st::boxTextFgError->c)
		: std::nullopt);
	_counter->setText(invalid
		? Lower(u"Invalid regular expression"_q)
		: _engine->empty()
		? QString()
		: !size
		? tr::lng_search_messages_none(tr::now)
		: (index >= 0)
		? tr::lng_search_messages_n_of_amount(
			tr::now,
			lt_n,
			QString::number(index + 1),
			lt_amount,
			QString::number(size))
		: Lower(Plural(u"%1 found"_q, u"%1 found"_q, size)).arg(size));

	const auto loading = _engine->loading();
	_load->setText(Lower(loading ? u"Loading..."_q : u"Load older"_q));
	_load->setVisible(loading || canLoadOlder());

	const auto newerDisabled = (index <= 0);
	const auto olderDisabled = (index + 1 >= size) && !canLoadOlder();
	_newer->setAttribute(Qt::WA_TransparentForMouseEvents, newerDisabled);
	_older->setAttribute(Qt::WA_TransparentForMouseEvents, olderDisabled);
	_newer->setIconOverride(newerDisabled
		? &st::calendarNextDisabled
		: nullptr);
	_older->setIconOverride(olderDisabled
		? &st::calendarPreviousDisabled
		: nullptr);
	updateGeometry();
}

void ComposeRegexSearch::Impl::updateGeometry() {
	const auto size = _bar->size();
	const auto height = size.height();
	_overlay->setGeometry(QRect(QPoint(), size));
	_newer->moveToRight(0, (height - _newer->height()) / 2);
	_older->moveToRight(
		_newer->width(),
		(height - _older->height()) / 2);
	const auto arrows = _newer->width() + _older->width();
	_toggle->moveToRight(arrows, (height - _toggle->height()) / 2);
	_load->moveToRight(
		arrows + _toggle->width() + st::topBarActionSkip,
		(height - _load->height()) / 2);
	_counter->moveToLeft(
		st::topBarActionSkip,
		(height - _counter->height()) / 2);
}

bool ComposeRegexSearch::Impl::handleKey(not_null<QKeyEvent*> e) {
	if (!_checked
		|| (!Ui::InFocusChain(_field) && !Ui::InFocusChain(_bar))) {
		return false;
	}
	const auto modifiers = e->modifiers() & ~Qt::KeypadModifier;
	const auto key = e->key();
	const auto plain = (modifiers == Qt::NoModifier);
	if ((key == Qt::Key_Up && plain) || (key == Qt::Key_F3 && plain)) {
		navigate(1);
		return true;
	} else if ((key == Qt::Key_Down && plain)
		|| (key == Qt::Key_F3 && modifiers == Qt::ShiftModifier)) {
		navigate(-1);
		return true;
	}
	return false;
}

ComposeRegexSearch::ComposeRegexSearch(
	ComposeRegexDescriptor &&descriptor)
: _impl(RegexSearchInChats()
	? std::make_unique<Impl>(std::move(descriptor))
	: nullptr) {
}

ComposeRegexSearch::~ComposeRegexSearch() = default;

bool ComposeRegexSearch::active() const {
	return _impl && _impl->active();
}

void ComposeRegexSearch::setTopMsgId(MsgId topMsgId) {
	if (_impl) {
		_impl->setTopMsgId(topMsgId);
	}
}

void ComposeRegexSearch::setPinnedOnly(bool pinnedOnly) {
	if (_impl) {
		_impl->setPinnedOnly(pinnedOnly);
	}
}

auto ComposeRegexSearch::serverRequests() const
-> rpl::producer<Api::MessagesSearch::Request> {
	using Request = Api::MessagesSearch::Request;
	return _impl ? _impl->serverRequests() : rpl::never<Request>();
}

} // namespace Tele
