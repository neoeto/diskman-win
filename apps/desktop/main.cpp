#include "VolumeModel.h"
#include "ScanModel.h"
#include "CleanupModel.h"
#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QQuickItem>
#include <QColor>
#include <QTimer>
#include <QDebug>
#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <QJSValue>
#include <cmath>

namespace {
QQuickItem* findVisualItem(QQuickItem* root, const QString& name) {
    if (!root) return nullptr;
    if (root->objectName() == name) return root;
    for (auto* child : root->childItems())
        if (auto* item = findVisualItem(child, name)) return item;
    return nullptr;
}

bool verifyComboColors(QQuickWindow* window, bool dark) {
    const auto ink = QColor(dark ? "#f2f4f8" : "#172134");
    const auto selection = QColor(dark ? "#293b58" : "#dce9ff");
    for (int index = 0; index < 2; ++index) {
        auto* option = findVisualItem(window->contentItem(), QStringLiteral("scanEngineChoiceOption%1").arg(index));
        if (!option || !option->isVisible()) return false;
        auto* label = option->property("contentItem").value<QObject*>();
        auto* background = option->property("background").value<QObject*>();
        if (!label || !background || label->property("color").value<QColor>() != ink ||
            option->property("chosen").toBool() != (index == 1)) return false;
        if (index == 1 && background->property("color").value<QColor>() != selection) return false;
    }
    return true;
}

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
    app.setApplicationVersion(QString::fromLatin1(DISKMAN_RELEASE_VERSION));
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
    if (args.size() >= 3 && args[1] == "--analysis-controls-smoke" && !engine.rootObjects().isEmpty()) {
        auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
        if (!window) return 50;
        window->setProperty("analysisMode", true);
        window->setProperty("dark", false);
        scans.setMftMode(true);
        auto* page = window->findChild<QObject*>("analysisPage");
        auto* input = window->findChild<QObject*>("analysisPathInput");
        auto* button = window->findChild<QObject*>("startScanButton");
        auto* choice = window->findChild<QObject*>("scanEngineChoice");
        auto* popup = choice ? choice->property("popup").value<QObject*>() : nullptr;
        if (!page || !input || !button || !popup) return 50;
        const auto path = QDir::toNativeSeparators(QDir(args[2]).absolutePath());
        QTimer::singleShot(15000, &app, [&app] { app.exit(51); });
        QTimer::singleShot(0, &app, [&, window, page, input, button, popup, path] {
            // A native FolderDialog only exposes selectedFolder after an actual selection.
            // Invoke the same handler with a fixture URL without opening a system dialog.
            const auto url = QUrl::fromLocalFile(QDir::fromNativeSeparators(path));
            const bool accepted = QMetaObject::invokeMethod(page, "chooseFolder", Q_ARG(QVariant, QVariant(url)));
            if (!accepted ||
                input->property("text").toString() != path || scans.busy() || !scans.rootPath().isEmpty()) {
                qWarning() << "Folder selection failed:" << accepted << url << input->property("text")
                           << path << scans.busy() << scans.rootPath(); app.exit(52); return;
            }
            QTimer::singleShot(350, &app, [&, window, page, input, button, popup, path] {
                if (scans.busy() || scans.hasResults() || !page->property("pendingPath").toBool() ||
                    !QMetaObject::invokeMethod(popup, "open")) { app.exit(52); return; }
                QTimer::singleShot(350, &app, [&, window, page, input, button, popup, path] {
                    window->grabWindow();
                    if (!verifyComboColors(window, false) || (args.size() >= 4 && !window->grabWindow().save(args[3]))) {
                        qWarning() << "Light dropdown validation failed"; app.exit(53); return;
                    }
                    window->setProperty("dark", true);
                    QTimer::singleShot(350, &app, [&, window, page, input, button, popup, path] {
                        if (!verifyComboColors(window, true) || (args.size() >= 5 && !window->grabWindow().save(args[4]))) {
                            qWarning() << "Dark dropdown validation failed"; app.exit(54); return;
                        }
                        QMetaObject::invokeMethod(popup, "close");
                        QObject::connect(&scans, &ScanModel::changed, &app, [&, page, path] {
                            if (scans.busy() || page->property("controlsSmokeDone").toBool()) return;
                            page->setProperty("controlsSmokeDone", true);
                            if (!scans.hasResults() || scans.rootPath() != path) { app.exit(55); return; }
                            const auto count = scans.count();
                            // Selecting another directory must retain the previous scan until the button is pressed.
                            const auto other = QDir::toNativeSeparators(QDir(path).absoluteFilePath(".."));
                            const auto otherUrl = QUrl::fromLocalFile(QDir::fromNativeSeparators(other));
                            if (!QMetaObject::invokeMethod(page, "chooseFolder", Q_ARG(QVariant, QVariant(otherUrl))) ||
                                scans.busy() || scans.rootPath() != path ||
                                scans.count() != count || !page->property("pendingPath").toBool()) { app.exit(56); return; }
                            qInfo() << "DiskMan scan controls smoke passed (manual start, retained results, light/dark dropdown)";
                            app.exit(0);
                        });
                        if (!QMetaObject::invokeMethod(button, "clicked") || !scans.busy()) { app.exit(55); return; }
                    });
                });
            });
        });
    }
    if (args.size() >= 3 && args[1] == "--mft-smoke" && !engine.rootObjects().isEmpty()) {
        auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
        if (!window) return 40;
        window->setProperty("analysisMode", true);
        window->setProperty("selectedRoot", args[2]);
        scans.setMftMode(true);
        QTimer::singleShot(15000, &app, [&app] { app.exit(41); });
        QObject::connect(&scans, &ScanModel::changed, &app, [&scans, window, &app, args] {
            if (scans.busy() || window->property("mftSmokeDone").toBool()) return;
            window->setProperty("mftSmokeDone", true);
            auto* choice = window->findChild<QObject*>("scanEngineChoice");
            if (!scans.hasResults() || scans.treemap().isEmpty() || !choice ||
                choice->property("currentIndex").toInt() != 1 ||
                !scans.engineSummary().contains(QStringLiteral("已回退标准扫描"))) {
                qWarning() << "MFT fallback smoke failed:" << scans.engineSummary(); app.exit(42); return;
            }
            QTimer::singleShot(400, &app, [window, &app, args] {
                if (args.size() >= 4 && !window->grabWindow().save(args[3])) { app.exit(43); return; }
                qInfo() << "DiskMan MFT folder fallback smoke passed"; app.exit(0);
            });
        });
        QTimer::singleShot(0, &app, [&scans, args] { scans.startScan(args[2]); });
    }
    if(args.size()>=3 && args[1]=="--entry-actions-smoke" && !engine.rootObjects().isEmpty()) {
        auto* window=qobject_cast<QQuickWindow*>(engine.rootObjects().first());if(!window)return 30;
        window->setProperty("analysisMode",true);window->setProperty("selectedRoot",args[2]);
        QTimer::singleShot(15000,&app,[&app]{app.exit(31);});
        QObject::connect(&scans,&ScanModel::changed,&app,[&scans,window,&app,args]{
            if(scans.busy()||window->property("entryActionsSmokeDone").toBool())return;
            window->setProperty("entryActionsSmokeDone",true);
            const auto path=QDir::toNativeSeparators(QDir(args[2]).filePath("sample.pdf"));int row=-1;
            auto roles=scans.roleNames();int pathRole=roles.key("entryPath",0);
            for(int i=0;i<scans.count();++i)if(scans.data(scans.index(i),pathRole).toString()==path){row=i;break;}
            auto* page=window->findChild<QObject*>("analysisPage");
            if(row<0||!page||!QMetaObject::invokeMethod(page,"selectEntry",Q_ARG(QVariant,QVariant(row)),Q_ARG(QVariant,QVariant(path)))||
               !QMetaObject::invokeMethod(page,"showEntryProperties")){app.exit(32);return;}
            QTimer::singleShot(300,&app,[window,page,path,args,&scans,&app]{
                window->grabWindow();auto* dialog=window->findChild<QObject*>("entryPropertiesDialog");
                if(!dialog||!dialog->property("visible").toBool()){app.exit(33);return;}
                if(args.size()>=4&&!window->grabWindow().save(args[3])){app.exit(34);return;}
                QMetaObject::invokeMethod(dialog,"close");
                if(!QMetaObject::invokeMethod(page,"requestRecycle")){app.exit(35);return;}
                QTimer::singleShot(300,&app,[window,page,path,args,&scans,&app]{
                    auto* review=window->findChild<QObject*>("entryRecycleDialog");
                    auto details=page->property("operationDetails");auto map=details.metaType()==QMetaType::fromType<QJSValue>()?details.value<QJSValue>().toVariant().toMap():details.toMap();
                    if(!review||!review->property("visible").toBool()||!map.value("ready").toBool()){qWarning()<<"Recycle review unavailable"<<map;app.exit(36);return;}
                    if(args.size()>=5&&!window->grabWindow().save(args[4])){app.exit(34);return;}
                    if(!QMetaObject::invokeMethod(review,"reject")||!QFile::exists(path)||scans.actionBusy()){app.exit(37);return;}
                    qInfo()<<"DiskMan entry actions smoke test passed (properties, recycle preview, cancel; no deletion)";app.exit(0);
                });
            });
        });
        QTimer::singleShot(0,&app,[&scans,args]{scans.startScan(args[2]);});
    }
    if (args.size() >= 3 && args[1] == "--file-analysis-smoke" && !engine.rootObjects().isEmpty()) {
        auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
        if (!window) return 20;
        window->setProperty("analysisMode",true);
        window->setProperty("selectedRoot",args[2]);
        auto* page = window->findChild<QObject*>("analysisPage");
        if (!page) return 20;
        QTimer::singleShot(15000,&app,[&app]{app.exit(21);});
        auto phase=std::make_shared<int>(0);
        QObject::connect(&scans,&ScanModel::changed,&app,[&scans, window, page, &app, args, phase] {
            if (scans.busy() || scans.filterBusy()) return;
            if (*phase==0) {
                if (!scans.hasResults()) { app.exit(22); return; }
                *phase=1;
                if (!QMetaObject::invokeMethod(page,"openFileAnalysis")) app.exit(22);
            } else if (*phase==1) {
                if (!scans.fileAnalysis() || scans.count()<1 || scans.categories().size()!=static_cast<qsizetype>(diskman::categoryCount)) {app.exit(23);return;}
                *phase=2;
                QTimer::singleShot(400,&app,[&scans,window,page,&app,args] {
                    window->grabWindow();
                    if(args.size()>=4 && !window->grabWindow().save(args[3])) {app.exit(24);return;}
                    // Fixture contains a uniquely named PDF, so combine text and category.
                    page->setProperty("categoryView",false);
                    auto* search=page->findChild<QObject*>("fileSearch");
                    auto* category=page->findChild<QObject*>("fileCategory");
                    if(!search || !category) {app.exit(25);return;}
                    search->setProperty("text","REPORT");
                    category->setProperty("currentIndex",static_cast<int>(diskman::FileCategory::document)+1);
                    if(!QMetaObject::invokeMethod(page,"applyFilter")) app.exit(25);
                });
            } else if (*phase==2) {
                if(scans.count()!=1 || scans.treemap().size()!=1 || !scans.fileAnalysis()) {app.exit(25);return;}
                *phase=3;
                QTimer::singleShot(400,&app,[window,page,&scans,&app,args] {
                    window->grabWindow();
                    if(args.size()>=5 && !window->grabWindow().save(args[4])) {app.exit(24);return;}
                    page->setProperty("sunburstMode",true);
                    QTimer::singleShot(150,&app,[window,&scans,&app,args] {
                        auto* chart=window->findChild<QObject*>("analysisChart");
                        if(!chart || !chart->property("sunburst").toBool() || !hoverFirstChartRegion(chart,true)) {app.exit(27);return;}
                        QTimer::singleShot(400,&app,[window,chart,&scans,&app,args] {
                            if(!chart->property("tooltipReady").toBool()) {app.exit(28);return;}
                            if(args.size()>=6 && !window->grabWindow().save(args[5])) {app.exit(24);return;}
                            scans.leaveFileAnalysis();
                            if(scans.fileAnalysis()) {app.exit(26);return;}
                            qInfo()<<"DiskMan file analysis smoke test passed (category, filters, both charts)";app.exit(0);
                        });
                    });
                });
            }
        });
        QTimer::singleShot(0,&app,[&scans,args]{scans.startScan(args[2]);});
    }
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
