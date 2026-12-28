#include "tele/tele_mtp_console.h"

#include "base/event_filter.h"
#include "base/invoke_queued.h"
#include "base/qt_signal_producer.h"
#include "core/application.h"
#include "core/file_utilities.h"
#include "core/shortcuts.h"
#include "main/main_session.h"
#include "main/session/session_show.h"
#include "storage/storage_account.h"
#include "tele/scripting/tele_script_box.h"
#include "tele/scripting/tele_script_hooks.h"
#include "tele/scripting/tele_script_typings.h"
#include "tele/tele_lowercase.h"
#include "tele/tele_mtp_console_requests.h"
#include "tele/tele_mtp_inspector.h"
#include "tele/tele_notices.h"
#include "tele/tele_options.h"
#include "tele/tele_view_tl.h"
#include "ui/boxes/confirm_box.h"
#include "ui/chat/attach/attach_bot_webview.h"
#include "ui/webview_helpers.h"
#include "ui/widgets/separate_panel.h"
#include "webview/webview_data_stream_memory.h"
#include "webview/webview_embed.h"
#include "webview/webview_interface.h"
#include "window/window_controller.h"
#include "window/window_session_controller.h"
#include "styles/palette.h"

#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QJsonArray>
#include <QtCore/QJsonDocument>
#include <QtCore/QUrl>
#include <QtGui/QDesktopServices>
#include <QtGui/QClipboard>
#include <QtGui/QGuiApplication>
#include <QtGui/QWindow>
#include <QtWidgets/QApplication>

#include <charconv>

namespace Tele {
namespace {

constexpr auto kPrefix = std::string_view("tele-mtpc/");
constexpr auto kSchemaPrefix = "https://schema.jppgr.am/";
constexpr auto kJson = "application/json; charset=utf-8";

[[nodiscard]] QByteArray Page() {
	auto result = MtpWebviewResource(u"mtp_console.html"_q);
	result.replace("__TELE_STYLES__", Ui::EscapeForAttribute(
		MtpWebviewStyles()));
	result.replace("__TELE_LOWER__", LowercaseStrings() ? "1" : "0");
	return result;
}

[[nodiscard]] QByteArray ToJson(const QJsonValue &value) {
	return value.isArray()
		? QJsonDocument(value.toArray()).toJson(QJsonDocument::Compact)
		: QJsonDocument(value.toObject()).toJson(QJsonDocument::Compact);
}

[[nodiscard]] std::string MimeFor(std::string_view path) {
	if (path.ends_with(".js")) {
		return "text/javascript; charset=utf-8";
	} else if (path.ends_with(".css")) {
		return "text/css; charset=utf-8";
	} else if (path.ends_with(".ttf")) {
		return "font/ttf";
	} else if (path.ends_with(".json")) {
		return kJson;
	} else if (path.ends_with(".html")) {
		return "text/html; charset=utf-8";
	}
	return "text/plain; charset=utf-8";
}

[[nodiscard]] QJsonObject LogLineJson(const Scripting::ScriptLogLine &line) {
	auto result = QJsonObject{
		{ u"time"_q, double(line.time) },
		{ u"level"_q, line.level },
		{ u"text"_q, line.text },
	};
	if (!line.values.isEmpty()) {
		const auto values = QJsonDocument::fromJson(line.values);
		if (values.isArray()) {
			result.insert(u"values"_q, values.array());
		}
	}
	return result;
}

[[nodiscard]] int NumberIn(std::string_view id, std::string_view prefix) {
	if (!id.starts_with(prefix) || !id.ends_with(".json")) {
		return -1;
	}
	id = id.substr(prefix.size(), id.size() - prefix.size() - 5);
	auto result = 0;
	const auto parsed = std::from_chars(
		id.data(),
		id.data() + id.size(),
		result);
	return (parsed.ec == std::errc()) ? result : -1;
}

class Console final : public base::has_weak_ptr {
public:
	explicit Console(std::shared_ptr<Main::SessionShow> show);
	~Console();

