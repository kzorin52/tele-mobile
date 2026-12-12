#include "tele/tele_bookmarks.h"

#include "api/api_common.h"
#include "apiwrap.h"
#include "base/event_filter.h"
#include "base/unixtime.h"
#include "data/data_forum_topic.h"
#include "data/data_messages.h"
#include "data/data_peer.h"
#include "data/data_session.h"
#include "data/data_thread.h"
#include "history/history.h"
#include "history/history_inner_widget.h"
#include "history/history_item.h"
#include "history/view/history_view_corner_buttons.h"
#include "history/view/history_view_element.h"
#include "history/view/history_view_list_widget.h"
#include "lang/lang_keys.h"
#include "main/main_session.h"
#include "main/session/session_show.h"
#include "storage/details/storage_file_utilities.h"
#include "storage/storage_account.h"
#include "tele/tele_bookmarks_box.h"
#include "tele/tele_ghost.h"
#include "tele/tele_lowercase.h"
#include "tele/tele_notices.h"
#include "tele/tele_options.h"
#include "tele/tele_shot_sharp.h"
#include "ui/chat/chat_style.h"
#include "ui/effects/animations.h"
#include "ui/effects/ripple_animation.h"
#include "ui/layers/generic_box.h"
#include "ui/painter.h"
#include "ui/rp_widget.h"
#include "ui/toast/toast.h"
#include "ui/unread_badge_paint.h"
#include "ui/widgets/buttons.h"
#include "ui/widgets/elastic_scroll.h"
#include "ui/widgets/fields/input_field.h"
#include "ui/widgets/menu/menu_add_action_callback.h"
#include "ui/widgets/popup_menu.h"
#include "ui/widgets/scroll_area.h"
#include "window/window_session_controller.h"
#include "styles/style_chat.h"
#include "styles/style_chat_helpers.h"
#include "styles/style_layers.h"
#include "styles/style_menu_icons.h"

namespace Tele {
namespace {

using namespace Storage::details;

constexpr auto kMagic = quint32(0x7E1EB00C);
constexpr auto kVersion = qint32(1);
constexpr auto kMaxEntries = quint32(65536);
constexpr auto kMaxName = 128;
constexpr auto kMaxPreview = 256;

using ThreadKey = std::pair<PeerId, MsgId>;

struct Entry {
	MsgId topicRootId = 0;
	QString name;
	QString preview;
	TimeId date = 0;
};

struct Icon {
	QImage image;
	QRgb color = 0;
	int size = 0;
};

[[nodiscard]] rpl::event_stream<> &Changes() {
	static auto result = rpl::event_stream<>();
	return result;
}

[[nodiscard]] Icon &CachedIcon() {
	static auto result = Icon();
	return result;
}

[[nodiscard]] QString Flatten(QString text) {
	for (auto &ch : text) {
		if (ch == QChar('\n')
			|| ch == QChar::LineSeparator
			|| ch == QChar::ParagraphSeparator) {
			ch = QChar(' ');
		}
	}
	return text.simplified();
}

[[nodiscard]] QString PreviewOf(not_null<const HistoryItem*> item) {
	return Flatten(item->notificationText().text).left(kMaxPreview);
}

[[nodiscard]] ThreadKey KeyOf(not_null<Data::Thread*> thread) {
	const auto topic = thread->asTopic();
	return { thread->peer()->id, topic ? topic->rootId() : MsgId() };
}

[[nodiscard]] MsgId TopicRootOf(not_null<HistoryItem*> item) {
	return item->history()->peer->isForum() ? item->topicRootId() : MsgId();
}

[[nodiscard]] bool Bookmarkable(not_null<const HistoryItem*> item) {
	return item->isRegular()
		&& IsServerMsgId(item->id)
		&& !item->isScheduled()
		&& !item->isBusinessShortcut();
}

class Store final {
public:
	explicit Store(not_null<Main::Session*> session);
	~Store();

	[[nodiscard]] static Store *Find(not_null<Main::Session*> session);

	[[nodiscard]] const Entry *find(FullMsgId id) const;
	[[nodiscard]] std::vector<Bookmark> list(
		not_null<Data::Thread*> thread) const;
	[[nodiscard]] std::vector<Bookmark> all() const;
	void add(not_null<HistoryItem*> item);
	void rename(FullMsgId id, const QString &name);
	void remove(FullMsgId id);

	[[nodiscard]] FullMsgId returnPoint(ThreadKey key) const;
	void setReturnPoint(ThreadKey key, FullMsgId id);
	void clearReturnPoint(ThreadKey key);

private:
	[[nodiscard]] static base::flat_map<
		not_null<Main::Session*>,
		not_null<Store*>> &Registry();

