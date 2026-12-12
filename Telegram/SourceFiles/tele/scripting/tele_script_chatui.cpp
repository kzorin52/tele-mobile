#include "tele/scripting/tele_script_chatui.h"

#include "base/call_delayed.h"
#include "base/qt_signal_producer.h"
#include "data/data_changes.h"
#include "data/data_forum_topic.h"
#include "data/data_peer.h"
#include "data/data_saved_sublist.h"
#include "data/data_session.h"
#include "data/notify/data_notify_settings.h"
#include "dialogs/dialogs_key.h"
#include "main/main_session.h"
#include "main/session/send_as_peers.h"
#include "mainwindow.h"
#include "storage/localimageloader.h"
#include "storage/storage_media_prepare.h"
#include "tele/scripting/tele_script_instance.h"
#include "tele/scripting/tele_script_native.h"
#include "tele/secret/secret_chats.h"
#include "ui/chat/attach/attach_prepare.h"
#include "ui/qt_object_factory.h"
#include "ui/rp_widget.h"
#include "ui/widgets/buttons.h"
#include "ui/widgets/labels.h"
#include "ui/widgets/shadow.h"
#include "window/window_session_controller.h"
#include "styles/style_boxes.h"
#include "styles/style_chat_helpers.h"
#include "styles/style_widgets.h"

#include <QtCore/QFileInfo>
#include <QtCore/QMimeData>
#include <QtCore/QPointer>
#include <QtGui/QGuiApplication>
#include <QtGui/QPainter>
#include <QtWidgets/QApplication>
#include <QtWidgets/QTextEdit>

#include <map>
#include <QtGui/QWindow>

namespace Tele::Scripting {
namespace {

constexpr auto kChannelShift = std::int64_t(1000000000000);
constexpr auto kPasteTimeout = crl::time(2000);
constexpr auto kMaxButtons = 3;
constexpr auto kMaxFiles = 100;

enum class Op {
	Banner,
	BannerRemove,
	Selection,
	OnSelection,
	Focused,
	OnFocus,
	OnComposeState,
	Off,
	ComposeState,
	SetReply,
	Attach,
	SendOptions,
	InterceptPaste,
	Answer,
};

enum class ListenerKind {
	Selection,
	Focus,
	Compose,
};

struct AttachedFile {
	QString name;
	QByteArray bytes;
};

struct PasteVerdict {
	enum class Kind {
		Keep,
		Drop,
		Text,
		Files,
	};
	Kind kind = Kind::Keep;
	QString text;
	std::vector<AttachedFile> files;
};

struct PasteFile {
	QString name;
	QString path;
	qint64 size = 0;
};

struct PasteData {
	PeerId peer = 0;
	QString kind;
	QString text;
	std::vector<PasteFile> files;
};

struct PasteRun {
	PasteData data;
	std::vector<int> interceptors;
	Fn<void(PasteVerdict)> done;
};

struct Banner {
	int id = 0;
	not_null<Instance*> owner;
	base::weak_ptr<Instance> instance;
	not_null<Main::Session*> session;
	PeerId peer = 0;
	QString text;
	QString icon;
	std::vector<QString> buttons;
	bool closable = true;
	int handler = 0;
};

struct Listener {
	not_null<Instance*> owner;
	base::weak_ptr<Instance> instance;
	int kept = 0;
	ListenerKind kind = ListenerKind::Selection;
	bool scheduled = false;
	rpl::lifetime lifetime;
};

struct Interceptor {
	int id = 0;
	not_null<Instance*> owner;
	base::weak_ptr<Instance> instance;
	not_null<Main::Session*> session;
	int kept = 0;
};

struct Answer {
	not_null<Instance*> owner;
	Fn<void(PasteVerdict)> done;
};

struct SelectionEntry {
	not_null<Ui::RpWidget*> source;
	not_null<Main::Session*> session;
	PeerId peer = 0;
	std::vector<MsgId> ids;
};

struct ComposeSnapshot {
	PeerId peer = 0;
	MsgId topicId = 0;
	PeerId sublistPeerId = 0;
	FullMsgId replyTo;
	MsgId editing = 0;
	int attached = 0;
	bool silent = false;
	bool scheduled = false;
	PeerId sendAs = 0;

	friend inline bool operator==(
		const ComposeSnapshot &,
		const ComposeSnapshot &) = default;
};

struct Surface {
	not_null<Ui::RpWidget*> owner;
	not_null<Main::Session*> session;
	ComposeSurface data;
	std::optional<ComposeSnapshot> last;
};

struct ComposeChange {
	not_null<Main::Session*> session;
	ComposeSnapshot state;
};

class MimeInserter final : public QTextEdit {
public:
	[[nodiscard]] static auto Method() {
		return &MimeInserter::insertFromMimeData;
	}

};

class BannerBar final : public Ui::RpWidget {
public:
	BannerBar(QWidget *parent, const Banner &banner);

private:
	int resizeGetHeight(int newWidth) override;
	void paintEvent(QPaintEvent *e) override;

	const not_null<Ui::FlatLabel*> _text;
	std::vector<not_null<Ui::RoundButton*>> _buttons;
	Ui::IconButton *_close = nullptr;
	const not_null<Ui::PlainShadow*> _shadow;

};

class ChatBanners final : public Ui::RpWidget {
public:
	ChatBanners(
		QWidget *parent,
		not_null<PeerData*> peer,
		Fn<void()> relayout);

private:
	int resizeGetHeight(int newWidth) override;
	bool refresh();

