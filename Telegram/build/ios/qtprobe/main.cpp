#include "platform.h"

#include <QtCore/QDir>
#include <QtCore/QElapsedTimer>
#include <QtCore/QFile>
#include <QtCore/QMimeData>
#include <QtCore/QPointer>
#include <QtCore/QStandardPaths>
#include <QtCore/QTimer>
#include <QtGui/QClipboard>
#include <QtGui/QInputMethod>
#include <QtGui/QOpenGLContext>
#include <QtGui/QOpenGLFunctions>
#include <QtGui/QPainter>
#include <QtGui/QPainterPath>
#include <QtGui/QPointingDevice>
#include <QtGui/QScreen>
#include <QtGui/QTouchEvent>
#include <QtGui/QWindow>
#include <QtGui/QImageReader>
#include <QtGui/rhi/qrhi.h>
#include <QtGui/qpa/qwindowsysteminterface.h>
#include <QtNetwork/QSslSocket>
#include <QtOpenGLWidgets/QOpenGLWidget>
#include <QtSvg/QSvgRenderer>
#include <QtWidgets/QApplication>
#include <QtWidgets/QGridLayout>
#include <QtWidgets/QLabel>
#include <QtWidgets/QPushButton>
#include <QtWidgets/QRhiWidget>
#include <QtWidgets/QScrollArea>
#include <QtWidgets/QScrollBar>
#include <QtWidgets/QScroller>
#include <QtWidgets/QTextEdit>
#include <QtWidgets/QVBoxLayout>

using namespace Qt::StringLiterals;

namespace {

constexpr auto kPanelSize = QSize(260, 300);

QString DataPath(const QString &name) {
	return QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation) + '/' + name;
}

void Log(const QString &text) {
	QFile file(DataPath(u"probe.log"_s));
	if (file.open(QIODevice::Append)) {
		file.write(text.toUtf8() + '\n');
	}
	qInfo().noquote() << text;
}

QString Text(QRect rect) {
	return QString("%1,%2 %3x%4").arg(rect.x()).arg(rect.y()).arg(rect.width()).arg(rect.height());
}

QString Text(QMargins margins) {
	return QString("l%1 t%2 r%3 b%4").arg(margins.left()).arg(margins.top()).arg(margins.right()).arg(margins.bottom());
}

class Panel final : public QWidget {
public:
	Panel(QWidget *parent, Qt::WindowFlags flags, QString name)
	: QWidget(parent, flags)
	, _name(std::move(name)) {
		setAttribute(Qt::WA_TranslucentBackground);
		setFixedSize(kPanelSize);
		auto close = new QPushButton(u"Close"_s, this);
		close->setGeometry(80, 220, 100, 44);
		connect(close, &QPushButton::clicked, this, &QWidget::hide);
	}

protected:
	void paintEvent(QPaintEvent *) override {
		QPainter p(this);
		p.setRenderHint(QPainter::Antialiasing);
		p.setPen(Qt::NoPen);
		p.setBrush(QColor(0, 0, 0, 90));
		p.drawRoundedRect(rect(), 40, 40);
		p.setBrush(QColor(255, 255, 255, 235));
		p.drawRoundedRect(rect().adjusted(20, 20, -20, -20), 24, 24);
		p.setPen(Qt::black);
		const auto handle = windowHandle();
		p.drawText(rect().adjusted(34, 34, -34, -90), Qt::TextWordWrap, _name
			+ u"\nwidget "_s + Text(geometry())
			+ u"\nwindow "_s + (handle ? Text(handle->geometry()) : u"none"_s)
			+ u"\nrequested 260x300"_s);
	}

private:
	const QString _name;

};