	[[nodiscard]] QString folder() const;
	void read();
	void write() const;
	void changed(FullMsgId id);
	void removed(not_null<const HistoryItem*> item);
	void refreshViews() const;

	const not_null<Main::Session*> _session;
	base::flat_map<FullMsgId, Entry> _entries;
	base::flat_map<ThreadKey, FullMsgId> _returns;
	bool _cleared = false;
	rpl::lifetime _lifetime;

};

Store::Store(not_null<Main::Session*> session)
: _session(session) {
	Registry().emplace(session, this);
	read();

	const auto owner = &session->data();
	owner->itemRemoved(
	) | rpl::on_next([=](not_null<const HistoryItem*> item) {
		removed(item);
	}, _lifetime);

	owner->sessionDataAboutToBeCleared(
	) | rpl::on_next([=] {
		_cleared = true;
	}, _lifetime);

	MessageBookmarksChanges(
	) | rpl::on_next([=] {
		refreshViews();
		Changes().fire({});
	}, _lifetime);

	ReturnPointChanges(
	) | rpl::on_next([] {
		Changes().fire({});
	}, _lifetime);
}

Store::~Store() {
	Registry().remove(_session);
}

base::flat_map<
		not_null<Main::Session*>,
		not_null<Store*>> &Store::Registry() {
	static auto result = base::flat_map<
		not_null<Main::Session*>,
		not_null<Store*>>();
	return result;
}

Store *Store::Find(not_null<Main::Session*> session) {
	const auto &registry = Registry();
	const auto i = registry.find(session);
	return (i != end(registry)) ? i->second.get() : nullptr;
}

const Entry *Store::find(FullMsgId id) const {
	const auto i = _entries.find(id);
	return (i != end(_entries)) ? &i->second : nullptr;
}

std::vector<Bookmark> Store::list(not_null<Data::Thread*> thread) const {
	const auto peer = thread->peer()->id;
	const auto topic = thread->asTopic();
	const auto root = topic ? topic->rootId() : MsgId();
	auto result = std::vector<Bookmark>();
	for (const auto &[id, entry] : _entries) {
		if (id.peer != peer || (topic && entry.topicRootId != root)) {
			continue;
		}
		result.push_back({
			.id = id,
			.topicRootId = entry.topicRootId,
			.name = entry.name,
			.preview = entry.preview,
			.date = entry.date,
		});
	}
	return result;
}

std::vector<Bookmark> Store::all() const {
	auto result = std::vector<Bookmark>();
	result.reserve(_entries.size());
	for (const auto &[id, entry] : _entries) {
		result.push_back({
			.id = id,
			.topicRootId = entry.topicRootId,
			.name = entry.name,
			.preview = entry.preview,
			.date = entry.date,
		});
	}
	return result;
}

void Store::add(not_null<HistoryItem*> item) {
	_entries[item->fullId()] = Entry{
		.topicRootId = TopicRootOf(item),
		.preview = PreviewOf(item),
		.date = base::unixtime::now(),
	};
	changed(item->fullId());
}

void Store::rename(FullMsgId id, const QString &name) {
	const auto i = _entries.find(id);
	if (i == end(_entries)) {
		return;
	}
	i->second.name = name.trimmed().left(kMaxName);
	changed(id);
}

void Store::remove(FullMsgId id) {
	if (_entries.remove(id)) {
		changed(id);
	}
}

FullMsgId Store::returnPoint(ThreadKey key) const {
	const auto i = _returns.find(key);
	return (i != end(_returns)) ? i->second : FullMsgId();
}

void Store::setReturnPoint(ThreadKey key, FullMsgId id) {
	auto &point = _returns[key];
	if (point != id) {
		point = id;
		write();
		Changes().fire({});
	}
}

void Store::clearReturnPoint(ThreadKey key) {
	if (_returns.remove(key)) {
		write();
		Changes().fire({});
	}
}

QString Store::folder() const {
	const auto support = _session->local().supportModePath();
	return QFileInfo(support).absolutePath() + '/';
}

void Store::read() {
	auto file = FileReadDescriptor();
	const auto key = _session->local().peekLegacyLocalKey();
	if (!key
		|| !ReadEncryptedFile(file, u"tele_bookmarks"_q, folder(), key)) {
		return;
	}
	auto magic = quint32();
	auto version = qint32();
	auto owner = quint64();
	auto count = quint32();
	file.stream >> magic >> version >> owner >> count;
	if (file.stream.status() != QDataStream::Ok
		|| magic != kMagic
		|| version != kVersion
		|| owner != _session->uniqueId()
		|| count > kMaxEntries) {
		return;
	}
	auto entries = base::flat_map<FullMsgId, Entry>();
	for (auto i = quint32(); i != count; ++i) {
		auto peer = quint64();
		auto msg = qint64();
		auto root = qint64();
		auto name = QString();
		auto preview = QString();
		auto date = qint32();
		file.stream >> peer >> msg >> root >> name >> preview >> date;
		if (file.stream.status() != QDataStream::Ok) {
			return;
		} else if (peer && msg > 0) {
			entries.emplace(
				FullMsgId(PeerId(PeerIdHelper(peer)), MsgId(msg)),
				Entry{
					.topicRootId = MsgId(root),
					.name = name.left(kMaxName),
					.preview = preview.left(kMaxPreview),
					.date = TimeId(date),
				});
		}
	}
	auto points = quint32();
	file.stream >> points;
	if (file.stream.status() != QDataStream::Ok || points > kMaxEntries) {
		return;
	}
	auto returns = base::flat_map<ThreadKey, FullMsgId>();
	for (auto i = quint32(); i != points; ++i) {
		auto peer = quint64();
		auto root = qint64();
		auto itemPeer = quint64();
		auto itemMsg = qint64();
		file.stream >> peer >> root >> itemPeer >> itemMsg;
		if (file.stream.status() != QDataStream::Ok) {
			return;
		} else if (peer && itemPeer && itemMsg > 0) {
			returns.emplace(
				ThreadKey(PeerId(PeerIdHelper(peer)), MsgId(root)),
				FullMsgId(PeerId(PeerIdHelper(itemPeer)), MsgId(itemMsg)));
		}
	}
	_entries = std::move(entries);
	_returns = std::move(returns);
}

void Store::write() const {
	const auto key = _session->local().peekLegacyLocalKey();
	if (!key) {
		return;
	}
	auto size = sizeof(quint32) * 4 + sizeof(quint64);
	for (const auto &[id, entry] : _entries) {
		size += sizeof(quint64) * 3 + sizeof(qint32) + sizeof(quint32) * 2;
		size += (entry.name.size() + entry.preview.size()) * sizeof(ushort);
	}
	size += _returns.size() * sizeof(quint64) * 4;
	auto data = EncryptedDescriptor(size);
	data.stream
		<< kMagic
		<< kVersion
		<< quint64(_session->uniqueId())
		<< quint32(_entries.size());
	for (const auto &[id, entry] : _entries) {
		data.stream
			<< quint64(id.peer.value)
			<< qint64(id.msg.bare)
			<< qint64(entry.topicRootId.bare)
			<< entry.name
			<< entry.preview
			<< qint32(entry.date);
	}
	data.stream << quint32(_returns.size());
	for (const auto &[thread, id] : _returns) {
		data.stream
			<< quint64(thread.first.value)
			<< qint64(thread.second.bare)
			<< quint64(id.peer.value)
			<< qint64(id.msg.bare);
	}
	auto file = FileWriteDescriptor(u"tele_bookmarks"_q, folder());
	file.writeEncrypted(data, key);
}

void Store::changed(FullMsgId id) {
	write();
	if (const auto item = _session->data().message(id)) {
		_session->data().requestItemViewRefresh(item);
	}
	Changes().fire({});
}

void Store::removed(not_null<const HistoryItem*> item) {
	if (_cleared) {
		return;
	}
	const auto id = item->fullId();
	auto dirty = MessageBookmarks() && _entries.remove(id);
	if (ReturnPoint()) {
		for (auto i = begin(_returns); i != end(_returns);) {
			if (i->second == id) {
				i = _returns.erase(i);
				dirty = true;
			} else {
				++i;
			}
		}
	}
	if (dirty) {
		write();
		Changes().fire({});
	}
}

void Store::refreshViews() const {
	for (const auto &[id, entry] : _entries) {
		if (const auto item = _session->data().message(id)) {
			_session->data().requestItemViewRefresh(item);
		}
	}
}

void RenameBox(
		not_null<Ui::GenericBox*> box,
		not_null<Main::Session*> session,
		FullMsgId id) {
	const auto store = Store::Find(session);
	const auto entry = store ? store->find(id) : nullptr;
	box->setTitle(rpl::single(Lower(u"Rename bookmark"_q)));
	const auto field = box->addRow(object_ptr<Ui::InputField>(
		box,
		st::defaultInputField,
		rpl::single(Lower(u"Name"_q)),
		entry ? entry->name : QString()));
	field->setMaxLength(kMaxName);
	box->setFocusCallback([=] {
		field->setFocusFast();
	});
	const auto weak = base::make_weak(session);
	const auto save = [=] {
		if (const auto strong = weak.get()) {
			if (const auto store = Store::Find(strong)) {
				store->rename(id, field->getLastText());
			}
		}
		box->closeBox();
	};
	field->submits() | rpl::on_next(save, field->lifetime());
	box->addButton(tr::lng_settings_save(), save);
	box->addButton(tr::lng_cancel(), [=] { box->closeBox(); });
}

class JumpButton final : public Ui::RippleButton {
public:
	JumpButton(QWidget *parent, const style::TwoIconButton &st, bool up);