	[[nodiscard]] bool valid() const;
	[[nodiscard]] not_null<Main::Session*> session() const;
	void activate();

private:
	void createPanel();
	[[nodiscard]] bool createWebview(const Webview::StorageId &storageId);
	void handle(const QJsonObject &message);
	void handleScripts(const QString &event, const QJsonObject &message);
	void sendScripts();
	void notify(const QString &method, const QJsonValue &argument);
	[[nodiscard]] Webview::DataResult serve(Webview::DataRequest request);
	void updateStyles();

	const not_null<Main::Session*> _session;
	MtpConsoleRequests _requests;
	std::unique_ptr<Ui::SeparatePanel> _panel;
	Ui::RpWidget *_container = nullptr;
	std::unique_ptr<Webview::Window> _webview;
	rpl::lifetime _scriptsLifetime;

};

std::unique_ptr<Console> Instance;

void RequestClose(not_null<Console*> console) {
	crl::on_main([=] {
		if (Instance.get() == console) {
			Instance = nullptr;
		}
	});
}

Console::Console(std::shared_ptr<Main::SessionShow> show)
: _session(&show->session())
, _requests(show, {
	.status = [=](int id, QString text) {
		notify(u"status"_q, QJsonObject{
			{ u"id"_q, id },
			{ u"text"_q, text },
		});
	},
	.confirm = [=](int id, QString text) {
		notify(u"confirm"_q, QJsonObject{
			{ u"id"_q, id },
			{ u"text"_q, text },
		});
	},
	.done = [=](QJsonObject result) {
		notify(u"done"_q, result);
	},
	.historyChanged = [=] {
		notify(u"history"_q, _requests.history());
	},
}) {
	createPanel();
	if (!createWebview(_session->local().resolveStorageIdOther())) {
		return;
	}
}

Console::~Console() {
	if (_panel) {
		_panel->hide();
	}
	base::take(_webview);
	_container = nullptr;
	base::take(_panel);
}

bool Console::valid() const {
	return (_webview != nullptr);
}

not_null<Main::Session*> Console::session() const {
	return _session;
}

void Console::activate() {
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
		notify(u"focus"_q, QJsonObject());
	}
}

void Console::createPanel() {
	_panel = CreateMtpPanel(Lower(u"MTProto console"_q));
	const auto panel = _panel.get();
	base::install_event_filter(panel, [](not_null<QEvent*> e) {
		return (e->type() == QEvent::KeyPress
			&& static_cast<QKeyEvent*>(e.get())->key() == Qt::Key_Escape)
			? base::EventFilterResult::Cancel
			: base::EventFilterResult::Continue;
	});
	panel->closeRequests(
	) | rpl::on_next([=] {
		RequestClose(this);
	}, panel->lifetime());

	auto container = base::make_unique_q<Ui::RpWidget>(panel);
	_container = container.get();
	panel->showInner(std::move(container));
}

bool Console::createWebview(const Webview::StorageId &storageId) {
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
		} else if (uri.startsWith(QString::fromLatin1(kSchemaPrefix))) {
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
		kPrefix.size()) + u"console.html"_q);
	return true;
}

void Console::handle(const QJsonObject &message) {
	const auto event = message.value(u"event"_q).toString();
	const auto id = message.value(u"id"_q).toInt();
	if (event == u"send"_q) {
		_requests.send(
			id,
			message.value(u"request"_q),
			message.value(u"text"_q).toString(),
			message.value(u"confirmed"_q).toBool());
	} else if (event == u"cancel"_q) {
		_requests.cancel(id);
	} else if (event == u"copy"_q) {
		QGuiApplication::clipboard()->setText(
			message.value(u"text"_q).toString());
	} else if (event == u"open"_q) {
		const auto url = message.value(u"url"_q).toString();
		if (url.startsWith(QString::fromLatin1(kSchemaPrefix))) {
			File::OpenUrl(url);
		}
	} else if (event == u"schema"_q) {
		const auto bytes = _requests.resultPart(
			id,
			message.value(u"from"_q).toInt(),
			message.value(u"till"_q).toInt());
		if (bytes.isEmpty()) {
			notify(u"flash"_q, QJsonObject{ { u"text"_q, Lower(
				u"This object isn't available anymore."_q) } });
		} else {
			OpenTl(_session, bytes);
		}
	} else if (event == u"forget"_q) {
		_requests.forget(message.value(u"index"_q).toInt());
	} else if (event == u"close"_q) {
		RequestClose(this);
	} else if (event.startsWith(u"script"_q) || event == u"repl-eval"_q) {
		handleScripts(event, message);
	}
}

