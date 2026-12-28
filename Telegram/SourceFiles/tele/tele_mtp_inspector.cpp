#include "tele/tele_mtp_inspector.h"

#include "base/platform/base_platform_info.h"
#include "base/invoke_queued.h"
#include "base/qt_signal_producer.h"
#include "core/file_utilities.h"
#include "core/shortcuts.h"
#include "data/data_peer.h"
#include "dialogs/dialogs_key.h"
#include "history/history.h"
#include "history/history_item.h"
#include "lang/lang_keys.h"
#include "main/main_session.h"
#include "main/session/session_show.h"
#include "storage/storage_account.h"
#include "tele/tele_debug_logs.h"
#include "tele/tele_lowercase.h"
#include "tele/tele_mtp_log.h"
#include "tele/tele_options.h"
#include "tele/tele_translations.h"
#include "tele/tele_view_tl.h"
#include "ui/boxes/confirm_box.h"
#include "ui/chat/attach/attach_bot_webview.h"
#include "ui/ui_utility.h"
#include "ui/webview_helpers.h"
#include "ui/widgets/separate_panel.h"
#include "webview/webview_data_stream_memory.h"
#include "webview/webview_embed.h"
#include "webview/webview_interface.h"
#include "window/themes/window_theme.h"
#include "styles/palette.h"
#include "styles/style_menu_icons.h"

#include <QtCore/QFile>
#include <QtCore/QJsonArray>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <QtCore/QUrl>
#include <QtGui/QClipboard>
#include <QtWidgets/QApplication>
#include <QtGui/QDesktopServices>
#include <QtGui/QGuiApplication>
#include <QtGui/QScreen>
#include <QtGui/QWindow>

#include <charconv>

namespace Tele {
namespace {

constexpr auto kPrefix = std::string_view("tele-mtp/");
constexpr auto kSchemaPrefix = "https://schema.jppgr.am/";
constexpr auto kJson = "application/json; charset=utf-8";
constexpr auto kPanelName = "TeleMtpPanel";

[[nodiscard]] QByteArray Page(const QString &query) {
	auto result = MtpWebviewResource(u"mtp_inspector.html"_q);
	result.replace(
		"__TELE_STYLES__",
		Ui::EscapeForAttribute(MtpWebviewStyles()));
	result.replace("__TELE_LOWER__", LowercaseStrings() ? "1" : "0");
	result.replace("__TELE_QUERY__", Ui::EscapeForAttribute(query.toUtf8()));
	return result;
}

void OpenLogsFolder() {
	QDesktopServices::openUrl(QUrl::fromLocalFile(DebugLogsFolder()));
}

[[nodiscard]] BareId BarePeerId(PeerId id) {
	return peerIsUser(id)
		? peerToUser(id).bare
		: peerIsChat(id)
		? peerToChat(id).bare
		: peerToChannel(id).bare;
}

[[nodiscard]] bool IsSchemaUrl(const QString &url) {
	return url.startsWith(QString::fromLatin1(kSchemaPrefix));
}

class Inspector final {
public:
	Inspector(not_null<Main::Session*> session, const QString &query);
	~Inspector();

	[[nodiscard]] bool valid() const;
	void activate();
	void setQuery(const QString &query);

private:
	void createPanel();
	[[nodiscard]] bool createWebview(const Webview::StorageId &storageId);
	void handle(const QJsonObject &message);
	void notify(const QString &method, const QJsonObject &argument);
	void openSchema(const QJsonObject &message);
	[[nodiscard]] Webview::DataResult serve(Webview::DataRequest request);
	void updateStyles();

