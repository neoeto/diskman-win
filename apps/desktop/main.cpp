#include "VolumeModel.h"
#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickStyle>

int main(int argc, char* argv[]) {
    QGuiApplication app(argc, argv);
    app.setOrganizationName("DiskMan");
    app.setApplicationName("DiskMan");
    app.setApplicationVersion("0.1.0");
    QQuickStyle::setStyle("Basic");
    VolumeModel volumes;
    QQmlApplicationEngine engine;
    engine.rootContext()->setContextProperty("volumeModel", &volumes);
    QObject::connect(&engine, &QQmlApplicationEngine::objectCreationFailed,
                     &app, [] { QCoreApplication::exit(1); }, Qt::QueuedConnection);
    engine.loadFromModule("DiskMan", "Main");
    volumes.refresh();
    return app.exec();
}