void Console::handleScripts(const QString &event, const QJsonObject &message) {
	using namespace Scripting;
	const auto id = message.value(u"id"_q).toString();
	if (event == u"scripts"_q) {
		if (!_scriptsLifetime) {
			ScriptsChanged(
				_session
			) | rpl::on_next([=] {
				sendScripts();
			}, _scriptsLifetime);
			ScriptLogChanges(
				_session
			) | rpl::on_next([=](const ScriptLogged &logged) {
				notify(u"scriptLogAppend"_q, QJsonObject{
					{ u"id"_q, logged.id },
					{ u"line"_q, LogLineJson(logged.line) },
				});
			}, _scriptsLifetime);
		}
		sendScripts();
	} else if (event == u"script-log"_q) {
		auto lines = QJsonArray();
		for (const auto &line : ScriptLog(_session, id)) {
			lines.push_back(LogLineJson(line));
		}
		notify(u"scriptLog"_q, QJsonObject{
			{ u"id"_q, id },
			{ u"lines"_q, lines },
		});
	} else if (event == u"script-toggle"_q) {
		const auto enabled = message.value(u"enabled"_q).toBool();
		SetScriptEnabled(_session, id, enabled);
		if (enabled) {
			const auto session = _session;
			WhenScriptStarted(session, id, crl::guard(session, [=] {
				const auto scripts = Scripts(session);
				const auto i = ranges::find(scripts, id, &ScriptState::id);
				const auto window = (i != end(scripts) && i->approval)
					? session->tryResolveWindow()
					: nullptr;
				if (window) {
					window->window().activate();
					ShowScriptApproval(window->uiShow(), session, id);
				}
			}));
		}
	} else if (event == u"script-reload"_q) {
		ReloadScript(_session, id);
	} else if (event == u"script-review"_q) {
		if (const auto window = _session->tryResolveWindow()) {
			window->window().activate();
			ShowScriptApproval(window->uiShow(), _session, id);
		}
	} else if (event == u"scripts-folder"_q) {
		PrepareScriptsFolder();
		QDesktopServices::openUrl(QUrl::fromLocalFile(ScriptsFolder()));
	} else if (event == u"repl-eval"_q) {
		const auto seq = message.value(u"seq"_q).toInt();
		const auto weak = base::make_weak(this);
		EvaluateInScript(
			_session,
			message.value(u"target"_q).toString(),
			message.value(u"code"_q).toString(),
			[=](bool ok, QString text, QByteArray tree) {
				crl::on_main(weak, [=] {
					auto result = QJsonObject{
						{ u"seq"_q, seq },
						{ u"ok"_q, ok },
						{ u"text"_q, text },
					};
					const auto parsed = QJsonDocument::fromJson(
						u"["_q.toUtf8() + tree + "]");
					if (!tree.isEmpty() && parsed.isArray()) {
						result.insert(u"tree"_q, parsed.array().at(0));
					}
					notify(u"replResult"_q, result);
				});
			});
	}
}

void Console::sendScripts() {
	using namespace Scripting;
	auto list = QJsonArray();
	for (const auto &script : Scripts(_session)) {
		list.push_back(QJsonObject{
			{ u"id"_q, script.id },
			{ u"name"_q, script.name },
			{ u"enabled"_q, script.enabled },
			{ u"running"_q, script.running },
			{ u"approval"_q, script.approval },
			{ u"error"_q, script.error },
			{ u"requested"_q, QJsonArray::fromStringList(script.requested) },
			{ u"granted"_q, QJsonArray::fromStringList(script.granted) },
		});
	}
	notify(u"scripts"_q, QJsonObject{
		{ u"folder"_q, QDir::toNativeSeparators(ScriptsFolder()) },
		{ u"list"_q, list },
	});
}

