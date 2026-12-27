#include "VolumeModel.h"
#include "ScanModel.h"
#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QTimer>
#include <QDebug>

int main(int argc, char* argv[]) {
    QGuiApplication app(argc, argv);
    app.setOrganizationName("DiskMan");
    app.setApplicationName("DiskMan");
    app.setApplicationVersion("0.1.0");
    QQuickStyle::setStyle("Basic");
    VolumeModel volumes;
    ScanModel scans;
    QQmlApplicationEngine engine;
    engine.rootContext()->setContextProperty("volumeModel", &volumes);
    engine.rootContext()->setContextProperty("scanModel", &scans);
    QObject::connect(&engine, &QQmlApplicationEngine::objectCreationFailed,
                     &app, [] { QCoreApplication::exit(1); }, Qt::QueuedConnection);
    engine.loadFromModule("DiskMan", "Main");
    volumes.refresh();
    // Developer-only smoke test: exercise the same models and QML as the UI.
    const auto args = app.arguments();
    if (args.size() >= 3 && args[1] == "--smoke-test" && !engine.rootObjects().isEmpty()) {
        auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
        if (!window) return 2;
        window->setProperty("analysisMode", true);
        window->setProperty("selectedRoot", args[2]);
        QTimer::singleShot(15000, &app, [&app] { app.exit(3); });
        QObject::connect(&scans, &ScanModel::changed, &app, [&scans, window, &app, args] {
            if (scans.busy() || window->property("smokeFinished").toBool()) return;
            window->setProperty("smokeFinished", true);
            if (!scans.hasResults() || scans.count() < 1 || scans.treemap().isEmpty()) {
                qWarning() << "Scan smoke test failed:" << scans.status();
                app.exit(4);
                return;
            }
            const int directories = scans.count();
            scans.showLargest(true);
            const bool largestOk = scans.largest() && scans.count() > 0 && scans.count() <= 100;
            scans.showLargest(false);
            if (!largestOk || scans.count() != directories) { app.exit(5); return; }
            if (scans.canAllocated()) {
                scans.setAllocatedMode(true);
                if (!scans.allocatedMode() || scans.count() != directories) { app.exit(7); return; }
            }
            QTimer::singleShot(400, &app, [window, &app, args] {
                if (args.size() >= 4 && !window->grabWindow().save(args[3])) {
                    qWarning() << "Unable to save smoke-test screenshot";
                    app.exit(6);
                } else {
                    qInfo() << "DiskMan analysis smoke test passed";
                    app.exit(0);
                }
            });
        });
        QTimer::singleShot(0, &app, [&scans, args] { scans.startScan(args[2]); });
    }
    return app.exec();
}
