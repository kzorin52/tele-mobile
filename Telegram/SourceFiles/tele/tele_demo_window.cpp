#include "tele/tele_demo_window.h"

#include "core/application.h"
#include "data/data_peer.h"
#include "data/data_session.h"
#include "dialogs/dialogs_inner_widget.h"
#include "dialogs/dialogs_key.h"
#include "history/history.h"
#include "history/history_inner_widget.h"
#include "history/history_item.h"
#include "history/history_widget.h"
#include "history/view/history_view_chat_section.h"
#include "history/view/history_view_element.h"
#include "history/view/history_view_list_widget.h"
#include "main/main_session.h"
#include "mainwindow.h"
#include "tele/tele_demo_responder.h"
#include "ui/controls/send_button.h"
#include "ui/widgets/fields/input_field.h"
#include "window/window_controller.h"
#include "window/window_session_controller.h"

#include <QtCore/QAbstractNativeEventFilter>
#include <QtCore/QJsonArray>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <QtCore/QPointer>
#include <QtCore/QSaveFile>
#include <QtCore/QTimer>
#include <QtGui/QPointingDevice>
#include <QtGui/QWindow>
#include <QtWidgets/QTextEdit>

#ifndef DESKTOP_APP_DISABLE_PRIVATE_QT_API
#include <qpa/qwindowsysteminterface.h>
#include <qpa/qwindowsysteminterface_p.h>
#endif // DESKTOP_APP_DISABLE_PRIVATE_QT_API

#ifdef Q_OS_WIN
#include <windows.h>
#include <windowsx.h>
#endif // Q_OS_WIN