	void setCount(int count);

private:
	void paintEvent(QPaintEvent *e) override;
	QImage prepareRippleMask() const override;
	QPoint prepareRippleStartPosition() const override;

	const style::TwoIconButton &_st;
	const bool _up = false;
	int _count = 0;

};

JumpButton::JumpButton(
	QWidget *parent,
	const style::TwoIconButton &st,
	bool up)
: RippleButton(parent, st.ripple)
, _st(st)
, _up(up) {
	resize(_st.width, _st.height);
	setCursor(style::cur_pointer);
	hide();
}

void JumpButton::setCount(int count) {
	if (_count != count) {
		_count = count;
		update();
	}
}

QImage JumpButton::prepareRippleMask() const {
	return Ui::RippleAnimation::EllipseMask(
		QSize(_st.rippleAreaSize, _st.rippleAreaSize));
}

QPoint JumpButton::prepareRippleStartPosition() const {
	return mapFromGlobal(QCursor::pos()) - _st.rippleAreaPosition;
}

void JumpButton::paintEvent(QPaintEvent *e) {
	auto p = QPainter(this);
	const auto over = isOver() || isDown();
	(over ? _st.iconBelowOver : _st.iconBelow).paint(
		p,
		_st.iconPosition,
		width());
	paintRipple(p, _st.rippleAreaPosition.x(), _st.rippleAreaPosition.y());
	const auto &below = _st.iconBelow;
	const auto center = QPointF(_st.iconPosition)
		+ QPointF(below.width(), below.height()) / 2.;
	if (_up) {
		p.save();
		p.translate(center);
		p.rotate(180.);
		p.translate(-center);
		(over ? _st.iconAboveOver : _st.iconAbove).paint(
			p,
			_st.iconPosition,
			width());
		p.restore();
	} else {
		const auto &icon = st::menuIconSavedMessages;
		icon.paint(
			p,
			(center - QPointF(icon.width(), icon.height()) / 2.).toPoint(),
			width(),
			(over ? st::historyToDownFgOver : st::historyToDownFg)->c);
	}
	if (_count > 0) {
		auto st = Ui::UnreadBadgeStyle();
		st.align = style::al_center;
		st.font = st::historyToDownBadgeFont;
		st.size = st::historyToDownBadgeSize;
		st.sizeId = Ui::UnreadBadgeSize::HistoryToDown;
		Ui::PaintUnreadBadge(p, QString::number(_count), width(), 0, st, 4);
	}
}

struct CornerButton {
	CornerButton(QWidget *parent, const style::TwoIconButton &st, bool up)
	: widget(parent, st, up) {
	}