class List final : public QWidget {
public:
	explicit List(QWidget *parent) : QWidget(parent) {
		setFixedHeight(kRows * kRowHeight);
	}

protected:
	void paintEvent(QPaintEvent *e) override {
		QPainter p(this);
		const auto from = e->rect().top() / kRowHeight;
		const auto till = std::min(kRows - 1, e->rect().bottom() / kRowHeight);
		for (auto i = from; i <= till; ++i) {
			const auto row = QRect(0, i * kRowHeight, width(), kRowHeight);
			p.fillRect(row, QColor::fromHsv((i * 37) % 360, 70, 250));
			p.setPen(Qt::black);
			p.drawText(row.adjusted(16, 0, 0, 0), Qt::AlignVCenter, QString("Row %1").arg(i));
		}
	}

private:
	static constexpr auto kRows = 200;
	static constexpr auto kRowHeight = 52;

};

class RhiProbe final : public QRhiWidget {
public:
	using QRhiWidget::QRhiWidget;

	[[nodiscard]] QString state() const {
		return _backend + QString(" renders %1 grab %2").arg(_renders).arg(grabFramebuffer().pixelColor(9, 9).name());
	}

protected:
	void initialize(QRhiCommandBuffer *) override {
		_backend = QString::fromUtf8(rhi()->backendName()) + ' ' + rhi()->driverInfo().deviceName;
	}
	void render(QRhiCommandBuffer *cb) override {
		++_renders;
		cb->beginPass(renderTarget(), QColor(220, 60, 90), { 1.f, 0 });
		cb->endPass();
	}

private:
	QString _backend;
	int _renders = 0;

};

class GlProbe final : public QOpenGLWidget {
public:
	using QOpenGLWidget::QOpenGLWidget;

protected:
	void paintGL() override {
		const auto f = context()->functions();
		f->glClearColor(0.f, 0.6f, 0.3f, 1.f);
		f->glClear(GL_COLOR_BUFFER_BIT);
	}

};

class Main final : public QWidget {
public:
	explicit Main(QString mode) : _mode(std::move(mode)) {
		if (_mode == u"expanded"_s) {
			setWindowFlag(Qt::ExpandedClientAreaHint);
		}
		setAttribute(Qt::WA_ContentsMarginsRespectsSafeArea, false);

		_status = new QLabel(this);
		_status->setWordWrap(true);
		_status->setFont([] { auto font = QFont(); font.setPixelSize(12); return font; }());
		_status->setStyleSheet(u"background: rgba(255,255,255,210);"_s);

		_scroll = new QScrollArea(this);
		_scroll->setWidgetResizable(true);
		_scroll->setFrameShape(QFrame::NoFrame);
		_scroll->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
		_scroll->setWidget(new List(_scroll));
		QScroller::grabGesture(_scroll->viewport(), QScroller::TouchGesture);
		connect(_scroll->verticalScrollBar(), &QScrollBar::valueChanged, this, [=, this] { refresh(); });

		_edit = new QTextEdit(this);
		_edit->setPlaceholderText(u"Tap to type"_s);

		_buttons = new QWidget(this);
		const auto grid = new QGridLayout(_buttons);
		grid->setContentsMargins(0, 0, 0, 0);
		auto index = 0;
		for (const auto &name : { "popup", "tool", "window", "overlay", "rhi", "gl", "shot", "quit" }) {
			const auto button = new QPushButton(name, _buttons);
			button->setMinimumHeight(44);
			grid->addWidget(button, index / 4, index % 4);
			++index;
			connect(button, &QPushButton::clicked, this, [=, this] { open(name); });
		}

		const auto input = QGuiApplication::inputMethod();
		connect(input, &QInputMethod::keyboardRectangleChanged, this, [=, this] { note(u"keyboard rect"_s); });
		connect(input, &QInputMethod::visibleChanged, this, [=, this] { note(u"keyboard visible"_s); });
		connect(QGuiApplication::primaryScreen(), &QScreen::availableGeometryChanged, this, [=, this] { note(u"available geometry"_s); });
	}

	void watchTouches() {
		windowHandle()->installEventFilter(this);
	}