	const not_null<Main::Session*> _session;
	MtpLog _log;
	QString _query;
	std::unique_ptr<Ui::SeparatePanel> _panel;
	Ui::RpWidget *_container = nullptr;
	std::unique_ptr<Webview::Window> _webview;
	rpl::lifetime _lifetime;

};

std::unique_ptr<Inspector> Instance;

[[nodiscard]] QWidget *ActivePanel() {
	const auto window = QApplication::activeWindow();
	const auto name = QString::fromLatin1(kPanelName);
	return (window && window->objectName() == name) ? window : nullptr;
}

void RequestClose(not_null<Inspector*> inspector) {
	crl::on_main([=] {
		if (Instance.get() == inspector) {
			Instance = nullptr;
		}
	});
}

Inspector::Inspector(not_null<Main::Session*> session, const QString &query)
: _session(session)
, _query(query) {
	createPanel();
	if (!createWebview(session->local().resolveStorageIdOther())) {
		return;
	}
	_log.updates() | rpl::on_next([=] {
		if (_webview) {
			_webview->eval("if (window.MtpInspector) MtpInspector.updated();");
		}
	}, _lifetime);
	DebugLogsCleared() | rpl::on_next([=] {
		_log.reset();
		_log.refresh();
		notify(u"cleared"_q, {});
	}, _lifetime);
	_log.refresh();
}

Inspector::~Inspector() {
	if (_panel) {
		_panel->hide();
	}
	base::take(_webview);
	_container = nullptr;
	base::take(_panel);
}

bool Inspector::valid() const {
	return (_webview != nullptr);
}

void Inspector::activate() {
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
	_log.refresh();
}

void Inspector::setQuery(const QString &query) {
	_query = query;
	notify(u"setQuery"_q, { { u"query"_q, query } });
}

void Inspector::createPanel() {
	_panel = CreateMtpPanel(Lower(u"MTProto inspector"_q));
	const auto panel = _panel.get();
	panel->closeRequests(
	) | rpl::on_next([=] {
		RequestClose(this);
	}, panel->lifetime());

	auto container = base::make_unique_q<Ui::RpWidget>(panel);
	_container = container.get();
	panel->showInner(std::move(container));
}

bool Inspector::createWebview(const Webview::StorageId &storageId) {
	_webview = std::make_unique<Webview::Window>(
		_container,
		Webview::WindowConfig{
			.opaqueBg = st::windowBg->c,
			.storageId = storageId,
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
			RequestClose(this);
		}
	});

	raw->setNavigationPolicyHandler([=](const QString &uri, bool newWindow) {
		const auto url = QUrl(uri);
		const auto scheme = url.scheme().toLower();
		const auto host = url.host().toLower();
		const auto external = (scheme == u"https"_q)
			|| (scheme == u"http"_q
				&& host != u"desktop-app-resource"_q
				&& host != u"127.0.0.1"_q
				&& host != u"localhost"_q);
		if (!external) {
			return true;
		} else if (IsSchemaUrl(uri)) {
			crl::on_main([=] {
				File::OpenUrl(uri);
			});
		}
		return false;
	});
	raw->setNavigationDoneHandler([](bool) {
	});
	raw->setMessageHandler([=](const QJsonDocument &message) {
		crl::on_main(_panel.get(), [=] {
			handle(message.object());
		});
	});
	raw->setDataRequestHandler([=](Webview::DataRequest request) {
		return serve(std::move(request));
	});
	style::PaletteChanged(
	) | rpl::on_next([=] {
		updateStyles();
	}, raw->lifetime());