	object_ptr<JumpButton> widget;
	Ui::Animations::Simple animation;
	bool shown = false;
};

class Corner final {
public:
	Corner(
		not_null<Ui::RpWidget*> column,
		not_null<QWidget*> scroll,
		Fn<bool(QEvent*)> scrollViewportEvent,
		not_null<const Ui::ChatStyle*> st,
		not_null<HistoryView::CornerButtonsDelegate*> delegate,
		Fn<void()> updatePositions);
	~Corner();

	[[nodiscard]] static Corner *Find(not_null<QWidget*> column);
	[[nodiscard]] static std::vector<not_null<Corner*>> All();

	void update();
	[[nodiscard]] QRegion place(QRect below, float64 belowShown);
	void beforeSend(const Api::SendAction &action);
	[[nodiscard]] HistoryItem *readingItem(not_null<Data::Thread*> thread) const;

private:
	struct ScrollState {
		int top = 0;
		int height = 0;
		int max = 0;
		QWidget *list = nullptr;
	};
	using Found = std::pair<HistoryView::Element*, int>;

	[[nodiscard]] static base::flat_map<
		not_null<QWidget*>,
		not_null<Corner*>> &Registry();

	[[nodiscard]] Data::Thread *thread() const;
	[[nodiscard]] ScrollState scrollState() const;
	[[nodiscard]] Found viewAt(const ScrollState &state, int top) const;
	[[nodiscard]] HistoryItem *topVisible(const ScrollState &state) const;
	[[nodiscard]] bool visible(FullMsgId id, const ScrollState &state) const;
	void setShown(CornerButton &button, bool shown);
	void bookmarksClick();
	void returnClick();
	void jump(FullMsgId id, bool removeMissing);