	void open(const QString &name) {
		if (name == u"popup"_s) {
			show(new Panel(this, Qt::Popup | Qt::FramelessWindowHint | Qt::NoDropShadowWindowHint, u"Qt::Popup"_s));
		} else if (name == u"tool"_s) {
			show(new Panel(this, Qt::Tool | Qt::FramelessWindowHint, u"Qt::Tool"_s));
		} else if (name == u"window"_s) {
			show(new Panel(this, Qt::Window | Qt::FramelessWindowHint, u"Qt::Window"_s));
		} else if (name == u"overlay"_s) {
			show(new Panel(this, Qt::Widget, u"overlay"_s));
		} else if (name == u"rhi"_s) {
			_rhi = new RhiProbe();
			_rhi->setParent(this);
			_rhi->setGeometry(90, 420, 260, 200);
			_rhi->show();
			show(new Panel(this, Qt::Widget, u"overlay on rhi"_s));
		} else if (name == u"rhialone"_s) {
			_rhi = new RhiProbe();
			_rhi->setParent(this);
			_rhi->setGeometry(90, 420, 260, 200);
			_rhi->show();
			const auto timer = new QTimer(this);
			connect(timer, &QTimer::timeout, _rhi, qOverload<>(&QWidget::update));
			timer->start(100);
		} else if (name == u"gl"_s) {
			const auto gl = new GlProbe(this);
			gl->setGeometry(90, 420, 260, 200);
			gl->show();
		} else if (name == u"keyboard"_s) {
			activateWindow();
			_edit->setFocus();
		} else if (name == u"clipboard"_s) {
			auto image = QImage(8, 8, QImage::Format_ARGB32_Premultiplied);
			image.fill(Qt::red);
			const auto data = new QMimeData();
			data->setImageData(image);
			data->setText(u"probe text"_s);
			data->setUrls({ QUrl(u"https://example.com/"_s) });
			QGuiApplication::clipboard()->setMimeData(data);
			Log(u"pasteboard "_s + PasteboardState());
		} else if (name == u"stress"_s) {
			stress();
		} else if (name == u"touch"_s) {
			swipe();
		} else if (name == u"shot"_s) {
			Log(QString("shot %1").arg(SaveScreen(DataPath(u"shot.png"_s))));
		} else if (name == u"quit"_s) {
			QCoreApplication::quit();
		}
		refresh();
	}

	void report(const QString &name) {
		note(name);
		for (const auto window : QGuiApplication::topLevelWindows()) {
			Log(QString("window %1 %2 state=%3 alpha=%4 surface=%5 visible=%6")
				.arg(window->metaObject()->className(), Text(window->geometry()))
				.arg(int(window->windowStates()))
				.arg(window->format().alphaBufferSize())
				.arg(int(window->surfaceType()))
				.arg(window->isVisible()));
		}
		if (_panel) {
			Log(u"panel "_s + Text(_panel->geometry()));
		}
		if (_rhi) {
			Log(u"rhi "_s + _rhi->state());
		}
		Log(NativeState());
		_panel ? _panel->update() : update();
	}

protected:
	bool event(QEvent *e) override {
		switch (e->type()) {
		case QEvent::SafeAreaMarginsChange:
			note(u"safe area"_s);
			relayout();
			break;
		default:
			break;
		}
		return QWidget::event(e);
	}

	bool eventFilter(QObject *object, QEvent *e) override {
		const auto type = e->type();
		if (object == windowHandle()
			&& (type == QEvent::TouchBegin
				|| type == QEvent::TouchUpdate
				|| type == QEvent::TouchEnd)) {
			const auto points = static_cast<QTouchEvent*>(e)->points();
			_touch = QString("type %1 count %2").arg(int(type)).arg(points.size());
			for (const auto &point : points) {
				_touch += QString(" [%1 %2,%3]").arg(point.id()).arg(point.position().x()).arg(point.position().y());
			}
			refresh();
		}
		return QWidget::eventFilter(object, e);
	}

