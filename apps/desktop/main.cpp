#include "VolumeModel.h"
#include "ScanModel.h"
#include "CleanupModel.h"
#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QTimer>
#include <QDebug>
#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <QJSValue>
#include <cmath>

namespace {
// Drive the same chart hit-test used by the pointer, without moving the user's cursor.
bool hoverFirstChartRegion(QObject* chart, bool sunburst) {
    const auto value = chart->property("marks");
    const auto js = value.value<QJSValue>();
    if (!js.isArray() || js.property("length").toInt() == 0) {
        qWarning() << "No chart marks" << js.isArray() << js.property("length").toInt()
                   << chart->property("width") << chart->property("height");
        return false;
    }
    const auto mark = js.property(0);
    const auto get = [&mark](const char* key) { return mark.property(key).toNumber(); };
    double x = get("x") + get("w") / 2, y = get("y") + 10;
    if (sunburst) {
        const auto a = (get("a") + get("b")) / 2;
        const auto r = (get("r0") + get("r1")) / 2;
        x = get("cx") + std::cos(a) * r;
        y = get("cy") + std::sin(a) * r;
    } else y = get("y") + std::min(10.0, get("h") / 2);
    const auto invoked = QMetaObject::invokeMethod(chart, "move", Q_ARG(QVariant, QVariant(x)), Q_ARG(QVariant, QVariant(y)));
    const auto hovered = chart->property("hoveredRow").toInt();
    if (!invoked || hovered < 0) qWarning() << "Chart hover failed" << invoked << hovered << x << y;
    return invoked && hovered >= 0;
}
}

int main(int argc, char* argv[]) {
    QGuiApplication app(argc, argv);
    app.setOrganizationName("DiskMan");
    app.setApplicationName("DiskMan");
    app.setApplicationVersion("0.1.0");
    QQuickStyle::setStyle("Basic");
    const auto args = app.arguments();
    const bool cleanupSmoke = args.size() >= 2 && args[1] == "--cleanup-smoke";
    std::unique_ptr<QTemporaryDir> cleanupFixture;
    auto rules = diskman::defaultCleanupRules();
    if (cleanupSmoke) {
        cleanupFixture = std::make_unique<QTemporaryDir>();
        if (!cleanupFixture->isValid() || rules.empty()) return 8;
        // A test-owned temporary fixture; never scan actual caches in smoke mode.
        for (std::size_t i = 0; i < rules.size(); ++i) {
            const auto path = cleanupFixture->filePath(QString::number(i));
            if (!QDir().mkpath(path)) return 8;
            QFile file(QDir(path).filePath("fixture.tmp"));
            if (!file.open(QIODevice::WriteOnly) || file.write("DiskMan test data") < 0) return 8;
            file.close();
            rules[i].root = QDir::toNativeSeparators(path).toStdWString();
            rules[i].minAgeDays = 0;
        }
    }
    VolumeModel volumes;
    ScanModel scans;
    CleanupModel cleaner(std::move(rules));
    QQmlApplicationEngine engine;
    engine.rootContext()->setContextProperty("volumeModel", &volumes);
    engine.rootContext()->setContextProperty("scanModel", &scans);
    engine.rootContext()->setContextProperty("cleanupModel", &cleaner);
    QObject::connect(&engine, &QQmlApplicationEngine::objectCreationFailed,
                     &app, [] { QCoreApplication::exit(1); }, Qt::QueuedConnection);
    engine.loadFromModule("DiskMan", "Main");
    volumes.refresh();
    // Developer-only smoke test: exercise the same models and QML as the UI.
    if (cleanupSmoke && !engine.rootObjects().isEmpty()) {
        auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
        if (!window) return 8;
        window->setProperty("cleanupMode", true);
        QTimer::singleShot(15000, &app, [&app] { app.exit(9); });
        QObject::connect(&cleaner, &CleanupModel::changed, &app, [&cleaner, window, &app, args] {
            if (cleaner.busy() || window->property("cleanupSmokeDone").toBool()) return;
            window->setProperty("cleanupSmokeDone", true);
            if (!cleaner.ready() || cleaner.selectedCount() != 0) { app.exit(10); return; }
            cleaner.setSelected(0, true);
            if (cleaner.selectedCount() != 1) { app.exit(11); return; }
            cleaner.selectPreview(0);
            auto* dialog = window->findChild<QObject*>("cleanupConfirmDialog");
            if (!dialog || !QMetaObject::invokeMethod(dialog, "open")) { app.exit(13); return; }
            QTimer::singleShot(250, &app, [dialog, &cleaner, window, &app, args] {
                if (!dialog->property("visible").toBool() || !QMetaObject::invokeMethod(dialog, "reject")) { app.exit(14); return; }
                cleaner.setSelected(0, false);
                QTimer::singleShot(400, &app, [window, &app, args] {
                    if (args.size() >= 3 && !window->grabWindow().save(args[2])) app.exit(12);
                    else { qInfo() << "DiskMan cleanup preview/confirmation smoke test passed (fixture only; no cleanup)"; app.exit(0); }
                });
            });
        });
        QTimer::singleShot(0, &app, [&cleaner] { cleaner.scan(); });
    }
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
                // Hidden smoke-test windows may defer polish until the first grab.
                window->grabWindow();
                auto* chart = window->findChild<QObject*>("analysisChart");
                auto* page = window->findChild<QObject*>("analysisPage");
                if (!chart || !page || !hoverFirstChartRegion(chart, false)) { qWarning() << "Chart/page available:" << bool(chart) << bool(page); app.exit(15); return; }
                QTimer::singleShot(400, &app, [window, chart, page, &app, args] {
                    if (!chart->property("tooltipReady").toBool()) { app.exit(16); return; }
                    if (args.size() >= 4 && !window->grabWindow().save(args[3])) { app.exit(6); return; }
                    page->setProperty("sunburstMode", true);
                    QTimer::singleShot(150, &app, [window, chart, &app, args] {
                        if (!chart->property("sunburst").toBool() || !hoverFirstChartRegion(chart, true)) { app.exit(17); return; }
                        QTimer::singleShot(400, &app, [window, chart, &app, args] {
                            if (!chart->property("tooltipReady").toBool()) { app.exit(18); return; }
                            if (args.size() >= 5 && !window->grabWindow().save(args[4])) { app.exit(6); return; }
                            qInfo() << "DiskMan analysis smoke test passed (treemap, sunburst, hover hints)";
                            app.exit(0);
                        });
                    });
                });
            });
        });
        QTimer::singleShot(0, &app, [&scans, args] { scans.startScan(args[2]); });
    }
    return app.exec();
}