void Console::notify(const QString &method, const QJsonValue &argument) {
	if (!_webview) {
		return;
	}
	_webview->eval("if (window.MtpConsole) MtpConsole."
		+ method.toUtf8()
		+ '('
		+ ToJson(argument)
		+ ");");
}

Webview::DataResult Console::serve(Webview::DataRequest request) {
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
	if (id == "console.html") {
		return finish(Page(), "text/html; charset=utf-8");
	} else if (id == "console.css") {
		return finish(
			MtpWebviewResource(u"mtp_console.css"_q),
			"text/css; charset=utf-8");
	} else if (id == "inspector.css") {
		return finish(
			MtpWebviewResource(u"mtp_inspector.css"_q),
			"text/css; charset=utf-8");
	} else if (id == "console.js") {
		return finish(
			MtpWebviewResource(u"mtp_console.js"_q),
			"text/javascript; charset=utf-8");
	} else if (id == "schema.json") {
		return finish(MtpConsoleRequests::SchemaJson(), kJson);
	} else if (id == "scripts/tele.d.ts") {
		return finish(
			Scripting::Typings(),
			"text/plain; charset=utf-8");
	} else if (id.starts_with("monaco/") && id.find("..") == id.npos) {
		auto file = QFile(u":/tele/"_q + QString::fromUtf8(
			id.data(),
			int(id.size())));
		if (file.open(QIODevice::ReadOnly)) {
			return finish(file.readAll(), MimeFor(id));
		}
	} else if (id.starts_with("peers/")) {
		return finish(_requests.peers(), kJson);
	} else if (id.starts_with("history/")) {
		return finish(ToJson(_requests.history()), kJson);
	} else if (const auto number = NumberIn(id, "result/"); number > 0) {
		auto result = _requests.result(number);
		if (!result.isEmpty()) {
			return finish(std::move(result), kJson);
		}
	}
	return Webview::DataResult::Failed;
}

void Console::updateStyles() {
	if (!_webview) {
		return;
	}
	const auto styles = Ui::EscapeForScriptString(MtpWebviewStyles());
	_webview->eval("if (window.MtpConsole) MtpConsole.updateStyles('"
		+ styles
		+ "');");
}

} // namespace

void ShowMtpConsole(std::shared_ptr<Main::SessionShow> show) {
	const auto session = &show->session();
	if (Instance && Instance->session() == session) {
		Instance->activate();
		return;
	}
	Instance = nullptr;
	const auto available = Webview::Availability();
	if (available.error != Webview::Available::Error::None) {
		auto text = TextWithEntities{ Lower(u"The MTProto console needs "
			"a webview, which isn't available right now."_q) };
		text.append(u"\n\n"_q).append(Ui::BotWebView::ErrorText(available));
		show->show(Ui::MakeInformBox(std::move(text)));
		return;
	}
	auto console = std::make_unique<Console>(show);
	if (!console->valid()) {
		ShowTeleToast(show, Lower(u"Could not start the webview."_q));
		return;
	}
	Instance = std::move(console);
	const auto raw = Instance.get();
	session->lifetime().add([=] {
		if (Instance.get() == raw) {
			Instance = nullptr;
		}
	});
}

void StartMtpConsole() {
	static auto lifetime = rpl::lifetime();
	Shortcuts::Requests(
	) | rpl::on_next([](not_null<Shortcuts::Request*> request) {
		using Command = Shortcuts::Command;
		request->check(Command::TeleMtpConsole) && request->handle([] {
			const auto window = Core::App().activeWindow();
			const auto controller = window
				? window->sessionController()
				: nullptr;
			if (!controller) {
				return false;
			}
			ShowMtpConsole(controller->uiShow());
			return true;
		});
	}, lifetime);
}

} // namespace Tele
