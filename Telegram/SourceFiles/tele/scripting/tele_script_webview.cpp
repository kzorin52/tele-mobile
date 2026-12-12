#include "tele/scripting/tele_script_webview.h"

#include "base/event_filter.h"
#include "base/invoke_queued.h"
#include "base/qt_signal_producer.h"
#include "core/shortcuts.h"
#include "main/main_session.h"
#include "mainwindow.h"
#include "storage/storage_account.h"
#include "tele/scripting/tele_script_instance.h"
#include "tele/scripting/tele_script_native.h"
#include "ui/chat/attach/attach_bot_webview.h"
#include "ui/style/style_core.h"
#include "ui/style/style_core_scale.h"
#include "ui/ui_utility.h"
#include "ui/webview_helpers.h"
#include "ui/widgets/separate_panel.h"
#include "webview/webview_common.h"
#include "webview/webview_data_stream_memory.h"
#include "webview/webview_embed.h"
#include "webview/webview_interface.h"
#include "window/window_session_controller.h"
#include "styles/palette.h"

#include <QtCore/QCryptographicHash>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <QtCore/QUrl>
#include <QtGui/QGuiApplication>
#include <QtGui/QKeyEvent>
#include <QtGui/QScreen>
#include <QtGui/QWindow>
#include <QtWidgets/QApplication>

#include <cmath>

namespace Tele::Scripting {
namespace {

constexpr auto kPrefix = std::string_view("tele-script/");
constexpr auto kPage = std::string_view("index.html");
constexpr auto kPanelName = "TeleMtpPanel";
constexpr auto kMinSize = 120;
constexpr auto kMaxSize = 4096;
constexpr auto kDefaultWidth = 480;
constexpr auto kDefaultHeight = 600;
constexpr auto kWhere = "tg.ui.webview";

constexpr auto kBridge = R"js((() => {
const lock = (name) => {
	try {
		Object.defineProperty(window, name, {
			value: undefined,
			configurable: false,
			writable: false,
		});
	} catch (error) {
	}
};
if (__TELE_RESTRICTED__) {
	for (const name of ['RTCPeerConnection', 'webkitRTCPeerConnection', 'RTCDataChannel']) {
		lock(name);
	}
}
if (window !== window.top || window.tele) {
	return;
}
let theme = __TELE_THEME__;
let handler = null;
let pending = [];
const report = (error) => {
	setTimeout(() => {
		throw error;
	});
};
const run = (callback, data) => {
	try {
		callback(data);
	} catch (error) {
		report(error);
	}
};
const apply = () => {
	const root = document.documentElement;
	if (!root) {
		return false;
	}
	for (const name of Object.keys(theme)) {
		root.style.setProperty(name, theme[name]);
	}
	return true;
};
if (!apply()) {
	const observer = new MutationObserver(() => {
		if (apply()) {
			observer.disconnect();
		}
	});
	observer.observe(document, { childList: true });
}
const hidden = (name, value) => {
	Object.defineProperty(window, name, { value });
};
hidden('__teleTheme', (value) => {
	theme = value;
	apply();
});
hidden('__teleDeliver', (text) => {
	const data = JSON.parse(text);
	if (handler) {
		run(handler, data);
	} else if (pending.length < 1000) {
		pending.push(data);
	}
	try {
		window.dispatchEvent(new CustomEvent('tele-message', { detail: data }));
	} catch (error) {
		report(error);
	}
});
const tele = {};
Object.defineProperties(tele, {
	postMessage: {
		enumerable: true,
		value: (data) => {
			const text = JSON.stringify(data);
			if (typeof text !== 'string') {
				throw new TypeError('tele.postMessage needs JSON-serializable data');
			}
			window.external.invoke(text);
		},
	},
	onMessage: {
		enumerable: true,
		get: () => handler,
		set: (value) => {
			handler = (typeof value === 'function') ? value : null;
			if (handler) {
				const list = pending;
				pending = [];
				for (const data of list) {
					run(handler, data);
				}
			}
		},
	},
});
hidden('tele', Object.seal(tele));
})();)js";

struct Options {
	QString title;
	QByteArray html;
	QString url;
	QSize size;
	bool resizable = true;
};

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