namespace Tele::Demo {
namespace {

constexpr auto kCaretRestoreDelay = 700;
constexpr auto kRectsInterval = 250;
constexpr auto kKeepBehindInterval = 1000;

#ifdef Q_OS_WIN
POINT LastCursor = { -32000, -32000 };

BOOL WINAPI RefuseForeground(HWND window) {
	return FALSE;
}

BOOL WINAPI DemoCursorPos(LPPOINT point) {
	if (!point) {
		return FALSE;
	}
	*point = LastCursor;
	return TRUE;
}

DWORD WINAPI DemoMessagePos() {
	return DWORD(MAKELONG(SHORT(LastCursor.x), SHORT(LastCursor.y)));
}

struct Replacement {
	const char *name = nullptr;
	ULONG_PTR function = 0;
};

const auto kReplacements = std::array<Replacement, 3>{ {
	{ "SetForegroundWindow", reinterpret_cast<ULONG_PTR>(&RefuseForeground) },
	{ "GetCursorPos", reinterpret_cast<ULONG_PTR>(&DemoCursorPos) },
	{ "GetMessagePos", reinterpret_cast<ULONG_PTR>(&DemoMessagePos) },
} };

[[nodiscard]] int ReplaceIn(
		BYTE *base,
		const char *module,
		IMAGE_THUNK_DATA *names,
		IMAGE_THUNK_DATA *slots) {
	if (_stricmp(module, "user32.dll")) {
		return 0;
	}
	auto result = 0;
	for (; names->u1.AddressOfData; ++names, ++slots) {
		if (IMAGE_SNAP_BY_ORDINAL(names->u1.Ordinal)) {
			continue;
		}
		const auto import = reinterpret_cast<IMAGE_IMPORT_BY_NAME*>(
			base + names->u1.AddressOfData);
		const auto name = reinterpret_cast<const char*>(import->Name);
		const auto i = ranges::find_if(kReplacements, [&](
				const Replacement &replacement) {
			return !strcmp(name, replacement.name);
		});
		if (i == end(kReplacements)) {
			continue;
		}
		auto protection = DWORD();
		VirtualProtect(
			&slots->u1.Function,
			sizeof(slots->u1.Function),
			PAGE_READWRITE,
			&protection);
		slots->u1.Function = i->function;
		VirtualProtect(
			&slots->u1.Function,
			sizeof(slots->u1.Function),
			protection,
			&protection);
		++result;
	}
	return result;
}

void ReplaceUserImports() {
	const auto base = reinterpret_cast<BYTE*>(GetModuleHandleW(nullptr));
	const auto dos = reinterpret_cast<IMAGE_DOS_HEADER*>(base);
	const auto nt = reinterpret_cast<IMAGE_NT_HEADERS*>(base + dos->e_lfanew);
	const auto directory = [&](int index) {
		return nt->OptionalHeader.DataDirectory[index].VirtualAddress;
	};
	auto replaced = 0;
	if (const auto imports = directory(IMAGE_DIRECTORY_ENTRY_IMPORT)) {
		auto entry = reinterpret_cast<IMAGE_IMPORT_DESCRIPTOR*>(
			base + imports);
		for (; entry->Name; ++entry) {
			if (entry->OriginalFirstThunk) {
				replaced += ReplaceIn(
					base,
					reinterpret_cast<const char*>(base + entry->Name),
					reinterpret_cast<IMAGE_THUNK_DATA*>(
						base + entry->OriginalFirstThunk),
					reinterpret_cast<IMAGE_THUNK_DATA*>(
						base + entry->FirstThunk));
			}
		}
	}
	if (const auto delayed = directory(IMAGE_DIRECTORY_ENTRY_DELAY_IMPORT)) {
		auto entry = reinterpret_cast<IMAGE_DELAYLOAD_DESCRIPTOR*>(
			base + delayed);
		for (; entry->DllNameRVA; ++entry) {
			replaced += ReplaceIn(
				base,
				reinterpret_cast<const char*>(base + entry->DllNameRVA),
				reinterpret_cast<IMAGE_THUNK_DATA*>(
					base + entry->ImportNameTableRVA),
				reinterpret_cast<IMAGE_THUNK_DATA*>(
					base + entry->ImportAddressTableRVA));
		}
	}
	LOG(("Tele Demo: %1 user32 imports replaced.").arg(replaced));
}

[[nodiscard]] bool FromRealMouse(const MSG *msg) {
	using Original = BOOL(WINAPI*)(LPPOINT);
	static const auto real = reinterpret_cast<Original>(GetProcAddress(
		GetModuleHandleW(L"user32.dll"),
		"GetCursorPos"));
	auto cursor = POINT();
	if (!real || !real(&cursor)) {
		return false;
	}
	const auto wheel = (msg->message == WM_MOUSEWHEEL)
		|| (msg->message == WM_MOUSEHWHEEL);
	if (!wheel && !ScreenToClient(msg->hwnd, &cursor)) {
		return false;
	}
	return (cursor.x == GET_X_LPARAM(msg->lParam))
		&& (cursor.y == GET_Y_LPARAM(msg->lParam));
}

void TrackCursor(const MSG *msg) {
	if (msg->message == WM_MOUSEWHEEL || msg->message == WM_MOUSEHWHEEL) {
		LastCursor = { GET_X_LPARAM(msg->lParam), GET_Y_LPARAM(msg->lParam) };
	} else if (msg->message >= WM_MOUSEFIRST && msg->message <= WM_MOUSELAST) {
		auto point = POINT{
			GET_X_LPARAM(msg->lParam),
			GET_Y_LPARAM(msg->lParam),
		};
		ClientToScreen(msg->hwnd, &point);
		LastCursor = point;
	}
}

class MouseLeaveFilter final : public QAbstractNativeEventFilter {
public:
	bool nativeEventFilter(
			const QByteArray &eventType,
			void *message,
			qintptr *result) override {
		if (eventType != "windows_generic_MSG") {
			return false;
		}
		const auto msg = static_cast<MSG*>(message);
		if (msg->message >= WM_MOUSEFIRST
			&& msg->message <= WM_MOUSELAST
			&& FromRealMouse(msg)) {
			if (result) {
				*result = 0;
			}
			return true;
		}
		TrackCursor(msg);
		msg->pt = LastCursor;
		if (msg->message == WM_MOUSELEAVE) {
			if (result) {
				*result = 0;
			}
			return true;
		}
		return false;
	}

};
#endif // Q_OS_WIN

class CaretHider final : public QObject {
public:
	CaretHider() {
		_restore.setSingleShot(true);
		_restore.callOnTimeout([=] { restore(); });
	}