	const not_null<Ui::RpWidget*> _column;
	const not_null<QWidget*> _scroll;
	const Fn<bool(QEvent*)> _scrollViewportEvent;
	const not_null<HistoryView::CornerButtonsDelegate*> _delegate;
	const Fn<void()> _updatePositions;
	rpl::lifetime _stLifetime;
	const style::TwoIconButton &_st;
	CornerButton _returnPoint;
	CornerButton _bookmarks;
	FullMsgId _lastJump;
	ThreadKey _awayKey;
	bool _away = false;
	rpl::lifetime _lifetime;

};

Corner::Corner(
	not_null<Ui::RpWidget*> column,
	not_null<QWidget*> scroll,
	Fn<bool(QEvent*)> scrollViewportEvent,
	not_null<const Ui::ChatStyle*> st,
	not_null<HistoryView::CornerButtonsDelegate*> delegate,
	Fn<void()> updatePositions)
: _column(column)
, _scroll(scroll)
, _scrollViewportEvent(std::move(scrollViewportEvent))
, _delegate(delegate)
, _updatePositions(std::move(updatePositions))
, _st(st->value(_stLifetime, st::historyToDown))
, _returnPoint(column, _st, true)
, _bookmarks(column, _st, false) {
	Registry().emplace(column, this);

	_returnPoint.widget->setAccessibleName(
		Lower(u"Jump to where you were reading"_q));
	_bookmarks.widget->setAccessibleName(Lower(u"Jump to bookmark"_q));
	_returnPoint.widget->setClickedCallback([=] { returnClick(); });
	_bookmarks.widget->setClickedCallback([=] { bookmarksClick(); });
	for (const auto button : {
		_returnPoint.widget.data(),
		_bookmarks.widget.data(),
	}) {
		base::install_event_filter(button, [=](not_null<QEvent*> e) {
			return (e->type() == QEvent::Wheel
				&& _scrollViewportEvent(e.get()))
				? base::EventFilterResult::Cancel
				: base::EventFilterResult::Continue;
		});
	}

	Changes().events(
	) | rpl::on_next([=] {
		if (!_delegate->cornerButtonsIgnoreVisibility()) {
			update();
		}
	}, _lifetime);
}

Corner::~Corner() {
	Registry().remove(_column);
}

base::flat_map<
		not_null<QWidget*>,
		not_null<Corner*>> &Corner::Registry() {
	static auto result = base::flat_map<
		not_null<QWidget*>,
		not_null<Corner*>>();
	return result;
}

Corner *Corner::Find(not_null<QWidget*> column) {
	const auto &registry = Registry();
	const auto i = registry.find(column);
	return (i != end(registry)) ? i->second.get() : nullptr;
}

std::vector<not_null<Corner*>> Corner::All() {
	auto result = std::vector<not_null<Corner*>>();
	for (const auto &[column, corner] : Registry()) {
		result.push_back(corner);
	}
	return result;
}

Data::Thread *Corner::thread() const {
	using Type = HistoryView::CornerButtonType;
	if (!_delegate->cornerButtonsHas(Type::Mentions)) {
		return nullptr;
	}
	const auto result = _delegate->cornerButtonsThread();
	return (result && (result->asHistory() || result->asTopic()))
		? result
		: nullptr;
}

Corner::ScrollState Corner::scrollState() const {
	if (const auto area = dynamic_cast<Ui::ScrollArea*>(_scroll.get())) {
		return {
			.top = area->scrollTop(),
			.height = area->height(),
			.max = area->scrollTopMax(),
			.list = area->widget(),
		};
	} else if (const auto elastic = dynamic_cast<Ui::ElasticScroll*>(
			_scroll.get())) {
		return {
			.top = elastic->scrollTop(),
			.height = elastic->height(),
			.max = elastic->scrollTopMax(),
			.list = elastic->widget(),
		};
	}
	return {};
}

Corner::Found Corner::viewAt(const ScrollState &state, int top) const {
	if (const auto inner = dynamic_cast<HistoryInner*>(state.list)) {
		return inner->findViewForPinnedTracking(top);
	} else if (const auto list = dynamic_cast<HistoryView::ListWidget*>(
			state.list)) {
		return list->findViewForPinnedTracking(top);
	}
	return { nullptr, 0 };
}

HistoryItem *Corner::topVisible(const ScrollState &state) const {
	const auto [view, offset] = viewAt(state, state.top);
	if (!view) {
		return nullptr;
	} else if (offset > 0) {
		const auto next = state.top - offset + view->height();
		if (next < state.top + state.height) {
			const auto below = viewAt(state, next).first;
			if (below && below != view) {
				return below->data();
			}
		}
	}
	return view->data();
}

bool Corner::visible(FullMsgId id, const ScrollState &state) const {
	const auto top = viewAt(state, state.top).first;
	if (!top) {
		return false;
	}
	const auto from = top->data()->fullId();
	if (from.peer != id.peer || id.msg < from.msg) {
		return false;
	}
	const auto bottom = viewAt(state, state.top + state.height - 1).first;
	if (!bottom) {
		return true;
	}
	const auto till = bottom->data()->fullId();
	return (till.peer != id.peer) || (id.msg <= till.msg);
}

void Corner::setShown(CornerButton &button, bool shown) {
	if (button.shown != shown) {
		button.shown = shown;
		button.animation.start(
			_updatePositions,
			shown ? 0. : 1.,
			shown ? 1. : 0.,
			st::historyToDownDuration);
	}
}

void Corner::update() {
	const auto thread = this->thread();
	const auto store = thread ? Store::Find(&thread->session()) : nullptr;
	const auto may = store && _delegate->cornerButtonsUnreadMayBeShown();

	const auto count = (store && MessageBookmarks())
		? int(store->list(thread).size())
		: 0;
	if (count > 0) {
		_bookmarks.widget->setCount(count);
	}
	setShown(_bookmarks, may && count > 0);

	const auto key = thread ? KeyOf(thread) : ThreadKey();
	const auto point = (store && ReturnPoint())
		? store->returnPoint(key)
		: FullMsgId();
	if (point && _scroll->isVisible()) {
		if (_awayKey != key) {
			_awayKey = key;
			_away = false;
		}
		if (!visible(point, scrollState())) {
			_away = true;
		} else if (_away) {
			store->clearReturnPoint(key);
			return;
		}
	}
	setShown(_returnPoint, may && point);
}

QRegion Corner::place(QRect below, float64 belowShown) {
	const auto skip = st::historyUnreadThingsSkip;
	auto bottom = below.y()
		+ below.height()
		- anim::interpolate(0, below.height() + skip, belowShown);
	auto result = QRegion();
	for (const auto button : { &_returnPoint, &_bookmarks }) {
		const auto widget = button->widget.data();
		const auto shown = button->animation.value(button->shown ? 1. : 0.);
		widget->moveToRight(
			anim::interpolate(
				-widget->width(),
				st::historyToDownPosition.x(),
				shown),
			bottom - widget->height());
		bottom -= anim::interpolate(0, widget->height() + skip, shown);
		const auto hidden = !button->shown && !button->animation.animating();
		if (hidden != widget->isHidden()) {
			widget->setVisible(!hidden);
		}
		if (!widget->isHidden()) {
			result += widget->geometry();
		}
	}
	return result;
}

void Corner::beforeSend(const Api::SendAction &action) {
	const auto thread = this->thread();
	if (!thread || action.history != thread->owningHistory()) {
		return;
	} else if (const auto topic = thread->asTopic()) {
		if (action.replyTo.topicRootId != topic->rootId()) {
			return;
		}
	}
	if ((action.options.scheduled && !IsGhostScheduled(action))
		|| action.options.shortcutId
		|| action.replaceMediaOf
		|| !_scroll->isVisible()
		|| _delegate->cornerButtonsIgnoreVisibility()) {
		return;
	}
	const auto state = scrollState();
	if (!state.list) {
		return;
	}
	const auto unloaded = dynamic_cast<HistoryInner*>(state.list)
		&& !action.history->loadedAtBottom();
	if (!unloaded
		&& state.top + st::historyToDownShownAfter >= state.max) {
		return;
	}
	const auto item = topVisible(state);
	const auto store = Store::Find(&thread->session());
	if (!item || !item->isRegular() || !store) {
		return;
	}
	_awayKey = KeyOf(thread);
	_away = false;
	store->setReturnPoint(_awayKey, item->fullId());
}

HistoryItem *Corner::readingItem(not_null<Data::Thread*> thread) const {
	if (!_scroll->isVisible() || _delegate->cornerButtonsThread() != thread) {
		return nullptr;
	}
	const auto state = scrollState();
	if (!state.list) {
		return nullptr;
	}
	const auto item = topVisible(state);
	return (item && item->isRegular()) ? item : nullptr;
}

void Corner::bookmarksClick() {
	const auto thread = this->thread();
	const auto store = thread ? Store::Find(&thread->session()) : nullptr;
	if (!store) {
		return;
	}
	const auto list = store->list(thread);
	if (list.empty()) {
		return;
	}
	const auto state = scrollState();
	const auto last = ranges::find(list, _lastJump, &Bookmark::id);
	auto target = list.back().id;
	if (last != end(list) && state.list && visible(_lastJump, state)) {
		if (last != begin(list)) {
			target = (last - 1)->id;
		}
	} else if (state.list) {
		if (const auto view = viewAt(state, state.top).first) {
			const auto top = view->data()->fullId();
			for (auto i = list.rbegin(); i != list.rend(); ++i) {
				if (i->id.peer == top.peer && i->id.msg <= top.msg) {
					target = i->id;
					break;
				}
			}
		}
	}
	_lastJump = target;
	jump(target, true);
}

void Corner::returnClick() {
	const auto thread = this->thread();
	const auto store = thread ? Store::Find(&thread->session()) : nullptr;
	if (!store) {
		return;
	}
	const auto key = KeyOf(thread);
	const auto point = store->returnPoint(key);
	if (!point) {
		return;
	}
	store->clearReturnPoint(key);
	jump(point, false);
}

void Corner::jump(FullMsgId id, bool removeMissing) {
	const auto thread = this->thread();
	if (!thread) {
		return;
	}
	const auto session = &thread->session();
	if (const auto item = session->data().message(id)) {
		_delegate->cornerButtonsShowAtPosition(item->position());
		return;
	}
	const auto weak = base::make_weak(thread);
	session->api().requestMessageData(
		session->data().peer(id.peer),
		id.msg,
		crl::guard(_column.get(), [=] {
			const auto strong = weak.get();
			if (!strong || this->thread() != strong) {
				return;
			} else if (const auto item = session->data().message(id)) {
				_delegate->cornerButtonsShowAtPosition(item->position());
				return;
			} else if (removeMissing) {
				if (const auto store = Store::Find(session)) {
					store->remove(id);
				}
			}
			ShowTeleToast(
				_scroll.get(),
				tr::lng_message_not_found(tr::now));
		}));
}

[[nodiscard]] int IconSize() {
	return st::msgDateFont->height;
}

} // namespace

void SetupBookmarks(not_null<Main::Session*> session) {
	session->lifetime().make_state<Store>(session);
}

std::vector<Bookmark> ThreadBookmarks(not_null<Data::Thread*> thread) {
	const auto store = Store::Find(&thread->session());
	return (store && MessageBookmarks())
		? store->list(thread)
		: std::vector<Bookmark>();
}

rpl::producer<> BookmarksChanges() {
	return Changes().events();
}

void RemoveBookmark(not_null<Main::Session*> session, FullMsgId id) {
	if (const auto store = Store::Find(session)) {
		store->remove(id);
	}
}

std::vector<Bookmark> AllBookmarks(not_null<Main::Session*> session) {
	const auto store = Store::Find(session);
	return (store && MessageBookmarks())
		? store->all()
		: std::vector<Bookmark>();
}

bool AddBookmark(not_null<HistoryItem*> item, const QString &name) {
	const auto store = Store::Find(&item->history()->session());
	if (!store || !MessageBookmarks() || !Bookmarkable(item)) {
		return false;
	}
	store->add(item);
	if (!name.trimmed().isEmpty()) {
		store->rename(item->fullId(), name);
	}
	return true;
}

QString BookmarkTitle(
		not_null<Main::Session*> session,
		const Bookmark &bookmark) {
	if (!bookmark.name.isEmpty()) {
		return bookmark.name;
	} else if (const auto item = session->data().message(bookmark.id)) {
		if (const auto preview = PreviewOf(item); !preview.isEmpty()) {
			return preview;
		}
	}
	return bookmark.preview.isEmpty()
		? Lower(u"Message"_q)
		: bookmark.preview;
}

void JumpToBookmark(
		not_null<Window::SessionController*> controller,
		not_null<Data::Thread*> thread,
		FullMsgId id) {
	const auto session = &controller->session();
	const auto weak = base::make_weak(thread);
	const auto open = [=] {
		if (const auto strong = weak.get()) {
			controller->showThread(
				strong,
				id.msg,
				Window::SectionShow::Way::Forward);
		}
	};
	if (session->data().message(id)) {
		open();
		return;
	}
	session->api().requestMessageData(
		session->data().peer(id.peer),
		id.msg,
		crl::guard(controller, [=] {
			if (session->data().message(id)) {
				open();
			} else {
				RemoveBookmark(session, id);
				ShowTeleToast(controller, tr::lng_message_not_found(tr::now));
			}
		}));
}

void AddBookmarkActions(
		not_null<Ui::PopupMenu*> menu,
		std::shared_ptr<Main::SessionShow> show,
		HistoryItem *item) {
	if (!MessageBookmarks() || !item || !Bookmarkable(item)) {
		return;
	}
	const auto session = &item->history()->session();
	const auto store = Store::Find(session);
	if (!store) {
		return;
	}
	const auto id = item->fullId();
	if (!store->find(id)) {
		menu->addAction(Lower(u"Bookmark"_q), [=] {
			const auto store = Store::Find(session);
			if (const auto item = session->data().message(id); item && store) {
				store->add(item);
			}
		}, &st::menuIconSavedMessages);
		return;
	}
	menu->addAction(Lower(u"Rename bookmark"_q), [=] {
		show->showBox(Box(RenameBox, session, id));
	}, &st::menuIconTagRename);
	menu->addAction(Lower(u"Remove bookmark"_q), [=] {
		RemoveBookmark(session, id);
	}, &st::menuIconTagRemove);
}

void AddBookmarksAction(
		not_null<Window::SessionController*> controller,
		Data::Thread *thread,
		const Ui::Menu::MenuCallback &addAction) {
	if (!thread
		|| (!thread->asHistory() && !thread->asTopic())
		|| ThreadBookmarks(thread).empty()) {
		return;
	}
	const auto weak = base::make_weak(thread);
	addAction(Lower(u"Bookmarks"_q), [=] {
		if (const auto strong = weak.get()) {
			controller->show(Box(BookmarksBox, controller, strong));
		}
	}, &st::menuIconSavedMessages);
}

bool BookmarkIconShown(not_null<const HistoryItem*> item) {
	if (!MessageBookmarks()) {
		return false;
	}
	const auto store = Store::Find(&item->history()->session());
	return store && store->find(item->fullId());
}

int BookmarkIconWidth() {
	return IconSize() + style::ConvertScale(1);
}

int PaintBookmarkIcon(QPainter &p, int right, int top) {
	const auto size = IconSize();
	const auto ratio = ShotPixelRatio();
	const auto color = p.pen().color();
	auto &icon = CachedIcon();
	if (icon.image.isNull()
		|| icon.color != color.rgba()
		|| icon.size != size * ratio) {
		icon.color = color.rgba();
		icon.size = size * ratio;
		icon.image = st::menuIconSavedMessages.instance(
			color,
			std::max(int(style::kScaleMax), style::Scale() * ratio),
			true
		).scaled(
			icon.size,
			icon.size,
			Qt::IgnoreAspectRatio,
			Qt::SmoothTransformation);
		icon.image.setDevicePixelRatio(ratio);
	}
	right -= BookmarkIconWidth();
	p.drawImage(
		right,
		top + (st::msgDateFont->height - size) / 2,
		icon.image);
	return right;
}

void PaintBookmarkServiceIcon(
		QPainter &p,
		const Ui::ChatPaintContext &context,
		not_null<const HistoryView::Element*> view,
		QRect geometry) {
	if (!BookmarkIconShown(view->data())) {
		return;
	}
	const auto size = st::msgServicePadding.top()
		+ st::msgServiceFont->height
		+ st::msgServicePadding.bottom();
	const auto skip = st::msgServiceMargin.top();
	const auto before = geometry.x() - skip - size;
	const auto rect = QRect(
		((before >= 0)
			? before
			: std::min(
				geometry.x() + geometry.width() + skip,
				view->width() - size)),
		geometry.y(),
		size,
		size);
	{
		auto hq = PainterHighQualityEnabler(p);
		p.setPen(Qt::NoPen);
		p.setBrush(context.st->msgServiceBg());
		p.drawEllipse(rect);
	}
	const auto icon = IconSize();
	p.setPen(context.st->msgServiceFg());
	PaintBookmarkIcon(
		p,
		rect.x() + (rect.width() - icon) / 2 + BookmarkIconWidth(),
		rect.y() + (rect.height() - icon) / 2);
}

void BeforeSendAction(const Api::SendAction &action) {
	if (!ReturnPoint()) {
		return;
	}
	for (const auto corner : Corner::All()) {
		corner->beforeSend(action);
	}
}

FullMsgId ReturnOriginBeforeJump(not_null<Data::Thread*> thread) {
	if (!ReturnAfterJumps()) {
		return {};
	}
	for (const auto corner : Corner::All()) {
		if (const auto item = corner->readingItem(thread)) {
			return item->fullId();
		}
	}
	return {};
}

void AddReturnOrigin(
		Window::SectionShow &params,
		Data::Thread *thread) {
	if (!thread) {
		return;
	}
	if (const auto id = ReturnOriginBeforeJump(thread)) {
		params.origin = Window::SectionShow::OriginMessage{ id };
	}
}

void SetupCornerBookmarks(
		not_null<Ui::RpWidget*> column,
		not_null<QWidget*> scroll,
		Fn<bool(QEvent*)> scrollViewportEvent,
		not_null<const Ui::ChatStyle*> st,
		not_null<HistoryView::CornerButtonsDelegate*> delegate,
		Fn<void()> updatePositions) {
	column->lifetime().make_state<Corner>(
		column,
		scroll,
		std::move(scrollViewportEvent),
		st,
		delegate,
		std::move(updatePositions));
}

void UpdateCornerBookmarks(not_null<Ui::RpWidget*> column) {
	if (const auto corner = Corner::Find(column)) {
		corner->update();
	}
}

QRegion PlaceCornerBookmarks(
		not_null<Ui::RpWidget*> column,
		QRect below,
		float64 belowShown) {
	const auto corner = Corner::Find(column);
	return corner ? corner->place(below, belowShown) : QRegion();
}

} // namespace Tele
