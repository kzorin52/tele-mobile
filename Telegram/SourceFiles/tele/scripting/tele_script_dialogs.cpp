#include "tele/scripting/tele_script_dialogs.h"

#include "base/call_delayed.h"
#include "base/flat_map.h"
#include "base/flat_set.h"
#include "base/timer.h"
#include "base/weak_ptr.h"
#include "data/data_peer.h"
#include "data/data_session.h"
#include "history/history.h"
#include "history/history_item.h"
#include "main/main_session.h"
#include "tele/scripting/tele_script_instance.h"
#include "tele/scripting/tele_script_native.h"
#include "tele/scripting/tele_script_tl.h"
#include "tele/tele_lowercase.h"
#include "ui/painter.h"
#include "ui/text/text.h"
#include "ui/ui_utility.h"
#include "ui/userpic_view.h"
#include "ui/widgets/buttons.h"
#include "ui/wrap/slide_wrap.h"
#include "ui/wrap/vertical_layout.h"
#include "window/window_session_controller.h"
#include "styles/style_basic.h"
#include "styles/style_chat_helpers.h"
#include "styles/style_dialogs.h"
#include "styles/style_widgets.h"

namespace Tele::Scripting {
namespace {

constexpr auto kAnswerTimeout = crl::time(2000);
constexpr auto kDebounce = crl::time(300);
constexpr auto kMaxResults = 20;
constexpr auto kMaxButtons = 3;
constexpr auto kMaxTitle = 64;
constexpr auto kChannelShift = std::int64_t(1000000000000);

enum class Kind : uchar {
	Provider,
	Interceptor,
	Banner,
};

struct Entry {
	Kind kind = Kind::Provider;
	Instance *owner = nullptr;
	base::weak_ptr<Instance> instance;
	Main::Session *session = nullptr;
	int function = 0;
	QString text;
	QString icon;
	std::vector<QString> buttons;
	bool closable = true;
};

struct Waiting {
	Instance *owner = nullptr;
	Fn<void(JSContext*, JSValueConst, int)> answer;
	Fn<void(int)> fallback;
};

struct Result {
	QString title;
	QString subtitle;
	PeerData *peer = nullptr;
	MsgId messageId = 0;
	int index = 0;
	bool click = false;
};

struct Block {
	int provider = 0;
	int callId = 0;
	QString title;
	std::vector<Result> results;
};

class Host;

struct Registry {
	base::flat_map<int, Entry> entries;
	base::flat_map<int, Waiting> waiting;
	base::flat_map<not_null<QWidget*>, Host*> hosts;
	base::flat_set<Instance*> tracked;
	rpl::event_stream<> bannersChanged;
	int nextEntry = 0;
	int nextCall = 0;
};

[[nodiscard]] Registry &State() {
	static auto result = Registry();
	return result;
}

[[nodiscard]] std::int64_t MarkedId(PeerId id) {
	return peerIsUser(id)
		? std::int64_t(peerToUser(id).bare)
		: peerIsChat(id)
		? -std::int64_t(peerToChat(id).bare)
		: (-kChannelShift - std::int64_t(peerToChannel(id).bare));
}

[[nodiscard]] std::optional<std::uint64_t> BigField(
		JSContext *ctx,
		JSValueConst object,
		const char *name) {
	auto value = JS_GetPropertyStr(ctx, object, name);
	auto result = std::optional<std::uint64_t>();
	if (JS_IsBigInt(value)) {
		auto number = std::int64_t();
		JS_ToBigInt64(ctx, &number, value);
		result = std::uint64_t(number);
	}
	JS_FreeValue(ctx, value);
	return result;
}

[[nodiscard]] PeerData *PeerFromInput(
		JSContext *ctx,
		JSValueConst value,
		not_null<Main::Session*> session) {
	if (!JS_IsObject(value)) {
		return nullptr;
	}
	auto name = JS_GetPropertyStr(ctx, value, "_");
	const auto type = ToStd(ctx, name);
	JS_FreeValue(ctx, name);
	auto id = PeerId();
	if (type == "inputPeerSelf") {
		id = session->userPeerId();
	} else if (const auto user = BigField(ctx, value, "userId")) {
		id = peerFromUser(UserId(*user));
	} else if (const auto chat = BigField(ctx, value, "chatId")) {
		id = peerFromChat(ChatId(*chat));
	} else if (const auto channel = BigField(ctx, value, "channelId")) {
		id = peerFromChannel(ChannelId(*channel));
	}
	return id ? session->data().peerLoaded(id) : nullptr;
}

[[nodiscard]] JSValue Payload(JSContext *ctx, const char *kind) {
	auto result = JS_NewObject(ctx);
	JS_SetPropertyStr(ctx, result, "kind", JS_NewString(ctx, kind));
	return result;
}

[[nodiscard]] JSValue CallPayload(
		JSContext *ctx,
		const char *kind,
		int callId) {
	auto result = Payload(ctx, kind);
	JS_SetPropertyStr(ctx, result, "callId", JS_NewInt32(ctx, callId));
	return result;
}

[[nodiscard]] std::optional<Waiting> Take(int callId) {
	auto &waiting = State().waiting;
	const auto i = waiting.find(callId);
	if (i == end(waiting)) {
		return std::nullopt;
	}
	auto result = std::move(i->second);
	waiting.erase(i);
	return result;
}

int Ask(
		const Entry &entry,
		Fn<JSValue(JSContext*, int)> payload,
		Fn<void(JSContext*, JSValueConst, int)> answer,
		Fn<void(int)> fallback,
		const QString &where) {
	auto &data = State();
	const auto callId = ++data.nextCall;
	const auto instance = entry.instance;
	const auto function = entry.function;
	data.waiting.emplace(callId, Waiting{
		.owner = entry.owner,
		.answer = std::move(answer),
		.fallback = std::move(fallback),
	});
	base::call_delayed(kAnswerTimeout, [=] {
		if (const auto waiting = Take(callId)) {
			waiting->fallback(callId);
		}
	});
	CallKept(instance, function, [=](JSContext *ctx) {
		return payload(ctx, callId);
	}, where);
	return callId;
}

void SendCancel(int provider, int callId) {
	crl::on_main([=] {
		const auto &entries = State().entries;
		const auto i = entries.find(provider);
		if (i == end(entries)) {
			return;
		}
		CallKept(i->second.instance, i->second.function, [=](JSContext *ctx) {
			return CallPayload(ctx, "cancel", callId);
		}, u"search provider"_q);
	});
}

[[nodiscard]] std::vector<Result> ParseResults(
		JSContext *ctx,
		JSValueConst value,
		not_null<Main::Session*> session) {
	auto result = std::vector<Result>();
	auto length = std::int64_t();
	if (!JS_IsArray(value)) {
		return result;
	} else if (JS_GetLength(ctx, value, &length) < 0) {
		JS_FreeValue(ctx, JS_GetException(ctx));
		return result;
	}
	const auto count = int(std::min(length, std::int64_t(kMaxResults)));
	for (auto i = 0; i != count; ++i) {
		auto item = JS_GetPropertyUint32(ctx, value, std::uint32_t(i));
		if (JS_IsObject(item)) {
			auto title = StringProperty(ctx, item, "title");
			if (!title.trimmed().isEmpty()) {
				auto peer = JS_GetPropertyStr(ctx, item, "peer");
				const auto messageId = NumberProperty(ctx, item, "messageId");
				result.push_back({
					.title = std::move(title),
					.subtitle = StringProperty(ctx, item, "subtitle"),
					.peer = PeerFromInput(ctx, peer, session),
					.messageId = (messageId && *messageId > 0)
						? MsgId(std::int64_t(*messageId))
						: MsgId(),
					.index = i,
					.click = BoolProperty(ctx, item, "click"),
				});
				JS_FreeValue(ctx, peer);
			}
		}
		JS_FreeValue(ctx, item);
	}
	return result;
}

[[nodiscard]] std::vector<FullMsgId> PickIds(
		JSContext *ctx,
		JSValueConst value,
		const std::vector<FullMsgId> &ids) {
	auto length = std::int64_t();
	if (!JS_IsArray(value)) {
		return ids;
	} else if (JS_GetLength(ctx, value, &length) < 0) {
		JS_FreeValue(ctx, JS_GetException(ctx));
		return ids;
	}
	auto result = std::vector<FullMsgId>();
	auto used = base::flat_set<int>();
	for (auto i = std::int64_t(); i != length; ++i) {
		auto item = JS_GetPropertyUint32(ctx, value, std::uint32_t(i));
		auto index = 0;
		if (JS_IsNumber(item)
			&& !JS_ToInt32(ctx, &index, item)
			&& index >= 0
			&& index < int(ids.size())
			&& !used.contains(index)) {
			used.emplace(index);
			result.push_back(ids[index]);
		}
		JS_FreeValue(ctx, item);
	}
	return result;
}

class ResultRow final : public Ui::RippleButton {
public:
	ResultRow(QWidget *parent, Result result);

protected:
	void paintEvent(QPaintEvent *e) override;
	int resizeGetHeight(int newWidth) override;

private:
	const Result _result;
	Ui::PeerUserpicView _userpic;

};

ResultRow::ResultRow(QWidget *parent, Result result)
: RippleButton(parent, st::dialogsRipple)
, _result(std::move(result)) {
	if (const auto peer = _result.peer) {
		peer->session().downloaderTaskFinished(
		) | rpl::on_next([=] {
			update();
		}, lifetime());
	}
	setAccessibleName(_result.title);
}

int ResultRow::resizeGetHeight(int newWidth) {
	return st::defaultDialogRow.height;
}

void ResultRow::paintEvent(QPaintEvent *e) {
	auto p = QPainter(this);
	const auto &st = st::defaultDialogRow;
	const auto over = isOver() || isDown();
	p.fillRect(e->rect(), over ? st::dialogsBgOver : st::dialogsBg);
	paintRipple(p, 0, 0);
	auto left = st.padding.left();
	if (const auto peer = _result.peer) {
		peer->paintUserpicLeft(
			p,
			_userpic,
			st.padding.left(),
			st.padding.top(),
			width(),
			st.photoSize);
		left = st.nameLeft;
	}
	const auto available = std::max(width() - left - st.padding.right(), 0);
	const auto subtitle = !_result.subtitle.isEmpty();
	const auto nameTop = subtitle
		? st.nameTop
		: (height() - st::semiboldFont->height) / 2;
	p.setFont(st::semiboldFont);
	p.setPen(over ? st::dialogsNameFgOver : st::dialogsNameFg);
	Ui::DrawTextLeft(
		p,
		left,
		nameTop,
		width(),
		st::semiboldFont->elided(_result.title, available));
	if (subtitle) {
		p.setFont(st::dialogsTextFont);
		p.setPen(over ? st::dialogsTextFgOver : st::dialogsTextFg);
		Ui::DrawTextLeft(
			p,
			left,
			st.textTop,
			width(),
			st::dialogsTextFont->elided(_result.subtitle, available));
	}
}

class BannerBar final : public Ui::RpWidget {
public:
	BannerBar(
		QWidget *parent,
		const Entry &entry,
		Fn<void(int)> pressed,
		Fn<void()> closed);

protected:
	void paintEvent(QPaintEvent *e) override;
	int resizeGetHeight(int newWidth) override;

private:
	Ui::Text::String _text;
	std::vector<not_null<Ui::RoundButton*>> _buttons;
	Ui::IconButton *_close = nullptr;

};

BannerBar::BannerBar(
		QWidget *parent,
		const Entry &entry,
		Fn<void(int)> pressed,
		Fn<void()> closed)
: RpWidget(parent) {
	_text.setText(
		st::defaultTextStyle,
		entry.icon.isEmpty()
			? entry.text
			: (entry.icon + u"  "_q + entry.text));
	for (auto i = 0; i != int(entry.buttons.size()); ++i) {
		const auto button = Ui::CreateChild<Ui::RoundButton>(
			this,
			rpl::single(entry.buttons[i]),
			st::defaultLightButton);
		button->setTextTransform(Ui::RoundButtonTextTransform::NoTransform);
		button->setClickedCallback([=] {
			pressed(i);
		});
		_buttons.push_back(button);
	}
	if (entry.closable) {
		_close = Ui::CreateChild<Ui::IconButton>(
			this,
			st::historyReplyCancel);
		_close->setAccessibleName(Lower(u"Close"_q));
		_close->setClickedCallback(closed);
	}
	setAccessibleName(entry.text);
}

int BannerBar::resizeGetHeight(int newWidth) {
	const auto skip = style::ConvertScale(12);
	const auto gap = style::ConvertScale(8);
	const auto right = _close ? _close->width() : skip;
	const auto textWidth = std::max(newWidth - skip - right, 1);
	if (_close) {
		_close->moveToRight(0, 0, newWidth);
	}
	auto bottom = std::max(
		skip + _text.countHeight(textWidth) + skip,
		_close ? _close->height() : 0);
	auto left = skip;
	auto top = bottom;
	auto row = 0;
	for (const auto &button : _buttons) {
		if (left > skip && left + button->width() > newWidth - skip) {
			left = skip;
			top += row + gap;
			row = 0;
		}
		button->moveToLeft(left, top, newWidth);
		left += button->width() + gap;
		row = std::max(row, button->height());
	}
	if (row) {
		bottom = top + row + skip;
	}
	return bottom;
}

void BannerBar::paintEvent(QPaintEvent *e) {
	auto p = QPainter(this);
	const auto skip = style::ConvertScale(12);
	const auto right = _close ? _close->width() : skip;
	p.fillRect(e->rect(), st::dialogsBg);
	p.fillRect(
		0,
		height() - st::lineWidth,
		width(),
		st::lineWidth,
		st::shadowFg);
	p.setPen(st::windowFg);
	_text.draw(p, {
		.position = QPoint(skip, skip),
		.outerWidth = width(),
		.availableWidth = std::max(width() - skip - right, 1),
	});
}

void PressBanner(int id, int index) {
	const auto &entries = State().entries;
	const auto i = entries.find(id);
	if (i == end(entries)) {
		return;
	}
	CallKept(i->second.instance, i->second.function, [=](JSContext *ctx) {
		auto result = Payload(ctx, "button");
		JS_SetPropertyStr(ctx, result, "index", JS_NewInt32(ctx, index));
		return result;
	}, u"tg.ui.banner"_q);
}

void CloseBanner(int id) {
	auto &data = State();
	const auto i = data.entries.find(id);
	if (i == end(data.entries)) {
		return;
	}
	const auto instance = i->second.instance;
	const auto function = i->second.function;
	data.entries.erase(i);
	data.bannersChanged.fire({});
	CallKept(instance, function, [=](JSContext *ctx) {
		return Payload(ctx, "close");
	}, u"tg.ui.banner"_q);
	ForgetKept(instance, function);
}

[[nodiscard]] Host *LookupHost(not_null<QWidget*> widget) {
	const auto &hosts = State().hosts;
	const auto i = hosts.find(widget);
	return (i != end(hosts)) ? i->second : nullptr;
}

[[nodiscard]] int IndexOf(
		not_null<Ui::VerticalLayout*> list,
		not_null<Ui::RpWidget*> widget) {
	for (auto i = 0, count = list->count(); i != count; ++i) {
		if (list->widgetAt(i) == widget) {
			return i;
		}
	}
	return list->count();
}

void AddHeader(not_null<Ui::VerticalLayout*> layout, const QString &title) {
	auto owned = object_ptr<Ui::RpWidget>(layout.get());
	owned->resize(0, st::searchedBarHeight);
	const auto header = layout->add(std::move(owned));
	header->paintOn([=](QPainter &p) {
		const auto &position = st::searchedBarPosition;
		const auto &font = st::searchedBarFont;
		const auto available = std::max(header->width() - 2 * position.x(), 0);
		p.fillRect(header->rect(), st::searchedBarBg);
		p.setFont(font);
		p.setPen(st::searchedBarFg);
		p.drawText(
			position.x(),
			position.y() + font->ascent,
			font->elided(title, available));
	});
}

class Host final : public base::has_weak_ptr {
public:
	explicit Host(DialogsDescriptor &&descriptor);
	~Host();