	bool eventFilter(QObject *watched, QEvent *event) override {
		const auto type = event->type();
		if (type != QEvent::KeyPress && type != QEvent::InputMethod) {
			return false;
		}
		auto edit = qobject_cast<QTextEdit*>(watched);
		if (!edit && watched->parent()) {
			edit = qobject_cast<QTextEdit*>(watched->parent());
		}
		if (!edit) {
			return false;
		}
		const auto known = ranges::any_of(_hidden, [&](const auto &entry) {
			return entry.first == edit;
		});
		if (!known) {
			_hidden.emplace_back(edit, edit->cursorWidth());
			edit->setCursorWidth(0);
		}
		_restore.start(kCaretRestoreDelay);
		return false;
	}

private:
	void restore() {
		for (const auto &[edit, width] : base::take(_hidden)) {
			if (edit) {
				edit->setCursorWidth(width);
			}
		}
	}

	QTimer _restore;
	std::vector<std::pair<QPointer<QTextEdit>, int>> _hidden;

};

[[nodiscard]] QWidget *MainWidget() {
	const auto window = Core::App().activePrimaryWindow();
	return window ? window->widget().get() : nullptr;
}

template <typename Type>
[[nodiscard]] Type *FindVisible(QWidget *top, QWidget *inside = nullptr) {
	for (const auto child : top->findChildren<QWidget*>()) {
		const auto result = dynamic_cast<Type*>(child);
		if (!result || !child->isVisible()) {
			continue;
		} else if (inside && !inside->isAncestorOf(child)) {
			continue;
		}
		return result;
	}
	return nullptr;
}

[[nodiscard]] std::optional<QRect> VisiblePart(
		QWidget *widget,
		QRect local,
		QWidget *top) {
	if (!widget->isVisible()) {
		return std::nullopt;
	}
	auto rect = QRect(widget->mapTo(top, local.topLeft()), local.size());
	for (auto w = widget; w && w != top; w = w->parentWidget()) {
		rect &= QRect(w->mapTo(top, QPoint()), w->size());
	}
	rect &= top->rect();
	if (rect.isEmpty()) {
		return std::nullopt;
	}
	return rect;
}

[[nodiscard]] QJsonArray Pixels(QRect rect, qreal ratio) {
	return QJsonArray{
		qRound(rect.x() * ratio),
		qRound(rect.y() * ratio),
		qRound(rect.width() * ratio),
		qRound(rect.height() * ratio),
	};
}

class RectsDump final : public QObject {
public:
	RectsDump(
		not_null<QObject*> parent,
		not_null<Responder*> responder,
		QString path)
	: QObject(parent)
	, _responder(responder)
	, _path(std::move(path)) {
		_timer.callOnTimeout([=] { write(); });
		_timer.start(kRectsInterval);
	}

private:
	void write() {
		const auto top = MainWidget();
		if (!top || !top->isVisible()) {
			return;
		}
		const auto data = QJsonDocument(collect(top)).toJson(
			QJsonDocument::Indented);
		if (data == _last) {
			return;
		}
		auto file = QSaveFile(_path);
		if (file.open(QIODevice::WriteOnly)) {
			file.write(data);
			if (file.commit()) {
				_last = data;
			}
		}
	}