[[nodiscard]] QString Css(const style::color &color) {
	const auto value = color->c;
	if (value.alpha() == 255) {
		return value.name(QColor::HexRgb);
	}
	return u"rgba(%1,%2,%3,%4)"_q
		.arg(value.red())
		.arg(value.green())
		.arg(value.blue())
		.arg(value.alpha() / 255.);
}

[[nodiscard]] QByteArray ThemeJson() {
	return QJsonDocument(QJsonObject{
		{ u"--tele-bg"_q, Css(st::windowBg) },
		{ u"--tele-text"_q, Css(st::windowFg) },
		{ u"--tele-accent"_q, Css(st::activeButtonBg) },
		{ u"--tele-secondary-bg"_q, Css(st::windowBgOver) },
		{ u"--tele-hint"_q, Css(st::windowSubTextFg) },
		{ u"--tele-link"_q, Css(st::windowActiveTextFg) },
	}).toJson(QJsonDocument::Compact);
}

[[nodiscard]] QByteArray BridgeScript(bool restricted) {
	auto result = QByteArray(kBridge);
	result.replace("__TELE_RESTRICTED__", restricted ? "true" : "false");
	result.replace("__TELE_THEME__", ThemeJson());
	return result;
}

[[nodiscard]] QByteArray PolicyFor(const Permissions &permissions) {
	auto sources = QByteArray();
	for (const auto &grant : permissions.grants()) {
		if (grant.capability != Capability::Fetch) {
			continue;
		} else if (grant.scope.empty()) {
			sources += " https: http: wss: ws:";
			continue;
		}
		const auto host = QByteArray::fromStdString(grant.scope);
		for (const auto scheme : { "https://", "http://", "wss://", "ws://" }) {
			sources += ' ' + QByteArray(scheme) + host;
			sources += ' ' + QByteArray(scheme) + "*." + host;
		}
	}
	return "default-src 'self' data: blob: 'unsafe-inline' 'unsafe-eval'"
		+ sources
		+ "; base-uri 'self'; form-action 'none'";
}

[[nodiscard]] QByteArray WithPolicy(
		QByteArray html,
		const QByteArray &policy) {
	const auto head = QByteArray("<meta http-equiv=\"x-dns-prefetch-control\" "
		"content=\"off\"><meta http-equiv=\"Content-Security-Policy\" "
		"content=\"")
		+ Ui::EscapeForAttribute(policy)
		+ "\">";
	auto start = 0;
	if (html.startsWith("\xEF\xBB\xBF")) {
		start = 3;
	}
	while (start < html.size() && QChar::isSpace(uint(uchar(html[start])))) {
		++start;
	}
	auto position = 0;
	if (html.mid(start, 9).toLower() == "<!doctype") {
		const auto end = html.indexOf('>', start);
		if (end >= 0) {
			position = end + 1;
		}
	}
	html.insert(position, head);
	return html;
}

[[nodiscard]] Webview::StorageId StorageFor(not_null<Instance*> instance) {
	const auto key = QCryptographicHash::hash(
		(u"tele-script-webview:"_q + ScriptId(instance)).toUtf8(),
		QCryptographicHash::Md5);
	auto result = ScriptSession(instance)->local().resolveStorageIdOther();
	result.path += u"-scripts/"_q + QString::fromLatin1(key.toHex());
	result.token = key;
	return result;
}

void PlaceOver(
		not_null<Ui::SeparatePanel*> panel,
		not_null<QWidget*> parent) {
	if (!parent->isVisible() || parent->isMinimized()) {
		return;
	}
	const auto screen = parent->screen();
	const auto available = screen ? screen->availableGeometry() : QRect();
	auto rect = panel->geometry();
	rect.moveCenter(parent->geometry().center());
	if (!available.isEmpty()) {
		rect.moveLeft(std::max(
			available.left(),
			std::min(
				rect.left(),
				available.left() + available.width() - rect.width())));
		rect.moveTop(std::max(
			available.top(),
			std::min(
				rect.top(),
				available.top() + available.height() - rect.height())));
	}
	Ui::SetGeometryAndScreen(panel, rect);
}

void ClosedByUser(base::weak_ptr<Instance> weak, int id);

class Panel final : public base::has_weak_ptr {
public:
	Panel(
		not_null<Instance*> instance,
		not_null<Window::SessionController*> window,
		int id,
		int handler,
		Options options);
	~Panel();

