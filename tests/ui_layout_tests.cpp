// Render the real QML at desktop, compact, and high-DPI logical sizes.
// All rows are synthetic; no filesystem scan, DB write, or network collection runs.
#include "app/scan_controller.hpp"

#include <QDir>
#include <QEventLoop>
#include <QFontDatabase>
#include <QFileInfo>
#include <QGuiApplication>
#include <QImage>
#include <QKeyEvent>
#include <QPluginLoader>
#include <QQmlApplicationEngine>
#include <QQuickItem>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QTimer>
#include <iostream>

namespace {
bool prepareTestRuntime() {
    const QString plugins = QStringLiteral(ZERODAY_TEST_PLUGIN_DIR);
#ifdef Q_OS_WIN
    const QString platform = plugins + QStringLiteral("/platforms/qoffscreen.dll");
#elif defined(Q_OS_MACOS)
    const QString platform = plugins + QStringLiteral("/platforms/libqoffscreen.dylib");
#else
    const QString platform = plugins + QStringLiteral("/platforms/libqoffscreen.so");
#endif
    const QString qml = QStringLiteral(ZERODAY_TEST_QML_DIR);
    if (!QFileInfo::exists(platform) || !QDir(qml).exists()) {
        std::cerr << "UI test Qt kit is unavailable. Reconfigure with scripts/build.ps1 and the installed QtRoot.\n"
                  << "Expected offscreen plugin: " << platform.toStdString() << '\n'
                  << "Expected QML imports: " << qml.toStdString() << '\n';
        return false;
    }
    // Configure before QGuiApplication: otherwise Qt may select the Windows backend
    // or search only the deployed application's platforms/ directory.
    QCoreApplication::setLibraryPaths({plugins});
    qputenv("QT_PLUGIN_PATH", plugins.toUtf8());
    qputenv("QT_QPA_PLATFORM_PLUGIN_PATH", (plugins + QStringLiteral("/platforms")).toUtf8());
    qputenv("QT_QPA_PLATFORM", "offscreen");
    qputenv("QT_QUICK_BACKEND", "software");
    qputenv("QML_IMPORT_PATH", qml.toUtf8());
    // Report dependency errors on stderr before Qt can display a modal startup error.
    QPluginLoader probe(platform);
    if (!probe.load()) {
        std::cerr << "Cannot load the UI test platform: " << probe.errorString().toStdString() << '\n';
        return false;
    }
    return true;
}

QStringList warnings;
int failures = 0;
void check(bool condition, const QString& message) {
    if (!condition) {
        ++failures;
        std::cerr << message.toStdString() << '\n';
    }
}
void settle() {
    QEventLoop loop;
    QTimer::singleShot(80, &loop, &QEventLoop::quit);
    loop.exec();
}
void inspect(QQuickItem* item, QQuickWindow* window, const QString& scenario) {
    if (!item->isVisible()) return;
    const QString type = QString::fromLatin1(item->metaObject()->className());
    if (item->inherits("QQuickLabel")) {
        const auto point = item->mapToItem(window->contentItem(), QPointF());
        const auto text = item->property("text").toString();
        if (item->property("plainDataLabel").toBool()) check(item->property("textFormat").toInt() == 0, "Artifact text must be rendered as plain text");
        check(point.x() >= -1 && point.x() + item->width() <= window->width() + 1,
              scenario + " horizontal overflow: " + text.left(80));
        check(item->property("contentHeight").toReal() <= item->height() + 2,
              scenario + " text height clipped: " + text.left(80));
        // Deliberate ellipses have a nonzero elide mode; everything else must fit.
        if (item->property("elide").toInt() == 3) // Text.ElideNone
            check(item->property("contentWidth").toReal() <= item->width() + 2,
                  scenario + " text width clipped: " + text.left(80));
    }
    for (auto* child : item->childItems()) inspect(child, window, scenario);
}
}