	void resizeEvent(QResizeEvent *) override {
		note(u"resize"_s);
		relayout();
	}

	void paintEvent(QPaintEvent *) override {
		QPainter p(this);
		constexpr auto step = 20;
		for (auto y = 0; y < height(); y += step) {
			for (auto x = 0; x < width(); x += step) {
				p.fillRect(x, y, step, step, (((x + y) / step) % 2) ? QColor(70, 130, 220) : QColor(250, 210, 80));
			}
		}
		p.setPen(QPen(Qt::red, 2));
		p.drawRect(rect().adjusted(1, 1, -1, -1));
		p.setPen(QPen(QColor(0, 150, 0), 2));
		p.drawRect(rect().marginsRemoved(safe()));
	}

private:
	[[nodiscard]] QMargins safe() const {
		return windowHandle() ? windowHandle()->safeAreaMargins() : QMargins();
	}

	void relayout() {
		const auto area = rect().marginsRemoved(safe()).adjusted(8, 8, -8, -8);
		_status->setGeometry(area.x(), area.y(), area.width(), 170);
		_buttons->setGeometry(area.x(), area.y() + 178, area.width(), 100);
		const auto editHeight = 80;
		const auto top = area.y() + 286;
		_scroll->setGeometry(area.x(), top, area.width(), area.bottom() - editHeight - 8 - top);
		_edit->setGeometry(area.x(), area.bottom() - editHeight, area.width(), editHeight);
		refresh();
	}

	void show(Panel *panel) {
		_panel = panel;
		panel->move(90, 420);
		panel->QWidget::show();
		panel->raise();
	}

	void stress() {
		const auto timer = new QTimer(this);
		const auto step = std::make_shared<int>(0);
		const auto panels = std::make_shared<std::vector<QPointer<Panel>>>();
		_rhi = new RhiProbe();
		_rhi->setParent(this);
		_rhi->show();
		connect(timer, &QTimer::timeout, this, [=, this] {
			const auto now = (*step)++;
			_rhi->setGeometry(20 + now % 90, 300 + now % 200, 100 + (now * 7) % 200, 80 + (now * 11) % 200);
			_scroll->verticalScrollBar()->setValue((now * 37) % 4000);
			const auto flags = (now % 2)
				? (Qt::Popup | Qt::FramelessWindowHint)
				: (Qt::Tool | Qt::FramelessWindowHint);
			const auto panel = new Panel(this, flags, u"stress"_s);
			panel->setAttribute(Qt::WA_ShowWithoutActivating);
			panel->setFixedSize(60 + (now * 13) % 300, 60 + (now * 29) % 500);
			panel->move((now * 17) % 200, 100 + (now * 23) % 400);
			panel->QWidget::show();
			panels->push_back(panel);
			for (const auto &other : *panels) {
				if (other) {
					other->setFixedSize(60 + (now * 19 + other->x()) % 300, 60 + (now * 31 + other->y()) % 500);
					other->update();
				}
			}
			if (panels->size() > 8) {
				delete panels->front();
				panels->erase(panels->begin());
			}
			if (now == 1500) {
				timer->stop();
				for (const auto &other : *panels) {
					delete other;
				}
				Log(u"stress finished"_s);
			}
		});
		timer->start(8);
	}