	[[nodiscard]] bool valid() const;
	[[nodiscard]] int handler() const;
	void post(QByteArray json);
	void setTitle(const QString &title);

private:
	void createPanel(not_null<QWidget*> parent, const Options &options);
	bool createWebview(not_null<Instance*> instance, Options options);
	void activate();
	void loaded();
	void deliver(const QByteArray &json);
	void updateTheme();
	void closed();

	const base::weak_ptr<Instance> _instance;
	const int _id = 0;
	const int _handler = 0;
	rpl::variable<QString> _title;
	std::unique_ptr<Ui::SeparatePanel> _panel;
	Ui::RpWidget *_container = nullptr;
	std::unique_ptr<Webview::Window> _webview;
	std::vector<QByteArray> _queue;
	bool _loaded = false;
	bool _closing = false;

};

struct Panels {
	explicit Panels(not_null<Instance*> instance);
	~Panels();

	const not_null<Instance*> instance;
	base::flat_map<int, std::unique_ptr<Panel>> list;
	int next = 0;
};

[[nodiscard]] base::flat_map<not_null<Instance*>, not_null<Panels*>> &All() {
	static auto result = base::flat_map<
		not_null<Instance*>,
		not_null<Panels*>>();
	return result;
}

Panels::Panels(not_null<Instance*> instance) : instance(instance) {
	All().emplace(instance, this);
}

Panels::~Panels() {
	All().remove(instance);
}

[[nodiscard]] Panels *FindPanels(not_null<Instance*> instance) {
	const auto i = All().find(instance);
	return (i != end(All())) ? i->second.get() : nullptr;
}

[[nodiscard]] not_null<Panels*> PanelsFor(not_null<Instance*> instance) {
	if (const auto found = FindPanels(instance)) {
		return found;
	}
	return ScriptLifetime(instance).make_state<Panels>(instance);
}

[[nodiscard]] Panel *FindPanel(not_null<Instance*> instance, int id) {
	const auto panels = FindPanels(instance);
	if (!panels) {
		return nullptr;
	}
	const auto i = panels->list.find(id);
	return (i != end(panels->list)) ? i->second.get() : nullptr;
}

[[nodiscard]] std::unique_ptr<Panel> TakePanel(
		not_null<Instance*> instance,
		int id) {
	const auto panels = FindPanels(instance);
	if (!panels) {
		return nullptr;
	}
	const auto i = panels->list.find(id);
	if (i == end(panels->list)) {
		return nullptr;
	}
	auto result = std::move(i->second);
	panels->list.erase(i);
	return result;
}

void ClosedByUser(base::weak_ptr<Instance> weak, int id) {
	const auto strong = weak.get();
	if (!strong) {
		return;
	}
	auto panel = TakePanel(strong, id);
	if (!panel) {
		return;
	}
	const auto handler = panel->handler();
	panel = nullptr;
	CallKept(weak, handler, [](JSContext *ctx) {
		auto result = JS_NewObject(ctx);
		JS_SetPropertyStr(ctx, result, "type", JS_NewString(ctx, "close"));
		return result;
	}, QString::fromLatin1(kWhere));
	ForgetKept(weak, handler);
}

Panel::Panel(
	not_null<Instance*> instance,
	not_null<Window::SessionController*> window,
	int id,
	int handler,
	Options options)
: _instance(base::make_weak(instance))
, _id(id)
, _handler(handler)
, _title(options.title)
, _panel(std::make_unique<Ui::SeparatePanel>()) {
	createPanel(window->widget(), options);
	if (createWebview(instance, std::move(options))) {
		activate();
	}
}

Panel::~Panel() {
	if (_panel) {
		_panel->hide();
	}
	base::take(_webview);
	_container = nullptr;
	base::take(_panel);
}

bool Panel::valid() const {
	return (_webview != nullptr);
}

int Panel::handler() const {
	return _handler;
}