int main(int argc, char** argv) {
    if (!prepareTestRuntime()) return 2;
#ifdef Q_OS_WIN
    qputenv("QT_QPA_FONTDIR", (qEnvironmentVariable("WINDIR") + "/Fonts").toUtf8());
#endif
    QGuiApplication app(argc, argv);
#ifdef Q_OS_WIN
    // The headless plugin does not discover the Windows system font database.
    const QDir fonts(qEnvironmentVariable("WINDIR") + QStringLiteral("/Fonts"));
    for (const auto* name : {"segoeui.ttf", "segoeuib.ttf", "seguisb.ttf"})
        check(QFontDatabase::addApplicationFont(fonts.filePath(QString::fromLatin1(name))) >= 0,
              QStringLiteral("Cannot load test font: ") + QString::fromLatin1(name));
#endif
    QQuickStyle::setStyle(QStringLiteral("Basic"));
    qInstallMessageHandler([](QtMsgType type, const QMessageLogContext&, const QString& message) {
        if (type == QtWarningMsg || type == QtCriticalMsg || type == QtFatalMsg)
            warnings.append(message);
    });
    zeroday::ScanController scanner(false, {});
    QQmlApplicationEngine engine;
    engine.setInitialProperties({
        {QStringLiteral("scanner"), QVariant::fromValue(&scanner)},
        {QStringLiteral("storageReady"), true},
        {QStringLiteral("storageMessage"), QStringLiteral("Synthetic UI test — no collection")},
        {QStringLiteral("storagePath"), QStringLiteral("C:/Synthetic/very-long-directory-name/local-database/zeroday.sqlite3")}
    });
    engine.load(QUrl::fromLocalFile(QStringLiteral(ZERODAY_QML_SOURCE)));
    if (engine.rootObjects().isEmpty()) {
        for (const auto& warning : warnings) std::cerr << warning.toStdString() << '\n';
        return 1;
    }
    auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
    if (!window) return 1;
    if (app.arguments().contains(QStringLiteral("--check-startup"))) {
        settle();
        for (const auto& warning : warnings) check(false, "QML warning: " + warning);
        check(QGuiApplication::platformName() == QStringLiteral("offscreen"), "Test runner did not select offscreen");
        check(!window->grabWindow().isNull(), "Test runner could not render a frame");
        std::cout << "UI test startup: offscreen platform, QML loaded, frame rendered; "
                  << failures << " failures.\n";
        return failures ? 1 : 0;
    }
    const QDir captures(QDir::current().filePath(QStringLiteral("ui-captures-%1pct")
        .arg(qRound(window->devicePixelRatio() * 100))));
    QDir().mkpath(captures.path());
    const QList<QSize> sizes{{360, 640}, {620, 620}, {800, 480}, {1049, 700},
                            {1050, 700}, {1280, 720}, {1440, 900}, {1920, 1080}};
    for (bool populated : {false, true}) {
        if (populated) {
            auto* files = qobject_cast<zeroday::FileObservationModel*>(scanner.fileObservationModel());
            auto* findings = qobject_cast<zeroday::FindingModel*>(scanner.findingModel());
            const QString path = "C:/Synthetic/" + QString(90, QChar('x')) + "/report.xlsx.exe";
            const QString hash(64, QChar('a'));
            files->appendObservation({{"path", path}, {"extension", ".exe"}, {"outcome", "completed"},
                {"hashState", "available"}, {"sha256", hash}, {"history", "seen before"}, {"reason", "Synthetic fixture only"}});
            findings->appendFinding({{"id", "fixture-1"}, {"path", path}, {"sha256", hash},
                {"rule", "double-extension"}, {"evidence", "heuristic"}, {"verdict", "review"},
                {"explanation", "Synthetic long finding explanation for responsive layout verification."}, {"ignored", false}});
            qobject_cast<zeroday::ExtensionStatsModel*>(scanner.extensionStatsModel())->replaceFromVariant({
                QVariantMap{{"extension", ".exe"}, {"discovered", 12000}, {"completed", 12000}, {"hashed", 12000}, {"bytesRead", 987654321}}});
            qobject_cast<zeroday::NetworkObservationModel*>(scanner.networkModel())->replaceRows({
                {{"protocol", "TCPv6"}, {"kind", "connection"}, {"local", "[2001:db8:1234:5678::abcd]:65535"},
                 {"remote", "[2001:db8:9876:5432::ffff]:443"}, {"state", "ESTABLISHED"}, {"pid", "123456"},
                 {"visibility", "Synthetic documentation addresses"}}});
            scanner.setRootFromUrl(QUrl::fromLocalFile(path));
            qobject_cast<zeroday::ResponseController*>(scanner.response())->setTestEntries({
                QVariantMap{{"id", "fixture-vault"}, {"findingId", "fixture-1"}, {"path", path}, {"sha256", hash},
                    {"state", "recovery_required"}, {"detail", "Synthetic interrupted-copy recovery record. No files are changed by this UI test."}}
            });
            qobject_cast<zeroday::InvestigationController*>(scanner.investigation())->setTestReport({
                {"id", "fixture-report"}, {"module", "registry"}, {"state", "partial"},
                {"findings", QVariantList{QVariantMap{{"id", "fixture-registry"}, {"location", path},
                    {"indicator", "fixture.invalid"}, {"tier", "cc"}, {"source", "Synthetic provenance"},
                    {"evidence", "persistence"}, {"ignored", false}, {"explanation", "Synthetic indicator evidence; layout fixture only."}}}},
                {"coverage", QVariantList{QVariantMap{{"check", "registry-com-64"}, {"state", "partial"}, {"reason", "Synthetic permission gap with a long path " + path}}}}
            });
        }
        for (const bool dark : {false, true}) {
            window->setProperty("darkMode", dark);
            for (const auto size : sizes) {
                window->resize(size);
                for (int page = 0; page < 7; ++page) {
                    if (populated) {
                        auto* investigation = qobject_cast<zeroday::InvestigationController*>(scanner.investigation());
                        auto report = investigation->report();
                        report["module"] = page == 3 ? "network" : "registry";
                        report["observations"] = QVariantList{QVariantMap{{"pid", "12345"}, {"process", "C:/Synthetic/Application with a long name/program.exe"},
                            {"protocol", "TCPv6"}, {"state", "established"}, {"local", "[2001:db8::1]:50000"}, {"remote", "[2001:db8::2]:443"}}};
                        report["mapPoints"] = QVariantList{QVariantMap{{"ip", "Synthetic endpoint"}, {"label", "Synthetic layout location"}, {"latitude", 30}, {"longitude", 40}}};
                        report["mapSource"] = "Synthetic layout fixture, not observed traffic";
                        investigation->setTestReport(report);
                    }
                    window->setProperty("currentPage", page);
                    settle();
                    const auto scenario = QStringLiteral("%1x%2 page=%3 dark=%4 populated=%5")
                        .arg(size.width()).arg(size.height()).arg(page).arg(dark).arg(populated);
                    auto* viewport = window->findChild<QQuickItem*>(QStringLiteral("viewport"));
                    auto* content = window->findChild<QQuickItem*>(QStringLiteral("pageContent"));
                    check(viewport && content, scenario + " missing viewport");
                    if (!viewport || !content) continue;
                    check(viewport->height() >= 100, scenario + " inaccessible vertical viewport");
                    check(qAbs(content->width() - viewport->property("availableWidth").toReal()) <= 1,
                          scenario + " content does not fit viewport");
                    inspect(window->contentItem(), window, scenario);
                    auto* hero = window->findChild<QQuickItem*>(QStringLiteral("hero"));
                    auto* cta = window->findChild<QQuickItem*>(QStringLiteral("chooseFolderHero"));
                    if (cta && hero && cta->isVisible()) {
                        const auto bottom = cta->mapToItem(hero, QPointF(0, cta->height())).y();
                        check(bottom <= hero->height() - 10, scenario + " hero action is clipped");
                    }
                    auto* sidebar = window->findChild<QQuickItem*>(QStringLiteral("sidebar"));
                    auto* navigation = window->findChild<QQuickItem*>(QStringLiteral("compactNavigation"));
                    check(sidebar->isVisible() != navigation->isVisible(), scenario + " navigation unavailable");
                    if (!populated && page == 0 && !dark)
                        check(!window->findChild<QObject*>(QStringLiteral("startInventory"))->property("enabled").toBool(),
                              scenario + " start action enabled without selection");
                    if ((size.width() == 360 || size.width() == 1280 || size.width() == 1440) &&
                        ((!populated && page == 0) || (populated && (page == 2 || page == 3)))) {
                        auto* flickable = qvariant_cast<QObject*>(viewport->property("contentItem"));
                        if (populated && flickable) {
                            flickable->setProperty("contentY", qMax(0.0, content->height() - viewport->height()));
                            settle();
                        }
                        const auto filename = QStringLiteral("%1x%2-page%3-%4-%5.png")
                            .arg(size.width()).arg(size.height()).arg(page)
                            .arg(dark ? "dark" : "light").arg(populated ? "rows" : "empty");
                        check(window->grabWindow().save(captures.filePath(filename)), scenario + " capture failed");
                        if (flickable) {
                            flickable->setProperty("contentY", 0); settle();
                            if (populated) check(window->grabWindow().save(captures.filePath("top-" + filename)), scenario + " top capture failed");
                        }
                    }
                    if (page == 0) {
                        auto* flickable = qvariant_cast<QObject*>(viewport->property("contentItem"));
                        auto* footer = window->findChild<QQuickItem*>(QStringLiteral("footer"));
                        check(flickable && footer, scenario + " missing scrolling content");
                        if (flickable && footer) {
                            flickable->setProperty("contentY", qMax(0.0, content->height() - viewport->height()));
                            settle();
                            const auto footerBottom = footer->mapToItem(viewport, QPointF(0, footer->height())).y();
                            check(footerBottom <= viewport->height() + 1 && footerBottom > 0,
                                  scenario + " cannot reach page bottom by scrolling");
                            flickable->setProperty("contentY", 0);
                        }
                    }
                }
            }
        }
    }
    window->resize(360, 640);
    window->setProperty("currentPage", 0);
    settle();
    auto* navigation = window->findChild<QQuickItem*>(QStringLiteral("compactNavigation"));
    navigation->forceActiveFocus(Qt::TabFocusReason);
    const auto key = [window](int code) {
        QKeyEvent press(QEvent::KeyPress, code, Qt::NoModifier);
        QKeyEvent release(QEvent::KeyRelease, code, Qt::NoModifier);
        QCoreApplication::sendEvent(window, &press);
        QCoreApplication::sendEvent(window, &release);
        settle();
    };
    key(Qt::Key_End);
    check(window->property("currentPage").toInt() == 6, "Keyboard navigation did not reach Settings");
    key(Qt::Key_Home);
    check(window->property("currentPage").toInt() == 0, "Keyboard navigation did not reach Overview");
    key(Qt::Key_Space);
    key(Qt::Key_Down);
    key(Qt::Key_Return);
    check(window->property("currentPage").toInt() == 1, "Compact navigation popup did not select Files");
    auto* response = qobject_cast<zeroday::ResponseController*>(scanner.response());
    auto* confirmation = window->findChild<QObject*>("responseConfirmation");
    check(confirmation, "Response confirmation dialog exists");
    if (confirmation) for (const auto size : {QSize(360, 360), QSize(620, 620), QSize(1280, 720)}) {
        window->resize(size);
        for (const auto* action : {"quarantine", "restore", "permanent_delete"}) {
            response->setTestSelection({{"id", "fixture"}, {"path", "C:/Synthetic/" + QString(100, 'x') + "/selected-file.exe"},
                {"sha256", QString(64, 'a')}, {"action", action}});
            QMetaObject::invokeMethod(confirmation, "open"); settle();
            inspect(window->contentItem(), window, QString("Response dialog %1 at %2").arg(action).arg(size.width()));
            check(confirmation->property("width").toReal() <= size.width() && confirmation->property("height").toReal() <= size.height(), "Response dialog fits viewport");
            QMetaObject::invokeMethod(confirmation, "reject"); settle();
        }
    }
    for (const auto& warning : warnings) check(false, "QML warning: " + warning);
    std::cout << "Checked 224 page/size/theme/data combinations; " << failures << " failures.\n";
    return failures ? 1 : 0;
}