	void swipe() {
		const auto device = QPointingDevice::primaryPointingDevice();
		const auto touch = [&] {
			for (const auto entry : QInputDevice::devices()) {
				if (entry->type() == QInputDevice::DeviceType::TouchScreen) {
					return static_cast<const QPointingDevice*>(entry);
				}
			}
			return device;
		}();
		Log(u"touch device "_s + touch->name());
		const auto center = _scroll->mapTo(this, _scroll->rect().center());
		const auto step = std::make_shared<int>(0);
		const auto timer = new QTimer(this);
		connect(timer, &QTimer::timeout, this, [=, this] {
			const auto now = (*step)++;
			constexpr auto kSteps = 12;
			auto point = QWindowSystemInterface::TouchPoint();
			point.id = 1;
			point.state = !now
				? QEventPoint::Pressed
				: (now == kSteps)
				? QEventPoint::Released
				: QEventPoint::Updated;
			point.area = QRectF(center.x(), center.y() + 60 - now * 14, 1, 1);
			point.pressure = (now == kSteps) ? 0. : 1.;
			QWindowSystemInterface::handleTouchEvent(windowHandle(), touch, { point });
			if (now == kSteps) {
				timer->stop();
				timer->deleteLater();
			}
		});
		timer->start(16);
	}

	void note(const QString &what) {
		refresh();
		Log(u"== "_s + what + '\n' + _status->text());
	}

	void refresh() {
		const auto screen = QGuiApplication::primaryScreen();
		const auto input = QGuiApplication::inputMethod();
		_status->setText(QString(
			"mode %1 dpr %2 logical dpi %3 hz %4\n"
			"screen %5\navailable %6\nmain %7\nsafe %8\n"
			"keyboard %9 visible %10\nscroll %11 touch %12")
			.arg(_mode)
			.arg(devicePixelRatioF())
			.arg(screen->logicalDotsPerInch())
			.arg(screen->refreshRate())
			.arg(Text(screen->geometry()))
			.arg(Text(screen->availableGeometry()))
			.arg(Text(geometry()))
			.arg(Text(safe()))
			.arg(Text(input->keyboardRectangle().toRect()))
			.arg(input->isVisible())
			.arg(_scroll->verticalScrollBar()->value())
			.arg(_touch));
	}

	const QString _mode;
	QString _touch = u"none"_s;
	QLabel *_status = nullptr;
	QWidget *_buttons = nullptr;
	QScrollArea *_scroll = nullptr;
	QTextEdit *_edit = nullptr;
	Panel *_panel = nullptr;
	RhiProbe *_rhi = nullptr;

};

[[gnu::noinline]] int UseStack(int megabytes) {
	volatile char block[1024 * 1024];
	for (auto i = 0; i < int(sizeof(block)); i += 4096) {
		block[i] = char(megabytes);
	}
	return (megabytes > 1) ? UseStack(megabytes - 1) + block[4096] : block[0];
}

[[nodiscard]] QString Argument(const QString &name, const QString &fallback) {
	const auto prefix = u"--"_s + name + '=';
	for (const auto &argument : QCoreApplication::arguments()) {
		if (argument.startsWith(prefix)) {
			return argument.mid(prefix.size());
		}
	}
	return fallback;
}

}

int main(int argc, char *argv[]) {
	QApplication app(argc, argv);
	QFile::remove(DataPath(u"probe.log"_s));

	Log(QString("qt %1 platform %2 stack %3 used %4")
		.arg(qVersion(), app.platformName())
		.arg(MainStackSize())
		.arg(UseStack(6)));
	Log(u"tls "_s + QSslSocket::availableBackends().join(' ') + u" ssl "_s + QString::number(QSslSocket::supportsSsl()));
	Log(u"images "_s + QString::fromLatin1(QImageReader::supportedImageFormats().join(' ')));

	const auto mode = Argument(u"mode"_s, u"expanded"_s);
	const auto action = Argument(u"show"_s, QString());
	Main main(mode);
	if (mode == u"fullscreen"_s) {
		main.showFullScreen();
	} else {
		main.showMaximized();
	}
	main.watchTouches();
	if (!action.isEmpty()) {
		QTimer::singleShot(1000, &main, [&] { main.open(action); });
	}
	QTimer::singleShot(3000, &main, [&] {
		main.report(u"final "_s + action);
		QTimer::singleShot(300, &main, [&] {
			Log(QString("saved %1").arg(SaveScreen(DataPath(u"shot.png"_s))));
			Log(u"done"_s);
		});
	});
	return app.exec();
}