void Panel::createPanel(not_null<QWidget*> parent, const Options &options) {
	const auto panel = _panel.get();
	panel->setObjectName(QString::fromLatin1(kPanelName));
	panel->setWindowFlag(Qt::WindowStaysOnTopHint, false);
	panel->setWindowTitle(_title.current());
	panel->setTitle(_title.value());
	Shortcuts::Listen(panel);
	base::install_event_filter(panel, [](not_null<QEvent*> e) {
		return (e->type() == QEvent::KeyPress
			&& static_cast<QKeyEvent*>(e.get())->key() == Qt::Key_Escape)
			? base::EventFilterResult::Cancel
			: base::EventFilterResult::Continue;
	});
	panel->closeRequests(
	) | rpl::on_next([=] {
		closed();
	}, panel->lifetime());

	panel->setInnerSize(options.size, options.resizable);
	if (options.resizable) {
		const auto frame = panel->size() - panel->innerGeometry().size();
		panel->setMinimumSize(QSize(
			style::ConvertScale(kMinSize),
			style::ConvertScale(kMinSize)) + frame);
	}
	PlaceOver(panel, parent);

	auto container = base::make_unique_q<Ui::RpWidget>(panel);
	_container = container.get();
	panel->showInner(std::move(container));
}

bool Panel::createWebview(not_null<Instance*> instance, Options options) {
	const auto remote = !options.url.isEmpty();
	const auto permissions = instance->permissions();
	_webview = std::make_unique<Webview::Window>(
		_container,
		Webview::WindowConfig{
			.opaqueBg = st::windowBg->c,
			.storageId = StorageFor(instance),
			.safe = true,
		});
	const auto raw = _webview.get();
	const auto widget = raw->widget();
	if (!widget) {
		_webview = nullptr;
		return false;
	}
	widget->show();
	_container->sizeValue(
	) | rpl::on_next([=](QSize size) {
		if (const auto widget = raw->widget()) {
			widget->setGeometry(QRect(QPoint(), size));
		}
	}, _container->lifetime());
	base::qt_signal_producer(
		qApp,
		&QGuiApplication::focusWindowChanged
	) | rpl::filter([=](QWindow *focused) {
		const auto handle = _panel->windowHandle();
		const auto widget = raw->widget();
		return widget
			&& !widget->isHidden()
			&& handle
			&& (focused == handle);
	}) | rpl::on_next([=] {
		raw->focus();
	}, raw->lifetime());
	QObject::connect(widget, &QObject::destroyed, [=] {
		if (_webview) {
			closed();
		}
	});

	raw->setNavigationPolicyHandler([=](const QString &uri, bool newWindow) {
		if (newWindow) {
			return false;
		}
		const auto url = QUrl(uri);
		const auto scheme = url.scheme().toLower();
		const auto host = url.host().toLower();
		if (remote) {
			return (scheme == u"https"_q)
				&& !host.isEmpty()
				&& permissions.allows(Capability::Fetch, host.toStdString());
		}
		return (scheme == u"http"_q && host == u"desktop-app-resource"_q)
			|| (scheme == u"http"_q && host == u"127.0.0.1"_q)
			|| (scheme == u"desktopappresource"_q)
			|| (scheme == u"about"_q)
			|| (scheme == u"data"_q)
			|| (scheme == u"blob"_q);
	});
	raw->setNavigationDoneHandler([=](bool) {
		crl::on_main(this, [=] {
			loaded();
		});
	});
	raw->setMessageHandler([=](std::string text) {
		crl::on_main(this, [=, text = std::move(text)] {
			CallKept(_instance, _handler, [=](JSContext *ctx) {
				auto result = JS_NewObject(ctx);
				JS_SetPropertyStr(
					ctx,
					result,
					"type",
					JS_NewString(ctx, "message"));
				JS_SetPropertyStr(
					ctx,
					result,
					"text",
					JS_NewStringLen(ctx, text.data(), text.size()));
				return result;
			}, QString::fromLatin1(kWhere));
		});
	});
	if (!remote) {
		const auto page = WithPolicy(
			std::move(options.html),
			PolicyFor(permissions));
		raw->setDataRequestHandler([=](Webview::DataRequest request) {
			auto id = std::string_view(request.id);
			if (const auto cut = id.find_first_of("?#"); cut != id.npos) {
				id = id.substr(0, cut);
			}
			if (!id.starts_with(kPrefix)
				|| id.substr(kPrefix.size()) != kPage) {
				return Webview::DataResult::Failed;
			}
			request.done({
				.stream = std::make_unique<Webview::DataStreamFromMemory>(
					page,
					"text/html; charset=utf-8"),
			});
			return Webview::DataResult::Done;
		});
	}
	style::PaletteChanged(
	) | rpl::on_next([=] {
		updateTheme();
	}, raw->lifetime());

	raw->init(BridgeScript(!remote));
	if (remote) {
		raw->navigate(options.url);
	} else {
		raw->navigateToData(QString::fromLatin1(
			kPrefix.data(),
			kPrefix.size()) + QString::fromLatin1(kPage.data(), kPage.size()));
	}
	return true;
}

