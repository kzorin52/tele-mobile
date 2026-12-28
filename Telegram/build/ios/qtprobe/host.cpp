#include <QtCore/QBuffer>
#include <QtGui/QImageReader>
#include <QtNetwork/QSslSocket>
#include <QtSvg/QSvgRenderer>
#include <QtWidgets/QApplication>
#include <QtWidgets/QWidget>
#include <QtOpenGLWidgets/QOpenGLWidget>

int main(int argc, char *argv[]) {
	QApplication app(argc, argv);
	QWidget widget;
	QOpenGLWidget gl;
	QSvgRenderer svg(QByteArray("<svg xmlns='http://www.w3.org/2000/svg' width='4' height='4'/>"));
	qInfo() << qVersion() << app.platformName() << svg.isValid()
		<< QSslSocket::availableBackends() << QImageReader::supportedImageFormats();
	return svg.isValid() ? 0 : 1;
}