	raw->init(R"()");
	raw->navigateToData(QString::fromLatin1(
		kPrefix.data(),
		kPrefix.size()) + u"inspector.html"_q);
	return true;
}

void Inspector::handle(const QJsonObject &message) {
	const auto event = message.value(u"event"_q).toString();
	if (event == u"copy"_q) {
		QGuiApplication::clipboard()->setText(
			message.value(u"text"_q).toString());
	} else if (event == u"open"_q) {
		const auto url = message.value(u"url"_q).toString();
		if (IsSchemaUrl(url)) {
			File::OpenUrl(url);
		}
	} else if (event == u"schema"_q) {
		openSchema(message);
	} else if (event == u"folder"_q) {
		OpenLogsFolder();
	} else if (event == u"refresh"_q) {
		_log.refresh();
	} else if (event == u"clear"_q) {
		ClearDebugLogs(crl::guard(_panel.get(), [=](QString text) {
			notify(u"flash"_q, { { u"text"_q, text } });
		}));
	} else if (event == u"close"_q) {
		RequestClose(this);
	}
}

void Inspector::openSchema(const QJsonObject &message) {
	auto path = std::vector<int>();
	for (const auto &value : message.value(u"path"_q).toArray()) {
		path.push_back(value.toInt());
	}
	const auto result = _log.serialize(
		message.value(u"id"_q).toInt(),
		path,
		message.value(u"primary"_q).toBool());
	if (!result.error.empty()) {
		notify(u"flash"_q, { { u"text"_q, Lower(
			u"Can't open it on schema.jppgr.am: %1."_q).arg(
				LowerOnly(QString::fromStdString(result.error))) } });
		return;
	}
	OpenTl(_session, QByteArray::fromStdString(result.bytes));
	if (result.padded) {
		notify(u"flash"_q, { { u"text"_q, (result.padded == 1)
			? Lower(u"The log cut one bytes value short, "
				"the missing part was filled with zeros."_q)
			: Lower(Plural(
				u"The log cut %1 bytes value short, "
				"the missing part was filled with zeros."_q,
				u"The log cut %1 bytes values short, "
				"the missing parts were filled with zeros."_q,
				result.padded)).arg(result.padded) } });
	}
}

void Inspector::notify(const QString &method, const QJsonObject &argument) {
	if (!_webview) {
		return;
	}
	_webview->eval("if (window.MtpInspector) MtpInspector."
		+ method.toUtf8()
		+ '('
		+ QJsonDocument(argument).toJson(QJsonDocument::Compact)
		+ ");");
}

Webview::DataResult Inspector::serve(Webview::DataRequest request) {
	auto id = std::string_view(request.id);
	if (const auto cut = id.find_first_of("?#"); cut != id.npos) {
		id = id.substr(0, cut);
	}
	if (!id.starts_with(kPrefix)) {
		return Webview::DataResult::Failed;
	}
	id.remove_prefix(kPrefix.size());
	const auto finish = [&](QByteArray data, std::string mime) {
		request.done({
			.stream = std::make_unique<Webview::DataStreamFromMemory>(
				std::move(data),
				std::move(mime)),
		});
		return Webview::DataResult::Done;
	};
	if (id == "inspector.html") {
		return finish(Page(_query), "text/html; charset=utf-8");
	} else if (id == "inspector.css") {
		return finish(
			MtpWebviewResource(u"mtp_inspector.css"_q),
			"text/css; charset=utf-8");
	} else if (id == "inspector.js") {
		return finish(
			MtpWebviewResource(u"mtp_inspector.js"_q),
			"text/javascript; charset=utf-8");
	} else if (id.starts_with("clear/")) {
		const auto info = CountDebugLogs();
		return finish(QJsonDocument(QJsonObject{
			{ u"files"_q, info.files },
			{ u"text"_q, info.files
				? ClearDebugLogsQuestion(info)
				: NothingToClearText(info) },
			{ u"confirm"_q, Lower(u"Clear"_q) },
			{ u"cancel"_q, Lower(u"Cancel"_q) },
		}).toJson(QJsonDocument::Compact), kJson);
	} else if (id.starts_with("list/")) {
		auto hex = id.substr(5);
		const auto dot = hex.find('.');
		hex = (dot == hex.npos) ? std::string_view() : hex.substr(dot + 1);
		hex = hex.substr(0, hex.find('.'));
		return finish(_log.listJson(QByteArray::fromHex(
			QByteArray(hex.data(), int(hex.size())))), kJson);
	} else if (id.starts_with("entry/") && id.ends_with(".json")) {
		const auto number = id.substr(6, id.size() - 11);
		auto value = 0;
		std::from_chars(number.data(), number.data() + number.size(), value);
		return finish(_log.entryJson(value), kJson);
	} else if (id.starts_with("find/")) {
		auto hex = id.substr(5);
		hex = hex.substr(0, hex.find('.'));
		return finish(_log.findJson(QByteArray::fromHex(
			QByteArray(hex.data(), int(hex.size())))), kJson);
	}
	return Webview::DataResult::Failed;
}

void Inspector::updateStyles() {
	if (!_webview) {
		return;
	}
	const auto styles = Ui::EscapeForScriptString(MtpWebviewStyles());
	_webview->eval("if (window.MtpInspector) MtpInspector.updateStyles('"
		+ styles
		+ "');");
}

void ShowUnavailable(
		std::shared_ptr<Main::SessionShow> show,
		TextWithEntities error) {
	auto text = TextWithEntities{ Lower(
		u"The MTProto inspector needs a webview, "
		"which isn't available right now."_q) };
	text.append(u"\n\n"_q).append(std::move(error));
	show->show(Ui::MakeConfirmBox({
		.text = std::move(text),
		.confirmed = [](Fn<void()> close) {
			OpenLogsFolder();
			close();
		},
		.confirmText = Lower(u"Open the logs folder"_q),
	}));
}

} // namespace

QByteArray MtpWebviewStyles() {
	static const auto map = base::flat_map<QByteArray, const style::color*>{
		{ "window-bg", &st::windowBg },
		{ "window-bg-over", &st::windowBgOver },
		{ "window-bg-ripple", &st::windowBgRipple },
		{ "window-fg", &st::windowFg },
		{ "window-sub-text-fg", &st::windowSubTextFg },
		{ "window-active-text-fg", &st::windowActiveTextFg },
		{ "window-bg-active", &st::windowBgActive },
		{ "window-fg-active", &st::windowFgActive },
		{ "filter-input-border-fg", &st::filterInputBorderFg },
		{ "filter-input-inactive-bg", &st::filterInputInactiveBg },
		{ "box-divider-bg", &st::boxDividerBg },
		{ "scroll-bar-bg", &st::scrollBarBg },
		{ "scroll-bar-bg-over", &st::scrollBarBgOver },
		{ "attention-button-fg", &st::attentionButtonFg },
	};
	return Ui::ComputeStyles(map, 100, Window::Theme::IsNightMode());
}