	[[nodiscard]] QJsonObject collect(QWidget *top) const {
		const auto ratio = top->devicePixelRatioF();
		auto result = QJsonObject{
			{ u"hwnd"_q, qint64(top->winId()) },
			{ u"dpr"_q, ratio },
			{ u"size"_q, QJsonArray{
				qRound(top->width() * ratio),
				qRound(top->height() * ratio),
			} },
		};
		const auto add = [&](
				QJsonObject &to,
				const QString &key,
				QWidget *widget,
				QRect local) {
			if (const auto part = VisiblePart(widget, local, top)) {
				to.insert(key, Pixels(*part, ratio));
			}
		};
		const auto peers = _responder->peers();

		auto chats = QJsonObject();
		auto rows = QJsonArray();
		if (const auto list = FindVisible<Dialogs::InnerWidget>(top)) {
			const auto widget = static_cast<Ui::RpWidget*>(list);
			for (auto i = 0, count = widget->accessibilityChildCount()
				; i != count
				; ++i) {
				const auto name = widget->accessibilityChildName(i);
				const auto local = widget->accessibilityChildRect(i);
				const auto part = VisiblePart(list, local, top);
				if (!part) {
					continue;
				}
				rows.push_back(QJsonObject{
					{ u"name"_q, name },
					{ u"rect"_q, Pixels(*part, ratio) },
				});
				for (const auto &peer : peers) {
					if (!chats.contains(peer.key)
						&& !peer.name.isEmpty()
						&& name.contains(peer.name)) {
						chats.insert(peer.key, Pixels(*part, ratio));
					}
				}
			}
		}
		result.insert(u"chats"_q, chats);
		result.insert(u"rows"_q, rows);

		const auto section = [&]() -> QWidget* {
			if (const auto chat = FindVisible<HistoryView::ChatWidget>(top)) {
				return chat;
			}
			return FindVisible<HistoryWidget>(top);
		}();
		if (section) {
			if (const auto field = FindVisible<Ui::InputField>(top, section)) {
				add(result, u"field"_q, field, field->rect());
			}
			if (const auto send = FindVisible<Ui::SendButton>(top, section)) {
				add(result, u"send"_q, send, send->rect());
			}
		}

		const auto window = Core::App().activePrimaryWindow();
		const auto controller = window ? window->sessionController() : nullptr;
		const auto open = controller
			? controller->activeChatCurrent().history()
			: nullptr;
		const auto list = !section
			? nullptr
			: [&]() -> Ui::RpWidget* {
				if (const auto list = FindVisible<HistoryView::ListWidget>(
						top,
						section)) {
					return list;
				}
				return FindVisible<HistoryInner>(top, section);
			}();
		auto messages = QJsonArray();
		if (open && list) {
			auto known = _responder->messages(open->peer->id);
			for (const auto &peer : peers) {
				if (peer.id == open->peer->id) {
					result.insert(u"chat"_q, peer.key);
				}
			}
			for (auto i = 0, count = list->accessibilityChildCount()
				; i != count
				; ++i) {
				const auto local = list->accessibilityChildRect(i);
				const auto part = VisiblePart(list, local, top);
				if (!part) {
					continue;
				}
				const auto name = list->accessibilityChildName(i);
				auto entry = QJsonObject{
					{ u"name"_q, name },
					{ u"rect"_q, Pixels(*part, ratio) },
					{ u"full"_q, (part->size() == local.size()) },
				};
				const auto match = ranges::find_if(known, [&](
						const Responder::MessageInfo &message) {
					const auto text = message.text.left(48).trimmed();
					return !text.isEmpty() && name.contains(text);
				});
				if (match != end(known)) {
					entry.insert(u"id"_q, qint64(match->id.bare));
					entry.insert(u"label"_q, match->label);
					entry.insert(u"out"_q, match->out);
					known.erase(match);
				}
				messages.push_back(entry);
			}
		}
		result.insert(u"messages"_q, messages);

		auto widgets = QJsonArray();
		for (const auto child : top->findChildren<QWidget*>()) {
			const auto widget = dynamic_cast<Ui::RpWidget*>(child);
			if (!widget || !child->isVisible()) {
				continue;
			}
			const auto name = widget->accessibilityName();
			if (name.isEmpty()) {
				continue;
			}
			if (const auto part = VisiblePart(child, child->rect(), top)) {
				widgets.push_back(QJsonObject{
					{ u"name"_q, name },
					{ u"rect"_q, Pixels(*part, ratio) },
				});
			}
		}
		result.insert(u"widgets"_q, widgets);
		return result;
	}

	const not_null<Responder*> _responder;
	const QString _path;
	QTimer _timer;
	QByteArray _last;

};

#ifndef DESKTOP_APP_DISABLE_PRIVATE_QT_API
class MouseToTouch final : public QObject {
public:
	MouseToTouch();

private:
	bool eventFilter(QObject *object, QEvent *event) override;
	void send(
		not_null<QWindow*> window,
		QEventPoint::State state,
		QPointF position);

	void sendSecond(
		not_null<QWindow*> window,
		QEventPoint::State state);