	[[nodiscard]] not_null<Main::Session*> session() const;
	void searchChanged(const QString &query, PeerData *inChat);
	void providersChanged();
	void providerRemoved(int provider);

private:
	void runSearch();
	void cancelPending();
	void applyResults(
		int provider,
		int generation,
		int callId,
		std::vector<Result> results);
	void clicked(int provider, int callId, const Result &result);
	void rebuildResults();
	void refreshBanners();
	void updateBannersShown();

	const not_null<QWidget*> _widget;
	const not_null<Window::SessionController*> _controller;
	const not_null<Ui::VerticalLayout*> _list;
	Ui::VerticalLayout *_results = nullptr;
	Ui::SlideWrap<Ui::VerticalLayout> *_banners = nullptr;
	QString _query;
	PeerData *_inChat = nullptr;
	int _generation = 0;
	base::Timer _debounce;
	std::vector<std::pair<int, int>> _pending;
	std::vector<Block> _blocks;
	rpl::lifetime _lifetime;

};

Host::Host(DialogsDescriptor &&descriptor)
: _widget(descriptor.widget)
, _controller(descriptor.controller)
, _list(descriptor.list)
, _debounce([=] { runSearch(); }) {
	State().hosts.emplace(_widget, this);
	_results = _list->insert(
		IndexOf(_list, descriptor.inner),
		object_ptr<Ui::VerticalLayout>(_list.get()));
	if (descriptor.banners) {
		_banners = _list->insert(
			IndexOf(_list, _results),
			object_ptr<Ui::SlideWrap<Ui::VerticalLayout>>(
				_list.get(),
				object_ptr<Ui::VerticalLayout>(_list.get())));
		_banners->toggle(false, anim::type::instant);
		State().bannersChanged.events(
		) | rpl::on_next([=] {
			refreshBanners();
		}, _lifetime);
		refreshBanners();
	}
}

Host::~Host() {
	State().hosts.remove(_widget);
}

not_null<Main::Session*> Host::session() const {
	return &_controller->session();
}

void Host::searchChanged(const QString &query, PeerData *inChat) {
	const auto trimmed = query.trimmed();
	if (trimmed == _query && inChat == _inChat) {
		return;
	}
	_query = trimmed;
	_inChat = inChat;
	++_generation;
	cancelPending();
	updateBannersShown();
	if (_query.isEmpty()) {
		_debounce.cancel();
		_blocks.clear();
		rebuildResults();
		return;
	}
	providersChanged();
}

void Host::providersChanged() {
	if (_query.isEmpty()) {
		return;
	}
	const auto session = this->session();
	for (const auto &[id, entry] : State().entries) {
		if (entry.kind == Kind::Provider && entry.session == session) {
			_debounce.callOnce(kDebounce);
			return;
		}
	}
	_debounce.cancel();
	if (!_blocks.empty()) {
		_blocks.clear();
		rebuildResults();
	}
}

void Host::providerRemoved(int provider) {
	const auto i = ranges::find(_blocks, provider, &Block::provider);
	if (i != end(_blocks)) {
		_blocks.erase(i);
		rebuildResults();
	}
}

void Host::runSearch() {
	cancelPending();
	const auto session = this->session();
	auto providers = std::vector<std::pair<int, Entry>>();
	for (const auto &[id, entry] : State().entries) {
		if (entry.kind == Kind::Provider && entry.session == session) {
			providers.emplace_back(id, entry);
		}
	}
	const auto weak = base::make_weak(this);
	const auto generation = _generation;
	const auto query = _query;
	const auto chatId = _inChat
		? std::make_optional(MarkedId(_inChat->id))
		: std::nullopt;
	const auto sessionWeak = base::make_weak(session);
	for (const auto &[provider, entry] : providers) {
		const auto id = provider;
		const auto asked = Ask(entry, [=](JSContext *ctx, int callId) {
			auto result = CallPayload(ctx, "search", callId);
			JS_SetPropertyStr(ctx, result, "query", NewString(ctx, query));
			if (chatId) {
				JS_SetPropertyStr(
					ctx,
					result,
					"chatId",
					JS_NewBigInt64(ctx, *chatId));
			}
			return result;
		}, [=](JSContext *ctx, JSValueConst value, int callId) {
			const auto strong = sessionWeak.get();
			const auto results = strong
				? ParseResults(ctx, value, strong)
				: std::vector<Result>();
			crl::on_main(weak, [=] {
				if (const auto host = weak.get()) {
					host->applyResults(id, generation, callId, results);
				}
			});
		}, [=](int callId) {
			SendCancel(id, callId);
			if (const auto host = weak.get()) {
				host->applyResults(id, generation, callId, {});
			}
		}, u"search provider"_q);
		if (State().waiting.contains(asked)) {
			_pending.emplace_back(asked, id);
		}
	}
}

void Host::cancelPending() {
	for (const auto &[callId, provider] : base::take(_pending)) {
		if (Take(callId)) {
			SendCancel(provider, callId);
		}
	}
}

void Host::applyResults(
		int provider,
		int generation,
		int callId,
		std::vector<Result> results) {
	if (generation != _generation) {
		return;
	}
	const auto &entries = State().entries;
	const auto entry = entries.find(provider);
	const auto i = ranges::find(_blocks, provider, &Block::provider);
	if (entry == end(entries) || results.empty()) {
		if (i == end(_blocks)) {
			return;
		}
		_blocks.erase(i);
	} else {
		auto block = Block{
			.provider = provider,
			.callId = callId,
			.title = entry->second.text,
			.results = std::move(results),
		};
		if (i != end(_blocks)) {
			*i = std::move(block);
		} else {
			const auto before = ranges::find_if(_blocks, [&](const Block &b) {
				return b.provider > provider;
			});
			_blocks.insert(before, std::move(block));
		}
	}
	rebuildResults();
}

void Host::clicked(int provider, int callId, const Result &result) {
	if (const auto peer = result.peer) {
		_controller->showPeerHistory(
			peer,
			Window::SectionShow::Way::ClearStack,
			result.messageId ? result.messageId : ShowAtUnreadMsgId);
	}
	if (!result.click) {
		return;
	}
	const auto &entries = State().entries;
	const auto i = entries.find(provider);
	if (i == end(entries)) {
		return;
	}
	const auto index = result.index;
	CallKept(i->second.instance, i->second.function, [=](JSContext *ctx) {
		auto payload = CallPayload(ctx, "click", callId);
		JS_SetPropertyStr(ctx, payload, "index", JS_NewInt32(ctx, index));
		return payload;
	}, u"search provider"_q);
}

void Host::rebuildResults() {
	_results->clear();
	if (_query.isEmpty()) {
		return;
	}
	const auto weak = base::make_weak(this);
	for (const auto &block : _blocks) {
		AddHeader(_results, block.title);
		const auto provider = block.provider;
		const auto callId = block.callId;
		for (const auto &result : block.results) {
			const auto row = _results->add(
				object_ptr<ResultRow>(_results, result));
			row->setClickedCallback([=] {
				crl::on_main(weak, [=] {
					if (const auto host = weak.get()) {
						host->clicked(provider, callId, result);
					}
				});
			});
		}
	}
}

void Host::refreshBanners() {
	const auto layout = _banners->entity();
	layout->clear();
	const auto session = this->session();
	for (const auto &[id, entry] : State().entries) {
		if (entry.kind != Kind::Banner || entry.session != session) {
			continue;
		}
		const auto banner = id;
		layout->add(object_ptr<BannerBar>(layout, entry, [=](int index) {
			crl::on_main([=] { PressBanner(banner, index); });
		}, [=] {
			crl::on_main([=] { CloseBanner(banner); });
		}));
	}
	updateBannersShown();
}

void Host::updateBannersShown() {
	if (_banners) {
		_banners->toggle(
			_query.isEmpty()
				&& !_inChat
				&& (_banners->entity()->count() > 0),
			anim::type::instant);
	}
}

void ProvidersChanged(Main::Session *session) {
	auto hosts = std::vector<base::weak_ptr<Host>>();
	for (const auto &[widget, host] : State().hosts) {
		if (host->session() == session) {
			hosts.push_back(base::make_weak(host));
		}
	}
	for (const auto &weak : hosts) {
		if (const auto host = weak.get()) {
			host->providersChanged();
		}
	}
}

void ProviderRemoved(int provider) {
	auto hosts = std::vector<base::weak_ptr<Host>>();
	for (const auto &[widget, host] : State().hosts) {
		hosts.push_back(base::make_weak(host));
	}
	for (const auto &weak : hosts) {
		if (const auto host = weak.get()) {
			host->providerRemoved(provider);
		}
	}
}

void RemoveOwner(Instance *owner) {
	auto &data = State();
	data.tracked.remove(owner);
	auto banners = false;
	auto providers = std::vector<int>();
	for (auto i = begin(data.entries); i != end(data.entries);) {
		if (i->second.owner != owner) {
			++i;
			continue;
		}
		if (i->second.kind == Kind::Banner) {
			banners = true;
		} else if (i->second.kind == Kind::Provider) {
			providers.push_back(i->first);
		}
		i = data.entries.erase(i);
	}
	auto fallbacks = std::vector<std::pair<int, Fn<void(int)>>>();
	for (auto i = begin(data.waiting); i != end(data.waiting);) {
		if (i->second.owner == owner) {
			fallbacks.emplace_back(i->first, std::move(i->second.fallback));
			i = data.waiting.erase(i);
		} else {
			++i;
		}
	}
	for (auto &[callId, fallback] : fallbacks) {
		crl::on_main([callId, fallback = std::move(fallback)] {
			fallback(callId);
		});
	}
	if (banners) {
		data.bannersChanged.fire({});
	}
	for (const auto provider : providers) {
		ProviderRemoved(provider);
	}
}

void Track(not_null<Instance*> instance) {
	auto &data = State();
	const auto raw = instance.get();
	if (data.tracked.contains(raw)) {
		return;
	}
	data.tracked.emplace(raw);
	ScriptLifetime(instance).add([=] {
		RemoveOwner(raw);
	});
}

[[nodiscard]] int Add(
		not_null<Instance*> instance,
		Entry entry,
		JSValueConst function) {
	entry.owner = instance.get();
	entry.instance = base::make_weak(instance.get());
	entry.session = ScriptSession(instance);
	entry.function = KeepFunction(instance, function);
	Track(instance);
	auto &data = State();
	const auto id = ++data.nextEntry;
	const auto kind = entry.kind;
	const auto session = entry.session;
	data.entries.emplace(id, std::move(entry));
	if (kind == Kind::Banner) {
		data.bannersChanged.fire({});
	} else if (kind == Kind::Provider) {
		ProvidersChanged(session);
	}
	return id;
}

void Remove(not_null<Instance*> instance, int id) {
	auto &data = State();
	const auto i = data.entries.find(id);
	if (i == end(data.entries) || i->second.owner != instance.get()) {
		return;
	}
	const auto kind = i->second.kind;
	const auto weak = i->second.instance;
	const auto function = i->second.function;
	data.entries.erase(i);
	ForgetKept(weak, function);
	if (kind == Kind::Banner) {
		data.bannersChanged.fire({});
	} else if (kind == Kind::Provider) {
		ProviderRemoved(id);
	}
}

[[nodiscard]] JSValue Answer(JSContext *ctx, int argc, JSValueConst *argv) {
	const auto instance = Instance::From(ctx);
	auto callId = 0;
	if (!instance || argc < 1 || JS_ToInt32(ctx, &callId, argv[0]) < 0) {
		return JS_UNDEFINED;
	}
	const auto &waiting = State().waiting;
	const auto i = waiting.find(callId);
	if (i == end(waiting) || i->second.owner != instance) {
		return JS_UNDEFINED;
	}
	if (const auto taken = Take(callId)) {
		taken->answer(ctx, (argc > 1) ? argv[1] : JS_UNDEFINED, callId);
	}
	return JS_UNDEFINED;
}

[[nodiscard]] JSValue RegisterProvider(
		JSContext *ctx,
		int argc,
		JSValueConst *argv) {
	const auto instance = Instance::From(ctx);
	if (!instance) {
		return JS_ThrowInternalError(ctx, "the script was stopped");
	} else if (argc < 2
		|| !JS_IsString(argv[0])
		|| !JS_IsFunction(ctx, argv[1])) {
		return JS_ThrowTypeError(
			ctx,
			"tg.ui.registerSearchProvider({ title, search })");
	}
	const auto title = FromStd(ToStd(ctx, argv[0])).trimmed();
	if (title.isEmpty()) {
		return JS_ThrowTypeError(
			ctx,
			"tg.ui.registerSearchProvider: title must be a non-empty string");
	}
	return JS_NewInt32(ctx, Add(instance, Entry{
		.kind = Kind::Provider,
		.text = title.left(kMaxTitle),
	}, argv[1]));
}

[[nodiscard]] JSValue InterceptSearch(
		JSContext *ctx,
		int argc,
		JSValueConst *argv) {
	const auto instance = Permitted(
		ctx,
		Capability::AccountRead,
		"messages",
		"tg.interceptSearch");
	if (!instance) {
		return JS_EXCEPTION;
	} else if (argc < 1 || !JS_IsFunction(ctx, argv[0])) {
		return JS_ThrowTypeError(ctx, "tg.interceptSearch(function)");
	}
	return JS_NewInt32(ctx, Add(instance, Entry{
		.kind = Kind::Interceptor,
	}, argv[0]));
}

[[nodiscard]] JSValue Banner(JSContext *ctx, int argc, JSValueConst *argv) {
	const auto instance = Instance::From(ctx);
	if (!instance) {
		return JS_ThrowInternalError(ctx, "the script was stopped");
	} else if (argc < 2
		|| !JS_IsObject(argv[0])
		|| !JS_IsFunction(ctx, argv[1])) {
		return JS_ThrowTypeError(ctx, "tg.ui.banner(options)");
	}
	auto entry = Entry{
		.kind = Kind::Banner,
		.text = StringProperty(ctx, argv[0], "text"),
		.icon = StringProperty(ctx, argv[0], "icon"),
		.closable = BoolProperty(ctx, argv[0], "closable"),
	};
	if (entry.text.trimmed().isEmpty()) {
		return JS_ThrowTypeError(
			ctx,
			"tg.ui.banner: text must be a non-empty string");
	}
	auto buttons = JS_GetPropertyStr(ctx, argv[0], "buttons");
	auto length = std::int64_t();
	if (JS_IsArray(buttons) && !JS_GetLength(ctx, buttons, &length)) {
		const auto count = int(std::min(length, std::int64_t(kMaxButtons)));
		for (auto i = 0; i != count; ++i) {
			auto button = JS_GetPropertyUint32(ctx, buttons, std::uint32_t(i));
			if (JS_IsString(button)) {
				entry.buttons.push_back(FromStd(ToStd(ctx, button)));
			}
			JS_FreeValue(ctx, button);
		}
	}
	JS_FreeValue(ctx, buttons);
	return JS_NewInt32(ctx, Add(instance, std::move(entry), argv[1]));
}

JSValue NativeDialogs(
		JSContext *ctx,
		JSValueConst thisValue,
		int argc,
		JSValueConst *argv,
		int magic) {
	switch (magic) {
	case 0: return RegisterProvider(ctx, argc, argv);
	case 1: return InterceptSearch(ctx, argc, argv);
	case 2: return Banner(ctx, argc, argv);
	case 3: {
		const auto instance = Instance::From(ctx);
		auto id = 0;
		if (instance
			&& argc > 0
			&& JS_IsNumber(argv[0])
			&& !JS_ToInt32(ctx, &id, argv[0])) {
			Remove(instance, id);
		}
		return JS_UNDEFINED;
	}
	case 4: return Answer(ctx, argc, argv);
	}
	return JS_UNDEFINED;
}

struct Chain {
	base::weak_ptr<Main::Session> session;
	QString query;
	std::optional<std::int64_t> chatId;
	std::vector<FullMsgId> ids;
	FullMsgId inject;
	std::vector<int> interceptors;
	int index = 0;
	Fn<void(std::vector<not_null<HistoryItem*>>, HistoryItem*)> done;
};

[[nodiscard]] QString SearchedText(
		JSContext *ctx,
		not_null<HistoryItem*> item) {
	const auto &text = item->originalText().text;
	const auto instance = Instance::From(ctx);
	const auto service = PeerData::kServiceNotificationsId;
	const auto fromService = (item->history()->peer->id == service)
		|| (item->from()->id == service);
	if (!fromService
		|| (instance
			&& instance->permissions().any(
				Capability::DisableApiFiltering))) {
		return text;
	}
	return QString::fromStdString(MaskLoginCodes(text.toStdString()));
}

[[nodiscard]] JSValue SearchedMessage(
		JSContext *ctx,
		not_null<HistoryItem*> item) {
	auto result = JS_NewObject(ctx);
	JS_SetPropertyStr(
		ctx,
		result,
		"chatId",
		JS_NewBigInt64(ctx, MarkedId(item->history()->peer->id)));
	JS_SetPropertyStr(ctx, result, "id", JS_NewInt64(ctx, item->id.bare));
	JS_SetPropertyStr(
		ctx,
		result,
		"text",
		NewString(ctx, SearchedText(ctx, item)));
	JS_SetPropertyStr(
		ctx,
		result,
		"date",
		JS_NewDate(ctx, double(item->date()) * 1000.));
	JS_SetPropertyStr(
		ctx,
		result,
		"fromId",
		JS_NewBigInt64(ctx, MarkedId(item->from()->id)));
	return result;
}

void Step(std::shared_ptr<Chain> chain) {
	const auto session = chain->session.get();
	if (!session) {
		return;
	}
	const auto &entries = State().entries;
	while (chain->index < int(chain->interceptors.size())) {
		const auto i = entries.find(chain->interceptors[chain->index++]);
		if (i == end(entries) || !i->second.instance.get()) {
			continue;
		}
		const auto ids = chain->ids;
		if (ids.empty()) {
			break;
		}
		Ask(i->second, [=](JSContext *ctx, int callId) {
			auto result = CallPayload(ctx, "search", callId);
			JS_SetPropertyStr(
				ctx,
				result,
				"query",
				NewString(ctx, chain->query));
			if (chain->chatId) {
				JS_SetPropertyStr(
					ctx,
					result,
					"chatId",
					JS_NewBigInt64(ctx, *chain->chatId));
			}
			auto list = JS_NewArray(ctx);
			if (const auto strong = chain->session.get()) {
				auto index = std::uint32_t();
				for (const auto &id : ids) {
					if (const auto item = strong->data().message(id)) {
						JS_SetPropertyUint32(
							ctx,
							list,
							index++,
							SearchedMessage(ctx, item));
					}
				}
			}
			JS_SetPropertyStr(ctx, result, "results", list);
			return result;
		}, [=](JSContext *ctx, JSValueConst value, int) {
			chain->ids = PickIds(ctx, value, ids);
			crl::on_main([=] { Step(chain); });
		}, [=](int) {
			Step(chain);
		}, u"tg.interceptSearch"_q);
		return;
	}
	auto items = std::vector<not_null<HistoryItem*>>();
	items.reserve(chain->ids.size());
	for (const auto &id : chain->ids) {
		if (const auto item = session->data().message(id)) {
			items.push_back(item);
		}
	}
	const auto inject = chain->inject
		? session->data().message(chain->inject)
		: nullptr;
	chain->done(std::move(items), inject);
}

} // namespace

void AddDialogsNatives(JSContext *ctx, JSValueConst natives) {
	AddNatives(ctx, natives, {
		{ "dialogsRegisterProvider", NativeDialogs, 2, 0 },
		{ "dialogsInterceptSearch", NativeDialogs, 1, 1 },
		{ "dialogsBanner", NativeDialogs, 2, 2 },
		{ "dialogsRemove", NativeDialogs, 1, 3 },
		{ "dialogsAnswer", NativeDialogs, 2, 4 },
	});
}

void SetupDialogs(DialogsDescriptor &&descriptor) {
	const auto widget = descriptor.widget;
	widget->lifetime().make_state<Host>(std::move(descriptor));
}

void DialogsSearchChanged(
		not_null<QWidget*> widget,
		const QString &query,
		PeerData *inChat) {
	if (const auto host = LookupHost(widget)) {
		host->searchChanged(query, inChat);
	}
}

void InterceptDialogsSearch(
		not_null<Main::Session*> session,
		const QString &query,
		PeerData *inChat,
		std::vector<not_null<HistoryItem*>> items,
		HistoryItem *inject,
		Fn<void(std::vector<not_null<HistoryItem*>>, HistoryItem*)> done) {
	auto interceptors = std::vector<int>();
	for (const auto &[id, entry] : State().entries) {
		if (entry.kind == Kind::Interceptor && entry.session == session) {
			interceptors.push_back(id);
		}
	}
	if (interceptors.empty() || items.empty()) {
		done(std::move(items), inject);
		return;
	}
	auto ids = std::vector<FullMsgId>();
	ids.reserve(items.size());
	for (const auto &item : items) {
		ids.push_back(item->fullId());
	}
	auto chain = std::make_shared<Chain>(Chain{
		.session = base::make_weak(session),
		.query = query,
		.chatId = inChat
			? std::make_optional(MarkedId(inChat->id))
			: std::nullopt,
		.ids = std::move(ids),
		.inject = inject ? inject->fullId() : FullMsgId(),
		.interceptors = std::move(interceptors),
		.done = std::move(done),
	});
	crl::on_main([=] { Step(chain); });
}

std::string_view DialogsTypings() {
	return R"TS(
declare module 'tele' {
  export interface SearchProviderResult {
    title: string
    subtitle?: string
    peer?: InputPeerLike
    messageId?: number
    onClick?(): unknown
  }

  export interface SearchProviderContext {
    readonly chatId?: bigint
    readonly signal: AbortSignal
  }

  export interface SearchProvider {
    title: string
    search(
      query: string,
      context: SearchProviderContext,
    ):
      | readonly SearchProviderResult[]
      | null
      | void
      | Promise<readonly SearchProviderResult[] | null | void>
  }

  export interface SearchedMessage {
    readonly chatId: bigint
    readonly id: number
    readonly text: string
    readonly date: Date
    readonly fromId: bigint
  }

  export interface SearchInterception {
    readonly query: string
    readonly chatId?: bigint
    readonly results: SearchedMessage[]
  }

  export type SearchInterceptor = (
    search: SearchInterception,
  ) =>
    | readonly SearchedMessage[]
    | null
    | void
    | Promise<readonly SearchedMessage[] | null | void>

  export interface Ui {
    registerSearchProvider(provider: SearchProvider): Disposer
  }

  export interface Tg {
    interceptSearch(interceptor: SearchInterceptor): Disposer
  }
}
)TS";
}

} // namespace Tele::Scripting