void Panel::activate() {
	const auto state = _panel->windowState();
	if (state & Qt::WindowMinimized) {
		_panel->setWindowState(state & ~Qt::WindowMinimized);
	}
	_panel->showAndActivate();
	if (const auto widget = _webview ? _webview->widget() : nullptr) {
		InvokeQueued(widget, [=] {
			if (_webview && widget->isVisible()) {
				_webview->focus();
			}
		});
	}
}

void Panel::loaded() {
	if (!_webview) {
		return;
	}
	updateTheme();
	if (_loaded) {
		return;
	}
	_loaded = true;
	for (const auto &json : base::take(_queue)) {
		deliver(json);
	}
}

void Panel::post(QByteArray json) {
	if (!_webview) {
		return;
	} else if (!_loaded) {
		_queue.push_back(std::move(json));
		return;
	}
	deliver(json);
}

void Panel::deliver(const QByteArray &json) {
	_webview->eval("if (window.__teleDeliver) window.__teleDeliver('"
		+ Ui::EscapeForScriptString(json)
		+ "');");
}

void Panel::setTitle(const QString &title) {
	_title = title;
	if (_panel) {
		_panel->setWindowTitle(title);
	}
}

void Panel::updateTheme() {
	if (!_webview) {
		return;
	}
	_webview->eval("if (window.__teleTheme) window.__teleTheme("
		+ ThemeJson()
		+ ");");
}

void Panel::closed() {
	if (_closing) {
		return;
	}
	_closing = true;
	crl::on_main(this, [=] {
		ClosedByUser(_instance, _id);
	});
}

[[nodiscard]] std::optional<int> SizeProperty(
		JSContext *ctx,
		JSValueConst options,
		const char *name,
		int fallback) {
	auto value = JS_GetPropertyStr(ctx, options, name);
	const auto missing = JS_IsUndefined(value);
	JS_FreeValue(ctx, value);
	if (missing) {
		return fallback;
	}
	const auto number = NumberProperty(ctx, options, name);
	if (!number
		|| !std::isfinite(*number)
		|| *number < kMinSize
		|| *number > kMaxSize) {
		return std::nullopt;
	}
	return int(std::round(*number));
}

JSValue Open(JSContext *ctx, int argc, JSValueConst *argv) {
	if (argc < 2 || !JS_IsObject(argv[0]) || !JS_IsFunction(ctx, argv[1])) {
		return JS_ThrowTypeError(
			ctx,
			"tg.ui.webview needs { title, html | url }");
	}
	const auto options = argv[0];
	auto parsed = Options{
		.title = StringProperty(ctx, options, "title"),
		.html = StringProperty(ctx, options, "html").toUtf8(),
		.url = StringProperty(ctx, options, "url"),
	};
	const auto width = SizeProperty(ctx, options, "width", kDefaultWidth);
	const auto height = SizeProperty(ctx, options, "height", kDefaultHeight);
	if (parsed.title.isEmpty()) {
		return JS_ThrowTypeError(ctx, "tg.ui.webview needs a title");
	} else if (!width || !height) {
		return JS_ThrowTypeError(
			ctx,
			"tg.ui.webview: width and height are numbers from %d to %d",
			kMinSize,
			kMaxSize);
	}
	parsed.size = QSize(
		style::ConvertScale(*width),
		style::ConvertScale(*height));
	auto resizable = JS_GetPropertyStr(ctx, options, "resizable");
	parsed.resizable = JS_IsUndefined(resizable)
		|| (JS_ToBool(ctx, resizable) > 0);
	JS_FreeValue(ctx, resizable);

	auto instance = (Instance*)nullptr;
	if (!parsed.url.isEmpty()) {
		const auto url = QUrl(parsed.url, QUrl::StrictMode);
		const auto host = url.host().toLower();
		if (!url.isValid()
			|| url.scheme().toLower() != u"https"_q
			|| host.isEmpty()) {
			return JS_ThrowTypeError(
				ctx,
				"tg.ui.webview only takes https urls");
		}
		instance = Permitted(
			ctx,
			Capability::Fetch,
			host.toStdString(),
			kWhere);
		if (!instance) {
			return JS_EXCEPTION;
		}
	} else {
		instance = Instance::From(ctx);
		if (!instance) {
			return JS_ThrowInternalError(ctx, "the script was stopped");
		}
	}
	const auto available = Webview::Availability();
	if (available.error != Webview::Available::Error::None) {
		return ThrowTeleError(
			ctx,
			"unsupported",
			u"tg.ui.webview: "_q
				+ Ui::BotWebView::ErrorText(available).text);
	}
	const auto window = WindowOf(ScriptSession(instance));
	if (!window) {
		return ThrowTeleError(
			ctx,
			"unsupported",
			u"tg.ui.webview: this account has no window"_q);
	}
	const auto panels = PanelsFor(instance);
	const auto id = ++panels->next;
	const auto handler = KeepFunction(instance, argv[1]);
	auto panel = std::make_unique<Panel>(
		instance,
		window,
		id,
		handler,
		std::move(parsed));
	if (!panel->valid()) {
		panel = nullptr;
		ForgetKept(base::make_weak(instance), handler);
		return ThrowTeleError(
			ctx,
			"unsupported",
			u"tg.ui.webview: could not start the webview"_q);
	}
	panels->list.emplace(id, std::move(panel));
	return JS_NewInt32(ctx, id);
}