	const not_null<QPointingDevice*> _device;
	QPointF _first;
	std::optional<QPointF> _second;
	bool _down = false;

};

MouseToTouch::MouseToTouch()
: _device(new QPointingDevice(
	u"demo touchscreen"_q,
	qint64(0x7E1E0001),
	QInputDevice::DeviceType::TouchScreen,
	QPointingDevice::PointerType::Finger,
	QInputDevice::Capability::Position,
	10,
	0,
	QString(),
	QPointingDeviceUniqueId(),
	QCoreApplication::instance())) {
	QWindowSystemInterface::registerInputDevice(_device);
}

bool MouseToTouch::eventFilter(QObject *object, QEvent *event) {
	const auto type = event->type();
	if (!object->isWindowType()
		|| !event->spontaneous()
		|| (type != QEvent::MouseButtonPress
			&& type != QEvent::MouseMove
			&& type != QEvent::MouseButtonDblClick
			&& type != QEvent::MouseButtonRelease)) {
		return false;
	}
	const auto mouse = static_cast<QMouseEvent*>(event);
	if (mouse->deviceType() == QInputDevice::DeviceType::TouchScreen) {
		return false;
	}
	const auto window = static_cast<QWindow*>(object);
	const auto position = mouse->globalPosition() + QPointF(0.25, 0.25);
	if (type == QEvent::MouseMove) {
		if (_down) {
			send(window, QEventPoint::State::Updated, position);
		}
	} else if (type == QEvent::MouseButtonRelease
		&& mouse->button() == Qt::RightButton) {
		if (_second) {
			sendSecond(window, QEventPoint::State::Released);
			_second = std::nullopt;
		}
	} else if (type == QEvent::MouseButtonRelease) {
		if (std::exchange(_down, false)) {
			send(window, QEventPoint::State::Released, position);
		}
	} else if (mouse->button() == Qt::RightButton && _down) {
		_second = position + QPointF(0, 150);
		sendSecond(window, QEventPoint::State::Pressed);
	} else if (mouse->button() == Qt::LeftButton && !_down) {
		_down = true;
		send(window, QEventPoint::State::Pressed, position);
	}
	return true;
}

void MouseToTouch::sendSecond(
		not_null<QWindow*> window,
		QEventPoint::State state) {
	auto points = QList<QEventPoint>{
		QEventPoint(2, state, *_second, *_second),
	};
	if (_down) {
		points.push_front(QEventPoint(
			1,
			QEventPoint::State::Stationary,
			_first,
			_first));
	}
	QWindowSystemInterface::handleTouchEvent(
		window,
		_device,
		QWindowSystemInterfacePrivate::toNativeTouchPoints(points, window));
}

void MouseToTouch::send(
		not_null<QWindow*> window,
		QEventPoint::State state,
		QPointF position) {
	_first = position;
	auto points = QList<QEventPoint>{
		QEventPoint(1, state, position, position),
	};
	if (_second) {
		points.push_back(QEventPoint(
			2,
			QEventPoint::State::Stationary,
			*_second,
			*_second));
	}
	QWindowSystemInterface::handleTouchEvent(
		window,
		_device,
		QWindowSystemInterfacePrivate::toNativeTouchPoints(points, window));
}
#endif // DESKTOP_APP_DISABLE_PRIVATE_QT_API

class FrameMeter final : public QObject {
public:
	FrameMeter();

private:
	bool eventFilter(QObject *object, QEvent *event) override;
	void timerEvent(QTimerEvent *event) override;
	void report(crl::profile_time now);