QByteArray MtpWebviewResource(const QString &name) {
	auto file = QFile(u":/tele/"_q + name);
	return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

std::unique_ptr<Ui::SeparatePanel> CreateMtpPanel(const QString &title) {
	auto result = std::make_unique<Ui::SeparatePanel>();
	const auto panel = result.get();
	panel->setObjectName(QString::fromLatin1(kPanelName));
	panel->setWindowFlag(Qt::WindowStaysOnTopHint, false);
	panel->setWindowTitle(title);
	panel->setTitle(rpl::single(title));
	Shortcuts::Listen(panel);

	const auto active = QApplication::activeWindow();
	const auto screen = active
		? active->screen()
		: QGuiApplication::primaryScreen();
	const auto available = screen ? screen->availableGeometry() : QRect();
	auto size = QSize(style::ConvertScale(1100), style::ConvertScale(720));
	if (!available.isEmpty()) {
		size = size.boundedTo(available.size());
	}
	panel->setInnerSize(size, true);
	if constexpr (::Platform::IsMobile()) {
		return result;
	}

	const auto frame = panel->size() - panel->innerGeometry().size();
	panel->setMinimumSize(
		QSize(style::ConvertScale(560), style::ConvertScale(400)) + frame);
	if (!available.isEmpty()) {
		const auto geometry = panel->geometry();
		const auto bounded = geometry.size().boundedTo(
			available.size()
		).expandedTo(panel->minimumSize());
		if (bounded != geometry.size()) {
			auto rect = QRect(QPoint(), bounded);
			rect.moveCenter(geometry.center());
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
			Ui::SetGeometryAndScreen(panel, rect);
		}
	}
	return result;
}

bool CloseActiveMtpPanel() {
	if (const auto panel = ActivePanel()) {
		panel->close();
		return true;
	}
	return false;
}

bool MinimizeActiveMtpPanel() {
	if (const auto panel = ActivePanel()) {
		panel->setWindowState(panel->windowState() | Qt::WindowMinimized);
		return true;
	}
	return false;
}

void ShowMtpInspector(
		std::shared_ptr<Main::SessionShow> show,
		const QString &query) {
	if (Instance) {
		if (!query.isEmpty()) {
			Instance->setQuery(query);
		}
		Instance->activate();
		return;
	}
	const auto available = Webview::Availability();
	if (available.error != Webview::Available::Error::None) {
		ShowUnavailable(show, Ui::BotWebView::ErrorText(available));
		return;
	}
	const auto session = &show->session();
	auto inspector = std::make_unique<Inspector>(session, query);
	if (!inspector->valid()) {
		inspector = nullptr;
		ShowUnavailable(
			show,
			{ Lower(u"Could not start the webview."_q) });
		return;
	}
	Instance = std::move(inspector);
	const auto raw = Instance.get();
	session->lifetime().add([=] {
		if (Instance.get() == raw) {
			Instance = nullptr;
		}
	});
}

QString MtpInspectorActionText() {
	return Lower(u"Open in MTProto inspector"_q);
}

QString MtpInspectorQuery(not_null<PeerData*> peer) {
	return QString::number(BarePeerId(peer->id));
}

QString MtpInspectorQuery(not_null<HistoryItem*> item) {
	return QString::number(item->id.bare)
		+ ' '
		+ MtpInspectorQuery(item->history()->peer);
}

void AddMtpInspectorAction(
		const Ui::Menu::MenuCallback &addAction,
		std::shared_ptr<Main::SessionShow> show,
		not_null<PeerData*> peer) {
	if (!Logs::DebugEnabled()) {
		return;
	}
	const auto query = MtpInspectorQuery(peer);
	addAction(MtpInspectorActionText(), [=] {
		ShowMtpInspector(show, query);
	}, &st::menuIconSearch);
}

void AddMtpInspectorAction(
		const Ui::Menu::MenuCallback &addAction,
		std::shared_ptr<Main::SessionShow> show,
		const Dialogs::EntryState &request) {
	if (const auto peer = request.key.peer()) {
		AddMtpInspectorAction(addAction, show, peer);
	}
}

} // namespace Tele