	const not_null<Main::Session*> _session;
	const PeerId _peer;
	const Fn<void()> _relayout;
	std::vector<int> _ids;
	std::vector<base::unique_qptr<BannerBar>> _bars;
	bool _scheduled = false;

};

int ReplayingPaste = 0;

[[nodiscard]] int NextId() {
	static auto result = 0;
	return ++result;
}

[[nodiscard]] std::vector<Banner> &Banners() {
	static auto result = std::vector<Banner>();
	return result;
}

[[nodiscard]] rpl::event_stream<> &BannerChanges() {
	static auto result = rpl::event_stream<>();
	return result;
}

[[nodiscard]] std::map<int, std::unique_ptr<Listener>> &Listeners() {
	static auto result = std::map<int, std::unique_ptr<Listener>>();
	return result;
}

[[nodiscard]] std::vector<Interceptor> &Interceptors() {
	static auto result = std::vector<Interceptor>();
	return result;
}

[[nodiscard]] std::map<int, Answer> &Answers() {
	static auto result = std::map<int, Answer>();
	return result;
}

[[nodiscard]] std::vector<SelectionEntry> &Selections() {
	static auto result = std::vector<SelectionEntry>();
	return result;
}

[[nodiscard]] base::flat_set<not_null<Ui::RpWidget*>> &WatchedSources() {
	static auto result = base::flat_set<not_null<Ui::RpWidget*>>();
	return result;
}

[[nodiscard]] auto SelectionChanges()
-> rpl::event_stream<not_null<Main::Session*>> & {
	static auto result = rpl::event_stream<not_null<Main::Session*>>();
	return result;
}

[[nodiscard]] std::vector<std::unique_ptr<Surface>> &Surfaces() {
	static auto result = std::vector<std::unique_ptr<Surface>>();
	return result;
}

[[nodiscard]] rpl::event_stream<ComposeChange> &ComposeChanges() {
	static auto result = rpl::event_stream<ComposeChange>();
	return result;
}

[[nodiscard]] base::flat_set<not_null<Instance*>> &Tracked() {
	static auto result = base::flat_set<not_null<Instance*>>();
	return result;
}

[[nodiscard]] std::int64_t MarkedId(PeerId id) {
	return peerIsUser(id)
		? std::int64_t(peerToUser(id).bare)
		: peerIsChat(id)
		? -std::int64_t(peerToChat(id).bare)
		: (-kChannelShift - std::int64_t(peerToChannel(id).bare));
}

[[nodiscard]] std::optional<PeerId> PeerFromMarked(
		JSContext *ctx,
		JSValueConst value) {
	if (!JS_IsBigInt(value)) {
		return std::nullopt;
	}
	auto id = std::int64_t();
	if (JS_ToBigInt64(ctx, &id, value)) {
		JS_FreeValue(ctx, JS_GetException(ctx));
		return std::nullopt;
	} else if (id > 0) {
		return peerFromUser(UserId(std::uint64_t(id)));
	} else if (id <= -kChannelShift) {
		return peerFromChannel(ChannelId(std::uint64_t(-id - kChannelShift)));
	} else if (id < 0) {
		return peerFromChat(ChatId(std::uint64_t(-id)));
	}
	return std::nullopt;
}

[[nodiscard]] Window::SessionController *WindowOf(
		not_null<Main::Session*> session) {
	auto result = (Window::SessionController*)nullptr;
	for (const auto &window : session->windows()) {
		if (window->isPrimary()) {
			return window;
		} else if (!result) {
			result = window;
		}
	}
	return result;
}

[[nodiscard]] PeerData *ActivePeer(not_null<Main::Session*> session) {
	const auto window = WindowOf(session);
	return window ? window->activeChatCurrent().peer() : nullptr;
}

[[nodiscard]] bool Focused(not_null<Main::Session*> session) {
	for (const auto &window : session->windows()) {
		if (window->widget()->isActiveWindow()) {
			return true;
		}
	}
	return false;
}

[[nodiscard]] QString ArrayString(
		JSContext *ctx,
		JSValueConst array,
		int index) {
	auto item = JS_GetPropertyUint32(ctx, array, std::uint32_t(index));
	auto result = JS_IsString(item) ? FromStd(ToStd(ctx, item)) : QString();
	JS_FreeValue(ctx, item);
	return result;
}

[[nodiscard]] int ArrayLength(JSContext *ctx, JSValueConst array) {
	auto value = JS_GetPropertyStr(ctx, array, "length");
	auto result = std::int64_t();
	if (JS_ToInt64(ctx, &result, value)) {
		JS_FreeValue(ctx, JS_GetException(ctx));
		result = 0;
	}
	JS_FreeValue(ctx, value);
	return int(std::clamp(result, std::int64_t(0), std::int64_t(1 << 20)));
}

[[nodiscard]] std::optional<std::vector<AttachedFile>> FilesFrom(
		JSContext *ctx,
		JSValueConst value) {
	if (!JS_IsArray(value)) {
		return std::nullopt;
	}
	const auto length = ArrayLength(ctx, value);
	if (length < 1 || length > kMaxFiles) {
		return std::nullopt;
	}
	auto result = std::vector<AttachedFile>();
	result.reserve(length);
	for (auto i = 0; i != length; ++i) {
		auto item = JS_GetPropertyUint32(ctx, value, std::uint32_t(i));
		if (!JS_IsObject(item)) {
			JS_FreeValue(ctx, item);
			return std::nullopt;
		}
		auto name = StringProperty(ctx, item, "name");
		auto bytes = JS_GetPropertyStr(ctx, item, "bytes");
		auto content = BytesFrom(ctx, bytes);
		JS_FreeValue(ctx, bytes);
		JS_FreeValue(ctx, item);
		if (name.isEmpty() || !content || content->isEmpty()) {
			return std::nullopt;
		}
		result.push_back({
			.name = std::move(name),
			.bytes = std::move(*content),
		});
	}
	return result;
}

void FinishAnswer(int callId, PasteVerdict verdict) {
	auto &answers = Answers();
	const auto i = answers.find(callId);
	if (i == end(answers)) {
		return;
	}
	const auto done = std::move(i->second.done);
	answers.erase(i);
	if (done) {
		done(std::move(verdict));
	}
}

void Forget(not_null<Instance*> instance) {
	auto &banners = Banners();
	const auto before = banners.size();
	banners.erase(
		ranges::remove(banners, instance, &Banner::owner),
		end(banners));
	if (banners.size() != before) {
		BannerChanges().fire({});
	}
	auto &listeners = Listeners();
	for (auto i = begin(listeners); i != end(listeners);) {
		if (i->second->owner == instance) {
			i = listeners.erase(i);
		} else {
			++i;
		}
	}
	auto &interceptors = Interceptors();
	interceptors.erase(
		ranges::remove(interceptors, instance, &Interceptor::owner),
		end(interceptors));
	auto pending = std::vector<int>();
	for (const auto &[id, answer] : Answers()) {
		if (answer.owner == instance) {
			pending.push_back(id);
		}
	}
	if (!pending.empty()) {
		crl::on_main([=] {
			for (const auto id : pending) {
				FinishAnswer(id, PasteVerdict());
			}
		});
	}
}

void Track(not_null<Instance*> instance) {
	if (!Tracked().emplace(instance).second) {
		return;
	}
	ScriptLifetime(instance).add([=] {
		Tracked().remove(instance);
		Forget(instance);
	});
}

[[nodiscard]] not_null<Listener*> AddListener(
		int id,
		not_null<Instance*> instance,
		JSValueConst fn,
		ListenerKind kind) {
	Track(instance);
	auto &slot = Listeners()[id];
	slot = std::make_unique<Listener>(Listener{
		.owner = instance,
		.instance = base::make_weak(instance.get()),
		.kept = KeepFunction(instance, fn),
		.kind = kind,
	});
	return slot.get();
}

void Later(int id, Fn<void(not_null<Listener*>)> callback) {
	crl::on_main([=] {
		const auto &listeners = Listeners();
		const auto i = listeners.find(id);
		if (i != end(listeners)) {
			callback(i->second.get());
		}
	});
}

[[nodiscard]] bool HasComposeListeners() {
	return ranges::any_of(Listeners(), [](const auto &pair) {
		return (pair.second->kind == ListenerKind::Compose);
	});
}

void ClickBanner(int id, int index) {
	const auto &banners = Banners();
	const auto i = ranges::find(banners, id, &Banner::id);
	if (i == end(banners)) {
		return;
	}
	const auto instance = i->instance;
	const auto handler = i->handler;
	crl::on_main([=] {
		CallKept(instance, handler, [=](JSContext *ctx) {
			auto result = JS_NewObject(ctx);
			JS_SetPropertyStr(ctx, result, "button", JS_NewInt32(ctx, index));
			return result;
		}, u"tg.ui.banner"_q);
	});
}

void CloseBanner(int id) {
	auto &banners = Banners();
	const auto i = ranges::find(banners, id, &Banner::id);
	if (i == end(banners)) {
		return;
	}
	const auto instance = i->instance;
	const auto handler = i->handler;
	banners.erase(i);
	BannerChanges().fire({});
	crl::on_main([=] {
		CallKept(instance, handler, [](JSContext *ctx) {
			auto result = JS_NewObject(ctx);
			JS_SetPropertyStr(ctx, result, "closed", JS_TRUE);
			return result;
		}, u"tg.ui.banner"_q);
		ForgetKept(instance, handler);
	});
}

BannerBar::BannerBar(QWidget *parent, const Banner &banner)
: RpWidget(parent)
, _text(Ui::CreateChild<Ui::FlatLabel>(
	this,
	(banner.icon.isEmpty()
		? banner.text
		: QString(banner.icon + QChar(' ') + banner.text)),
	st::defaultFlatLabel))
, _shadow(Ui::CreateChild<Ui::PlainShadow>(this)) {
	const auto id = banner.id;
	for (auto i = 0; i != int(banner.buttons.size()); ++i) {
		const auto button = Ui::CreateChild<Ui::RoundButton>(
			this,
			rpl::single(banner.buttons[i]),
			st::defaultLightButton);
		button->setTextTransform(Ui::RoundButtonTextTransform::NoTransform);
		button->setClickedCallback([=] {
			ClickBanner(id, i);
		});
		_buttons.push_back(button);
	}
	if (banner.closable) {
		_close = Ui::CreateChild<Ui::IconButton>(
			this,
			st::historyReplyCancel);
		_close->setClickedCallback([=] {
			CloseBanner(id);
		});
	}
}

int BannerBar::resizeGetHeight(int newWidth) {
	const auto skip = st::historyContactStatusMinSkip;
	auto right = newWidth - (_close ? _close->width() : skip);
	auto buttons = 0;
	for (const auto button : _buttons) {
		buttons += button->width();
	}
	const auto textWidth = right
		- buttons
		- (_buttons.empty() ? 0 : skip)
		- skip;
	_text->resizeToWidth(std::max(textWidth, 1));
	const auto height = std::max(
		st::historyContactStatusButton.height,
		_text->height() + skip);
	_text->moveToLeft(skip, (height - _text->height()) / 2, newWidth);
	for (auto i = int(_buttons.size()); i != 0;) {
		const auto button = _buttons[--i];
		right -= button->width();
		button->moveToLeft(
			right,
			(height - button->height()) / 2,
			newWidth);
	}
	if (_close) {
		_close->moveToLeft(
			newWidth - _close->width(),
			(height - _close->height()) / 2,
			newWidth);
	}
	_shadow->setGeometry(0, height - st::lineWidth, newWidth, st::lineWidth);
	return height;
}

void BannerBar::paintEvent(QPaintEvent *e) {
	QPainter p(this);
	p.fillRect(e->rect(), st::historyContactStatusButton.bgColor);
}

ChatBanners::ChatBanners(
	QWidget *parent,
	not_null<PeerData*> peer,
	Fn<void()> relayout)
: RpWidget(parent)
, _session(&peer->session())
, _peer(peer->id)
, _relayout(std::move(relayout)) {
	refresh();
	resizeToWidth(parent->width());
	BannerChanges().events() | rpl::on_next([=] {
		if (_scheduled) {
			return;
		}
		_scheduled = true;
		crl::on_main(this, [=] {
			_scheduled = false;
			if (refresh()) {
				resizeToWidth(width());
				if (_relayout) {
					_relayout();
				}
			}
		});
	}, lifetime());
}

int ChatBanners::resizeGetHeight(int newWidth) {
	auto top = 0;
	for (const auto &bar : _bars) {
		bar->resizeToWidth(newWidth);
		bar->moveToLeft(0, top, newWidth);
		top += bar->height();
	}
	return top;
}

bool ChatBanners::refresh() {
	auto ids = std::vector<int>();
	for (const auto &banner : Banners()) {
		if (banner.session == _session && banner.peer == _peer) {
			ids.push_back(banner.id);
		}
	}
	if (ids == _ids) {
		return false;
	}
	_ids = std::move(ids);
	_bars.clear();
	for (const auto &banner : Banners()) {
		if (banner.session == _session && banner.peer == _peer) {
			_bars.push_back(base::make_unique_q<BannerBar>(this, banner));
			_bars.back()->show();
		}
	}
	return true;
}

[[nodiscard]] const SelectionEntry *CurrentSelection(
		not_null<Main::Session*> session) {
	const auto &entries = Selections();
	for (auto i = entries.rbegin(); i != entries.rend(); ++i) {
		if (i->session == session && i->source->isVisible()) {
			return &*i;
		}
	}
	return nullptr;
}

[[nodiscard]] JSValue SelectionValue(
		JSContext *ctx,
		PeerId peer,
		const std::vector<MsgId> &ids) {
	auto result = JS_NewObject(ctx);
	JS_SetPropertyStr(
		ctx,
		result,
		"chatId",
		JS_NewBigInt64(ctx, MarkedId(peer)));
	auto list = JS_NewArray(ctx);
	for (auto i = 0; i != int(ids.size()); ++i) {
		JS_SetPropertyUint32(
			ctx,
			list,
			std::uint32_t(i),
			JS_NewInt64(ctx, ids[i].bare));
	}
	JS_SetPropertyStr(ctx, result, "ids", list);
	return result;
}

[[nodiscard]] bool SilentOf(not_null<PeerData*> peer) {
	const auto &settings = peer->owner().notifySettings();
	return peer->isBroadcast()
		&& !settings.silentPostsUnknown(peer)
		&& settings.silentPosts(peer);
}

[[nodiscard]] PeerId SendAsOf(not_null<PeerData*> peer) {
	auto &peers = peer->session().sendAsPeers();
	return (peers.list({ peer }).size() > 1)
		? peers.resolveChosen(peer)->id
		: PeerId();
}

[[nodiscard]] ComposeSnapshot SnapshotOf(const Surface &surface) {
	const auto &data = surface.data;
	const auto peer = data.peer ? data.peer() : nullptr;
	if (!peer || Secret::IsSecretPeer(peer)) {
		return ComposeSnapshot();
	}
	const auto thread = data.thread ? data.thread() : nullptr;
	const auto topic = thread ? thread->asTopic() : nullptr;
	const auto sublist = thread ? thread->asSublist() : nullptr;
	return {
		.peer = peer->id,
		.topicId = topic ? topic->rootId() : MsgId(),
		.sublistPeerId = sublist ? sublist->sublistPeer()->id : PeerId(),
		.replyTo = data.replyTo ? data.replyTo() : FullMsgId(),
		.editing = data.editing ? data.editing() : MsgId(),
		.attached = data.attached ? data.attached() : 0,
		.silent = SilentOf(not_null(peer)),
		.scheduled = data.scheduled,
		.sendAs = SendAsOf(not_null(peer)),
	};
}

void CheckSurface(not_null<Surface*> surface) {
	if (!surface->data.replyTo || !HasComposeListeners()) {
		return;
	}
	const auto snapshot = SnapshotOf(*surface);
	if (surface->last == snapshot) {
		return;
	}
	surface->last = snapshot;
	if (snapshot.peer) {
		ComposeChanges().fire({
			.session = surface->session,
			.state = snapshot,
		});
	}
}

template <typename Check>
[[nodiscard]] Surface *FindSurface(
		not_null<Main::Session*> session,
		PeerId peer,
		Check check) {
	auto result = (Surface*)nullptr;
	for (const auto &surface : Surfaces()) {
		if (surface->session != session || !check(surface->data)) {
			continue;
		}
		const auto current = surface->data.peer
			? surface->data.peer()
			: nullptr;
		if (!current || current->id != peer) {
			continue;
		} else if (surface->owner->isVisible()) {
			return surface.get();
		} else if (!result) {
			result = surface.get();
		}
	}
	return result;
}

[[nodiscard]] JSValue StateValue(
		JSContext *ctx,
		const ComposeSnapshot &state) {
	auto result = JS_NewObject(ctx);
	JS_SetPropertyStr(
		ctx,
		result,
		"chatId",
		JS_NewBigInt64(ctx, MarkedId(state.peer)));
	JS_SetPropertyStr(
		ctx,
		result,
		"topicId",
		state.topicId ? JS_NewInt64(ctx, state.topicId.bare) : JS_NULL);
	JS_SetPropertyStr(
		ctx,
		result,
		"sublistPeerId",
		(state.sublistPeerId
			? JS_NewBigInt64(ctx, MarkedId(state.sublistPeerId))
			: JS_NULL));
	if (state.replyTo) {
		auto reply = JS_NewObject(ctx);
		JS_SetPropertyStr(
			ctx,
			reply,
			"chatId",
			JS_NewBigInt64(ctx, MarkedId(state.replyTo.peer)));
		JS_SetPropertyStr(
			ctx,
			reply,
			"messageId",
			JS_NewInt64(ctx, state.replyTo.msg.bare));
		JS_SetPropertyStr(ctx, result, "replyTo", reply);
	} else {
		JS_SetPropertyStr(ctx, result, "replyTo", JS_NULL);
	}
	JS_SetPropertyStr(
		ctx,
		result,
		"editing",
		state.editing ? JS_NewInt64(ctx, state.editing.bare) : JS_NULL);
	JS_SetPropertyStr(ctx, result, "silent", JS_NewBool(ctx, state.silent));
	JS_SetPropertyStr(
		ctx,
		result,
		"scheduled",
		JS_NewBool(ctx, state.scheduled));
	JS_SetPropertyStr(
		ctx,
		result,
		"sendAs",
		state.sendAs
			? JS_NewBigInt64(ctx, MarkedId(state.sendAs))
			: JS_NULL);
	JS_SetPropertyStr(
		ctx,
		result,
		"attached",
		JS_NewInt32(ctx, state.attached));
	return result;
}

void AttachFiles(
		not_null<Main::Session*> session,
		PeerId peer,
		std::vector<AttachedFile> files,
		Fn<void(bool)> done) {
	auto list = std::make_shared<Ui::PreparedList>();
	const auto max = Ui::MaxAlbumItems();
	for (auto &file : files) {
		auto prepared = Ui::PreparedFile(QString());
		prepared.displayName = file.name;
		prepared.size = file.bytes.size();
		prepared.content = std::move(file.bytes);
		if (int(list->files.size()) < max) {
			list->files.push_back(std::move(prepared));
		} else {
			list->filesToProcess.push_back(std::move(prepared));
		}
	}
	const auto previewWidth = int(st::sendMediaPreviewSize);
	const auto sideLimit = PhotoSideLimit();
	const auto weak = base::make_weak(session.get());
	crl::async([=] {
		for (auto &file : list->files) {
			Storage::PrepareDetails(file, previewWidth, sideLimit);
		}
		crl::on_main([=] {
			const auto strong = weak.get();
			const auto surface = strong
				? FindSurface(not_null(strong), peer, [](
						const ComposeSurface &data) {
					return bool(data.attach);
				})
				: nullptr;
			const auto attached = surface
				&& surface->data.attach(std::move(*list));
			if (done) {
				done(attached);
			}
		});
	});
}

[[nodiscard]] PasteVerdict VerdictFrom(JSContext *ctx, JSValueConst value) {
	auto result = PasteVerdict();
	if (!JS_IsObject(value)) {
		return result;
	}
	const auto kind = StringProperty(ctx, value, "kind");
	if (kind == u"drop"_q) {
		result.kind = PasteVerdict::Kind::Drop;
	} else if (kind == u"text"_q) {
		result.kind = PasteVerdict::Kind::Text;
		result.text = StringProperty(ctx, value, "text");
	} else if (kind == u"files"_q) {
		auto files = JS_GetPropertyStr(ctx, value, "files");
		auto parsed = FilesFrom(ctx, files);
		JS_FreeValue(ctx, files);
		if (parsed) {
			result.kind = PasteVerdict::Kind::Files;
			result.files = std::move(*parsed);
		}
	}
	return result;
}

[[nodiscard]] bool InterceptsPaste(not_null<Main::Session*> session) {
	return ranges::any_of(Interceptors(), [&](const Interceptor &entry) {
		return (entry.session == session)
			&& (entry.instance.get() != nullptr);
	});
}

[[nodiscard]] std::shared_ptr<QMimeData> CopyMime(
		not_null<const QMimeData*> data) {
	auto result = std::make_shared<QMimeData>();
	for (const auto &format : data->formats()) {
		result->setData(format, data->data(format));
	}
	if (data->hasUrls()) {
		result->setUrls(data->urls());
	}
	if (data->hasImage()) {
		result->setImageData(data->imageData());
	}
	if (data->hasText()) {
		result->setText(data->text());
	}
	return result;
}

[[nodiscard]] PasteData PasteDataOf(
		PeerId peer,
		not_null<const QMimeData*> data) {
	auto result = PasteData{
		.peer = peer,
		.text = data->hasText() ? data->text() : QString(),
	};
	for (const auto &url : data->urls()) {
		if (url.isLocalFile()) {
			const auto path = url.toLocalFile();
			const auto info = QFileInfo(path);
			result.files.push_back({
				.name = info.fileName(),
				.path = path,
				.size = info.size(),
			});
		}
	}
	result.kind = !result.files.empty()
		? u"files"_q
		: data->hasImage()
		? u"image"_q
		: u"text"_q;
	return result;
}

[[nodiscard]] JSValue PasteValue(
		JSContext *ctx,
		int callId,
		const PasteData &data) {
	auto paste = JS_NewObject(ctx);
	JS_SetPropertyStr(
		ctx,
		paste,
		"chatId",
		JS_NewBigInt64(ctx, MarkedId(data.peer)));
	JS_SetPropertyStr(ctx, paste, "kind", NewString(ctx, data.kind));
	JS_SetPropertyStr(ctx, paste, "text", NewString(ctx, data.text));
	auto files = JS_NewArray(ctx);
	for (auto i = 0; i != int(data.files.size()); ++i) {
		const auto &file = data.files[i];
		auto item = JS_NewObject(ctx);
		JS_SetPropertyStr(ctx, item, "name", NewString(ctx, file.name));
		JS_SetPropertyStr(ctx, item, "path", NewString(ctx, file.path));
		JS_SetPropertyStr(ctx, item, "size", JS_NewInt64(ctx, file.size));
		JS_SetPropertyUint32(ctx, files, std::uint32_t(i), item);
	}
	JS_SetPropertyStr(ctx, paste, "files", files);
	auto result = JS_NewObject(ctx);
	JS_SetPropertyStr(ctx, result, "callId", JS_NewInt32(ctx, callId));
	JS_SetPropertyStr(ctx, result, "paste", paste);
	return result;
}

void AskFrom(std::shared_ptr<PasteRun> run, std::size_t index) {
	const auto &interceptors = Interceptors();
	for (; index < run->interceptors.size(); ++index) {
		const auto i = ranges::find(
			interceptors,
			run->interceptors[index],
			&Interceptor::id);
		if (i == end(interceptors) || !i->instance.get()) {
			continue;
		}
		const auto callId = NextId();
		const auto next = index + 1;
		Answers().emplace(callId, Answer{
			.owner = i->owner,
			.done = [=](PasteVerdict verdict) {
				if (verdict.kind == PasteVerdict::Kind::Keep) {
					AskFrom(run, next);
				} else {
					run->done(std::move(verdict));
				}
			},
		});
		const auto instance = i->instance;
		const auto kept = i->kept;
		base::call_delayed(kPasteTimeout, [=] {
			FinishAnswer(callId, PasteVerdict());
		});
		CallKept(instance, kept, [=](JSContext *ctx) {
			return PasteValue(ctx, callId, run->data);
		}, u"tg.compose.interceptPaste"_q);
		return;
	}
	run->done(PasteVerdict());
}

void Replay(
		const QPointer<Ui::InputField> &field,
		not_null<const QMimeData*> data) {
	const auto strong = field.data();
	if (!strong) {
		return;
	}
	const auto edit = strong->rawTextEdit().get();
	++ReplayingPaste;
	(edit->*MimeInserter::Method())(data.get());
	--ReplayingPaste;
}

void ApplyPaste(
		const QPointer<Ui::InputField> &field,
		const base::weak_ptr<Main::Session> &session,
		PeerId peer,
		const std::shared_ptr<QMimeData> &copy,
		PasteVerdict verdict) {
	switch (verdict.kind) {
	case PasteVerdict::Kind::Drop:
		return;
	case PasteVerdict::Kind::Files:
		if (const auto strong = session.get()) {
			AttachFiles(
				not_null(strong),
				peer,
				std::move(verdict.files),
				nullptr);
		}
		return;
	case PasteVerdict::Kind::Text: {
		QMimeData data;
		data.setText(verdict.text);
		Replay(field, &data);
		return;
	}
	case PasteVerdict::Kind::Keep:
		Replay(field, copy.get());
		return;
	}
}

JSValue NativeChatUi(
		JSContext *ctx,
		JSValueConst self,
		int argc,
		JSValueConst *argv,
		int magic) {
	const auto raw = Instance::From(ctx);
	if (!raw) {
		return JS_ThrowInternalError(ctx, "the script was stopped");
	}
	const auto owner = not_null<Instance*>(raw);
	const auto session = ScriptSession(owner);
	const auto arg = [&](int index) {
		return (argc > index) ? argv[index] : JS_UNDEFINED;
	};
	const auto targetPeer = [&](int index) -> PeerData* {
		const auto value = arg(index);
		const auto id = PeerFromMarked(ctx, value);
		const auto peer = id
			? session->data().peerLoaded(*id)
			: (JS_IsNull(value) || JS_IsUndefined(value))
			? ActivePeer(session)
			: nullptr;
		return (peer && !Secret::IsSecretPeer(peer)) ? peer : nullptr;
	};
	const auto idArg = [&](int index) {
		auto result = std::int32_t();
		if (JS_ToInt32(ctx, &result, arg(index))) {
			JS_FreeValue(ctx, JS_GetException(ctx));
			return 0;
		}
		return int(result);
	};
	switch (Op(magic)) {
	case Op::Banner: {
		const auto chat = PeerFromMarked(ctx, arg(0));
		const auto options = arg(1);
		if (!chat || !JS_IsObject(options) || !JS_IsFunction(ctx, arg(2))) {
			return JS_ThrowTypeError(ctx, "tg.ui.banner(options)");
		}
		auto banner = Banner{
			.id = NextId(),
			.owner = owner,
			.instance = base::make_weak(raw),
			.session = session,
			.peer = *chat,
			.text = StringProperty(ctx, options, "text"),
			.icon = StringProperty(ctx, options, "icon"),
			.closable = BoolProperty(ctx, options, "closable"),
		};
		if (banner.text.isEmpty()) {
			return JS_ThrowTypeError(
				ctx,
				"tg.ui.banner: text must be a non-empty string");
		}
		auto buttons = JS_GetPropertyStr(ctx, options, "buttons");
		if (JS_IsArray(buttons)) {
			const auto count = std::min(ArrayLength(ctx, buttons), kMaxButtons);
			for (auto i = 0; i != count; ++i) {
				banner.buttons.push_back(ArrayString(ctx, buttons, i));
			}
		}
		JS_FreeValue(ctx, buttons);
		Track(owner);
		banner.handler = KeepFunction(owner, arg(2));
		const auto id = banner.id;
		Banners().push_back(std::move(banner));
		BannerChanges().fire({});
		return JS_NewInt32(ctx, id);
	}
	case Op::BannerRemove: {
		const auto id = idArg(0);
		auto &banners = Banners();
		const auto i = ranges::find_if(banners, [&](const Banner &banner) {
			return (banner.id == id) && (banner.owner == owner);
		});
		if (i != end(banners)) {
			const auto instance = i->instance;
			const auto handler = i->handler;
			banners.erase(i);
			ForgetKept(instance, handler);
			BannerChanges().fire({});
		}
		return JS_UNDEFINED;
	}
	case Op::Selection:
		if (const auto entry = CurrentSelection(session)) {
			return SelectionValue(ctx, entry->peer, entry->ids);
		}
		return JS_NULL;
	case Op::OnSelection: {
		if (!JS_IsFunction(ctx, arg(0))) {
			return JS_ThrowTypeError(ctx, "tg.ui.onSelectionChanged(function)");
		}
		const auto id = NextId();
		const auto listener = AddListener(
			id,
			owner,
			arg(0),
			ListenerKind::Selection);
		SelectionChanges().events(
		) | rpl::filter([=](not_null<Main::Session*> changed) {
			return (changed == session);
		}) | rpl::on_next([=] {
			if (listener->scheduled) {
				return;
			}
			listener->scheduled = true;
			Later(id, [=](not_null<Listener*> entry) {
				entry->scheduled = false;
				const auto current = CurrentSelection(session);
				const auto peer = current ? current->peer : PeerId();
				const auto ids = current
					? current->ids
					: std::vector<MsgId>();
				CallKept(entry->instance, entry->kept, [=](JSContext *ctx) {
					return peer ? SelectionValue(ctx, peer, ids) : JS_NULL;
				}, u"tg.ui.onSelectionChanged"_q);
			});
		}, listener->lifetime);
		return JS_NewInt32(ctx, id);
	}
	case Op::Focused:
		return JS_NewBool(ctx, Focused(session));
	case Op::OnFocus: {
		if (!JS_IsFunction(ctx, arg(0))) {
			return JS_ThrowTypeError(ctx, "tg.app.focus.onChange(function)");
		}
		const auto id = NextId();
		const auto listener = AddListener(
			id,
			owner,
			arg(0),
			ListenerKind::Focus);
		const auto last = std::make_shared<bool>(Focused(session));
		base::qt_signal_producer(
			qApp,
			&QGuiApplication::focusWindowChanged
		) | rpl::to_empty | rpl::on_next([=] {
			Later(id, [=](not_null<Listener*> entry) {
				const auto now = Focused(session);
				if (*last == now) {
					return;
				}
				*last = now;
				CallKept(entry->instance, entry->kept, [=](JSContext *ctx) {
					return JS_NewBool(ctx, now);
				}, u"tg.app.focus.onChange"_q);
			});
		}, listener->lifetime);
		return JS_NewInt32(ctx, id);
	}
	case Op::OnComposeState: {
		if (!JS_IsFunction(ctx, arg(0))) {
			return JS_ThrowTypeError(ctx, "tg.compose.onStateChange(function)");
		}
		const auto id = NextId();
		const auto listener = AddListener(
			id,
			owner,
			arg(0),
			ListenerKind::Compose);
		ComposeChanges().events(
		) | rpl::filter([=](const ComposeChange &change) {
			return (change.session == session);
		}) | rpl::on_next([=](const ComposeChange &change) {
			const auto state = change.state;
			Later(id, [=](not_null<Listener*> entry) {
				CallKept(entry->instance, entry->kept, [=](JSContext *ctx) {
					return StateValue(ctx, state);
				}, u"tg.compose.onStateChange"_q);
			});
		}, listener->lifetime);
		for (const auto &surface : Surfaces()) {
			if (surface->session == session) {
				surface->last = SnapshotOf(*surface);
			}
		}
		return JS_NewInt32(ctx, id);
	}
	case Op::Off: {
		const auto id = idArg(0);
		auto &listeners = Listeners();
		const auto i = listeners.find(id);
		if (i != end(listeners) && i->second->owner == owner) {
			ForgetKept(i->second->instance, i->second->kept);
			listeners.erase(i);
		}
		auto &interceptors = Interceptors();
		const auto j = ranges::find(interceptors, id, &Interceptor::id);
		if (j != end(interceptors) && j->owner == owner) {
			ForgetKept(j->instance, j->kept);
			interceptors.erase(j);
		}
		return JS_UNDEFINED;
	}
	case Op::ComposeState: {
		const auto peer = targetPeer(0);
		const auto surface = peer
			? FindSurface(session, peer->id, [](const ComposeSurface &data) {
				return bool(data.replyTo);
			})
			: nullptr;
		const auto state = surface ? SnapshotOf(*surface) : ComposeSnapshot();
		return state.peer ? StateValue(ctx, state) : JS_NULL;
	}
	case Op::SetReply: {
		const auto peer = targetPeer(0);
		auto msg = std::int64_t();
		if (JS_IsNumber(arg(1)) && JS_ToInt64(ctx, &msg, arg(1))) {
			return JS_EXCEPTION;
		} else if (msg < 0) {
			return JS_ThrowTypeError(
				ctx,
				"tg.compose.setReply: messageId must be a positive integer or null");
		}
		const auto surface = peer
			? FindSurface(session, peer->id, [](const ComposeSurface &data) {
				return bool(data.setReply);
			})
			: nullptr;
		if (!surface
			|| (msg && !session->data().message(peer->id, MsgId(msg)))) {
			return JS_FALSE;
		}
		surface->data.setReply(MsgId(msg));
		return JS_TRUE;
	}
	case Op::Attach: {
		const auto peer = targetPeer(0);
		auto files = FilesFrom(ctx, arg(1));
		if (!files) {
			return JS_ThrowTypeError(
				ctx,
				"tg.compose.attach: files must be a non-empty array of { name, bytes }");
		}
		auto created = NewPending(ctx);
		const auto pending = created.first;
		if (JS_IsException(created.second)) {
			return created.second;
		} else if (!peer) {
			Resolve(pending, [](JSContext*) { return JS_FALSE; });
			return created.second;
		}
		AttachFiles(session, peer->id, std::move(*files), [=](bool done) {
			Resolve(pending, [=](JSContext *ctx) {
				return JS_NewBool(ctx, done);
			});
		});
		return created.second;
	}
	case Op::SendOptions: {
		const auto peer = targetPeer(0);
		const auto options = arg(1);
		if (!JS_IsObject(options)) {
			return JS_ThrowTypeError(
				ctx,
				"tg.compose.setSendOptions({ silent?, sendAs? })");
		}
		auto silentValue = JS_GetPropertyStr(ctx, options, "silent");
		const auto hasSilent = JS_IsBool(silentValue);
		const auto silent = hasSilent && (JS_ToBool(ctx, silentValue) > 0);
		JS_FreeValue(ctx, silentValue);
		auto sendAsValue = JS_GetPropertyStr(ctx, options, "sendAs");
		const auto sendAs = PeerFromMarked(ctx, sendAsValue);
		JS_FreeValue(ctx, sendAsValue);
		if (hasSilent
			&& !Permitted(
				ctx,
				Capability::AccountWrite,
				"notify",
				"tg.compose.setSendOptions({ silent })")) {
			return JS_EXCEPTION;
		} else if (!peer) {
			return JS_FALSE;
		}
		const auto chat = not_null<PeerData*>(peer);
		if (hasSilent
			&& (!chat->isBroadcast()
				|| chat->owner().notifySettings().silentPostsUnknown(chat))) {
			return ThrowTeleError(
				ctx,
				"unsupported",
				u"silent sending is a setting of channels you post in"_q);
		}
		if (sendAs) {
			auto &peers = session->sendAsPeers();
			const auto &list = peers.list({ chat });
			const auto i = ranges::find(
				list,
				*sendAs,
				[](const Main::SendAsPeer &as) { return as.peer->id; });
			if (i == end(list)) {
				return ThrowTeleError(
					ctx,
					"not-found",
					u"this chat doesn't offer sending as that peer"_q);
			} else if (i->premiumRequired && !session->premium()) {
				return ThrowTeleError(
					ctx,
					"forbidden",
					u"sending as that peer needs telegram premium"_q);
			}
		}
		if (hasSilent && SilentOf(chat) != silent) {
			chat->owner().notifySettings().update(chat, {}, silent);
		}
		if (sendAs) {
			session->sendAsPeers().setChosen(chat, *sendAs);
		}
		return JS_TRUE;
	}
	case Op::InterceptPaste: {
		if (!JS_IsFunction(ctx, arg(0))) {
			return JS_ThrowTypeError(ctx, "tg.compose.interceptPaste(function)");
		} else if (!Permitted(
				ctx,
				Capability::InterceptDrop,
				{},
				"tg.compose.interceptPaste")) {
			return JS_EXCEPTION;
		}
		Track(owner);
		const auto id = NextId();
		Interceptors().push_back({
			.id = id,
			.owner = owner,
			.instance = base::make_weak(raw),
			.session = session,
			.kept = KeepFunction(owner, arg(0)),
		});
		return JS_NewInt32(ctx, id);
	}
	case Op::Answer: {
		const auto callId = idArg(0);
		const auto i = Answers().find(callId);
		if (i != end(Answers()) && i->second.owner == owner) {
			const auto verdict = VerdictFrom(ctx, arg(1));
			crl::on_main([=] {
				FinishAnswer(callId, verdict);
			});
		}
		return JS_UNDEFINED;
	}
	}
	return JS_UNDEFINED;
}

constexpr auto kTypings = std::string_view(R"TS(
declare module 'tele' {
  export interface BannerButton {
    text: string
    onClick(): unknown
  }

  export interface BannerOptions {
    place: 'chat' | 'chats'
    chat?: InputPeerLike
    text: string
    icon?: string
    buttons?: BannerButton[]
    closable?: boolean
    onClose?(): unknown
  }

  export interface MessageSelection {
    chatId: bigint
    ids: number[]
  }

  export interface Ui {
    banner(options: BannerOptions): Disposer
    selection(): MessageSelection | null
    onSelectionChanged(callback: (selection: MessageSelection | null) => unknown): Disposer
  }

  export interface AppFocus {
    readonly focused: boolean
    onChange(callback: (focused: boolean) => unknown): Disposer
  }

  export interface App {
    readonly focus: AppFocus
  }

  export interface ComposeState {
    chatId: bigint
    topicId: number | null
    sublistPeerId: bigint | null
    replyTo: { chatId: bigint, messageId: number } | null
    editing: number | null
    silent: boolean
    scheduled: boolean
    sendAs: bigint | null
    attached: number
  }

  export interface AttachFile {
    name: string
    bytes: Uint8Array | ArrayBuffer
  }

  export interface PasteInfo {
    chatId: bigint
    kind: 'text' | 'image' | 'files'
    text: string
    files: { name: string, path: string, size: number }[]
  }

  export type PasteVerdict = 'keep' | 'drop' | { text: string } | { files: AttachFile[] }

  export type PasteInterceptor = (
    paste: PasteInfo,
  ) => PasteVerdict | null | void | Promise<PasteVerdict | null | void>

  export interface Compose {
    state(peer?: InputPeerLike): Promise<ComposeState | null>
    onStateChange(callback: (state: ComposeState) => unknown): Disposer
    setReply(messageId: number | null, peer?: InputPeerLike): Promise<boolean>
    attach(files: AttachFile[], peer?: InputPeerLike): Promise<boolean>
    setSendOptions(
      options: { silent?: boolean, sendAs?: InputPeerLike },
      peer?: InputPeerLike,
    ): Promise<boolean>
    interceptPaste(interceptor: PasteInterceptor): Disposer
  }
}
)TS");

} // namespace

void AddChatUiNatives(JSContext *ctx, JSValueConst natives) {
	AddNatives(ctx, natives, {
		{ "chatuiBanner", NativeChatUi, 3, int(Op::Banner) },
		{ "chatuiBannerRemove", NativeChatUi, 1, int(Op::BannerRemove) },
		{ "chatuiSelection", NativeChatUi, 0, int(Op::Selection) },
		{ "chatuiOnSelection", NativeChatUi, 1, int(Op::OnSelection) },
		{ "chatuiFocused", NativeChatUi, 0, int(Op::Focused) },
		{ "chatuiOnFocus", NativeChatUi, 1, int(Op::OnFocus) },
		{ "chatuiOnComposeState", NativeChatUi, 1, int(Op::OnComposeState) },
		{ "chatuiOff", NativeChatUi, 1, int(Op::Off) },
		{ "chatuiComposeState", NativeChatUi, 1, int(Op::ComposeState) },
		{ "chatuiSetReply", NativeChatUi, 2, int(Op::SetReply) },
		{ "chatuiAttach", NativeChatUi, 2, int(Op::Attach) },
		{ "chatuiSendOptions", NativeChatUi, 2, int(Op::SendOptions) },
		{ "chatuiInterceptPaste", NativeChatUi, 1, int(Op::InterceptPaste) },
		{ "chatuiAnswer", NativeChatUi, 2, int(Op::Answer) },
	});
}

std::string_view ChatUiTypings() {
	return kTypings;
}

std::unique_ptr<Ui::RpWidget> MakeChatBanners(
		not_null<QWidget*> parent,
		not_null<PeerData*> peer,
		Fn<void()> relayout) {
	auto result = std::make_unique<ChatBanners>(
		parent,
		peer,
		std::move(relayout));
	result->show();
	return result;
}

void ReportSelection(
		not_null<Ui::RpWidget*> source,
		not_null<Main::Session*> session,
		PeerData *peer,
		const std::vector<FullMsgId> &ids) {
	const auto chat = peer
		? peer->id
		: ids.empty()
		? PeerId()
		: ids.front().peer;
	auto list = std::vector<MsgId>();
	if (chat && !Secret::IsSecretPeerId(chat)) {
		for (const auto &id : ids) {
			if (id.peer == chat) {
				list.push_back(id.msg);
			}
		}
		ranges::sort(list);
		list.erase(ranges::unique(list), end(list));
	}
	auto &entries = Selections();
	const auto i = ranges::find(entries, source, &SelectionEntry::source);
	if (list.empty()) {
		if (i == end(entries)) {
			return;
		}
		entries.erase(i);
	} else if (i != end(entries) && i->peer == chat && i->ids == list) {
		return;
	} else {
		if (i != end(entries)) {
			entries.erase(i);
		}
		entries.push_back({
			.source = source,
			.session = session,
			.peer = chat,
			.ids = std::move(list),
		});
		if (WatchedSources().emplace(source).second) {
			source->lifetime().add([=] {
				WatchedSources().remove(source);
				auto &remaining = Selections();
				const auto j = ranges::find(
					remaining,
					source,
					&SelectionEntry::source);
				if (j != end(remaining)) {
					remaining.erase(j);
					SelectionChanges().fire_copy(session);
				}
			});
		}
	}
	SelectionChanges().fire_copy(session);
}

void TrackComposeSurface(
		not_null<Ui::RpWidget*> owner,
		not_null<Main::Session*> session,
		ComposeSurface surface) {
	auto changes = std::move(surface.changes);
	Surfaces().push_back(std::make_unique<Surface>(Surface{
		.owner = owner,
		.session = session,
		.data = std::move(surface),
	}));
	const auto raw = Surfaces().back().get();
	owner->lifetime().add([=] {
		auto &surfaces = Surfaces();
		surfaces.erase(ranges::remove_if(surfaces, [&](const auto &entry) {
			return (entry.get() == raw);
		}), end(surfaces));
	});
	rpl::merge(
		std::move(changes),
		session->sendAsPeers().updated() | rpl::to_empty,
		session->changes().peerUpdates(
			Data::PeerUpdate::Flag::Notifications
		) | rpl::to_empty
	) | rpl::on_next([=] {
		CheckSurface(raw);
	}, owner->lifetime());
}

void ComposeSurfaceChanged(not_null<Ui::RpWidget*> owner) {
	for (const auto &surface : Surfaces()) {
		if (surface->owner == owner) {
			CheckSurface(surface.get());
		}
	}
}

Data::Thread *ComposeThreadOf(not_null<QWidget*> field) {
	for (const auto &surface : Surfaces()) {
		if (surface->data.thread && surface->owner->isAncestorOf(field)) {
			return surface->data.thread();
		}
	}
	return nullptr;
}

Ui::InputField::MimeDataHook WithPasteInterceptor(
		not_null<Ui::InputField*> field,
		Fn<PeerData*()> peer,
		Ui::InputField::MimeDataHook hook) {
	const auto weak = QPointer<Ui::InputField>(field.get());
	return [=](
			not_null<const QMimeData*> data,
			Ui::InputField::MimeAction action) {
		const auto current = (action == Ui::InputField::MimeAction::Insert
			&& !ReplayingPaste
			&& peer)
			? peer()
			: nullptr;
		if (current
			&& !Secret::IsSecretPeer(current)
			&& InterceptsPaste(&current->session())) {
			const auto session = &current->session();
			const auto peerId = current->id;
			auto run = std::make_shared<PasteRun>(PasteRun{
				.data = PasteDataOf(peerId, data),
			});
			for (const auto &entry : Interceptors()) {
				if (entry.session == session) {
					run->interceptors.push_back(entry.id);
				}
			}
			const auto copy = CopyMime(data);
			const auto sessionWeak = base::make_weak(session);
			run->done = [=](PasteVerdict verdict) {
				const auto files = (verdict.kind == PasteVerdict::Kind::Files);
				const auto now = (files || !weak) ? nullptr : peer();
				if (files || (now && now->id == peerId)) {
					ApplyPaste(weak, sessionWeak, peerId, copy, std::move(verdict));
				}
			};
			crl::on_main([=] {
				AskFrom(run, 0);
			});
			return true;
		}
		return hook ? hook(data, action) : false;
	};
}

} // namespace Tele::Scripting