JSValue NativeWebview(
		JSContext *ctx,
		JSValueConst thisValue,
		int argc,
		JSValueConst *argv,
		int magic) {
	if (magic == 0) {
		return Open(ctx, argc, argv);
	}
	const auto instance = Instance::From(ctx);
	if (!instance) {
		return JS_ThrowInternalError(ctx, "the script was stopped");
	}
	auto id = 0;
	if (argc < 1 || JS_ToInt32(ctx, &id, argv[0]) < 0) {
		return JS_EXCEPTION;
	}
	switch (magic) {
	case 1: {
		if (argc < 2 || !JS_IsString(argv[1])) {
			return JS_ThrowTypeError(
				ctx,
				"WebviewPanel.postMessage needs JSON-serializable data");
		}
		if (const auto panel = FindPanel(instance, id)) {
			panel->post(QByteArray::fromStdString(ToStd(ctx, argv[1])));
		}
		return JS_UNDEFINED;
	}
	case 2: {
		if (argc < 2 || !JS_IsString(argv[1])) {
			return JS_ThrowTypeError(
				ctx,
				"WebviewPanel.setTitle needs a string");
		}
		if (const auto panel = FindPanel(instance, id)) {
			panel->setTitle(FromStd(ToStd(ctx, argv[1])));
		}
		return JS_UNDEFINED;
	}
	case 3: {
		if (auto panel = TakePanel(instance, id)) {
			const auto handler = panel->handler();
			panel = nullptr;
			ForgetKept(base::make_weak(instance), handler);
		}
		return JS_UNDEFINED;
	}
	}
	return JS_UNDEFINED;
}

} // namespace

void AddWebviewNatives(JSContext *ctx, JSValueConst natives) {
	AddNatives(ctx, natives, {
		{ "webviewOpen", NativeWebview, 2, 0 },
		{ "webviewPost", NativeWebview, 2, 1 },
		{ "webviewTitle", NativeWebview, 2, 2 },
		{ "webviewClose", NativeWebview, 1, 3 },
	});
}

std::string_view WebviewTypings() {
	return R"ts(
declare module 'tele' {
  export interface WebviewCommonOptions {
    title: string
    width?: number
    height?: number
    resizable?: boolean
  }

  export type WebviewOptions = WebviewCommonOptions & (
    | { html: string, url?: undefined }
    | { url: string, html?: undefined }
  )

  export interface WebviewPanel {
    postMessage(data: unknown): void
    onMessage<T = unknown>(callback: (data: T) => unknown): Disposer
    setTitle(text: string): void
    close(): void
    onClose(callback: () => unknown): Disposer
    readonly closed: boolean
  }

  export interface Ui {
    webview(options: WebviewOptions): WebviewPanel
  }
}
)ts";
}

} // namespace Tele::Scripting