	crl::profile_time _reported = 0;
	crl::profile_time _last = 0;
	crl::profile_time _spent = 0;
	crl::profile_time _longest = 0;
	crl::profile_time _gap = 0;
	crl::profile_time _touchSpent = 0;
	int _frames = 0;
	int _touches = 0;
	int _requests = 0;
	int _requestsWere = 0;
	bool _inside = false;

};

FrameMeter::FrameMeter() {
	startTimer(1000);
}

void FrameMeter::timerEvent(QTimerEvent *event) {
	const auto requests = base::take(_requests);
	if (requests || _requestsWere) {
		fprintf(stderr, "requests %d/s\n", requests);
	}
	_requestsWere = requests;
}

bool FrameMeter::eventFilter(QObject *object, QEvent *event) {
	if (!_inside
		&& event->type() == QEvent::UpdateRequest
		&& object->isWindowType()) {
		++_requests;
	}
	if (!_inside
		&& event->type() == QEvent::TouchUpdate
		&& object->isWindowType()) {
		_inside = true;
		const auto started = crl::profile();
		QCoreApplication::sendEvent(object, event);
		_touchSpent += crl::profile() - started;
		++_touches;
		_inside = false;
		return true;
	}
	if (_inside
		|| event->type() != QEvent::UpdateRequest
		|| (object->isWidgetType()
			&& !static_cast<QWidget*>(object)->isWindow())) {
		return false;
	}
	_inside = true;
	const auto started = crl::profile();
	QCoreApplication::sendEvent(object, event);
	const auto now = crl::profile();
	_inside = false;

	const auto spent = now - started;
	if (spent < 100) {
		return true;
	}
	++_frames;
	_spent += spent;
	_longest = std::max(_longest, spent);
	if (_last) {
		_gap = std::max(_gap, started - _last);
	}
	_last = started;
	if (!_reported) {
		_reported = started;
	} else if (now - _reported >= 1000000) {
		report(now);
	}
	return true;
}

void FrameMeter::report(crl::profile_time now) {
	fprintf(
		stderr,
		"frames %.0f/s avg %.2f ms max %.2f ms gap %.1f ms touches %d avg %.2f ms\n",
		_frames * 1000000. / (now - _reported),
		_spent / 1000. / _frames,
		_longest / 1000.,
		_gap / 1000.,
		_touches,
		_touches ? (_touchSpent / 1000. / _touches) : 0.);
	_reported = now;
	_frames = _touches = 0;
	_touchSpent = 0;
	_spent = _longest = _gap = 0;
}

} // namespace

void InstallInputHooks(bool hideCaretWhileTyping) {
#ifdef Q_OS_WIN
	ReplaceUserImports();
	static auto filter = MouseLeaveFilter();
	QCoreApplication::instance()->installNativeEventFilter(&filter);
#endif // Q_OS_WIN
	if (hideCaretWhileTyping) {
		static const auto hider = new CaretHider();
		QCoreApplication::instance()->installEventFilter(hider);
	}
	if (qEnvironmentVariableIsSet("TELE_DEMO_FRAMES")) {
		static const auto meter = new FrameMeter();
		QCoreApplication::instance()->installEventFilter(meter);
	}
#ifndef DESKTOP_APP_DISABLE_PRIVATE_QT_API
	if (qEnvironmentVariableIsSet("TELE_DEMO_TOUCH")) {
		static const auto touch = new MouseToTouch();
		QCoreApplication::instance()->installEventFilter(touch);
	}
#endif // DESKTOP_APP_DISABLE_PRIVATE_QT_API
}

void KeepWindowInactive() {
	if (const auto widget = MainWidget()) {
		widget->setAttribute(Qt::WA_ShowWithoutActivating);
	} else {
		LOG(("Tele Demo: no window to keep inactive."));
	}
}

void ShowWindowBehind() {
	const auto widget = MainWidget();
	if (!widget) {
		return;
	}
	static const auto keep = [] {
		const auto result = new QTimer(&Core::App());
		result->callOnTimeout([] { ShowWindowBehind(); });
		result->start(kKeepBehindInterval);
		return result;
	}();
	widget->setAttribute(Qt::WA_ShowWithoutActivating);
	if (widget->isHidden()) {
		widget->show();
	}
#ifdef Q_OS_WIN
	SetWindowPos(
		reinterpret_cast<HWND>(widget->winId()),
		HWND_BOTTOM,
		0,
		0,
		0,
		0,
		SWP_NOACTIVATE | SWP_NOMOVE | SWP_NOSIZE);
#endif // Q_OS_WIN
}

void StartRectsDump(not_null<Responder*> responder, const QString &path) {
	new RectsDump(&Core::App(), responder, path);
}

} // namespace Tele::Demo
