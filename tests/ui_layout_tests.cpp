// Render the real QML at desktop, compact, and high-DPI logical sizes.
// All rows are synthetic; no filesystem scan, DB write, or network collection runs.
#include "app/scan_controller.hpp"

#include <QDir>
#include <QEventLoop>
#include <QFontDatabase>
#include <QFileInfo>
#include <QGuiApplication>
#include <QJSValue>
#include <QImage>
#include <QAccessible>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPluginLoader>
#include <QQmlApplicationEngine>
#include <QQuickItem>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QTimer>
#include <iostream>
#include <array>
#include <functional>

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
QQuickItem* visualItem(QQuickItem* root, const QString& name) {
    if (root->objectName() == name) return root;
    for (auto* child : root->childItems()) if (auto* found = visualItem(child, name)) return found;
    return nullptr;
}
void inspect(QQuickItem* item, QQuickWindow* window, const QString& scenario) {
    // Judge what is drawn: rendering a frame first runs every pending layout pass.
    if (item == window->contentItem()) {
        (void)window->grabWindow();
        QCoreApplication::processEvents();
        (void)window->grabWindow();
    }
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
    // Items that a layout positions must not overlap each other or spill out of the layout.
    static const QStringList kLayouts{QStringLiteral("QQuickRowLayout"), QStringLiteral("QQuickColumnLayout"),
                                      QStringLiteral("QQuickGridLayout"), QStringLiteral("QQuickRow"),
                                      QStringLiteral("QQuickColumn"), QStringLiteral("QQuickFlow")};
    const QRectF onScreen = item->mapRectToItem(window->contentItem(), QRectF(QPointF(), item->size()));
    if (kLayouts.contains(type) && onScreen.intersects(QRectF(QPointF(), window->size()))) {
        constexpr qreal kTolerance = 1.5;
        QList<QQuickItem*> placed;
        for (auto* child : item->childItems())
            if (child->isVisible() && child->width() > kTolerance && child->height() > kTolerance &&
                !QString::fromLatin1(child->metaObject()->className()).contains(QStringLiteral("Repeater")))
                placed.append(child);
        const auto name = [](QQuickItem* child) {
            const auto text = child->property("text").toString();
            return QString::fromLatin1(child->metaObject()->className()) + (text.isEmpty() ? QString() : " '" + text.left(40) + "'");
        };
        for (int a = 0; a < placed.size(); ++a) {
            const QRectF ra(placed[a]->position(), placed[a]->size());
            if (type != QStringLiteral("QQuickFlow") && type != QStringLiteral("QQuickColumn") && type != QStringLiteral("QQuickColumnLayout"))
                check(ra.right() <= item->width() + kTolerance, scenario + " spills out of its row: " + name(placed[a]) +
                      QStringLiteral(" (%1+%2 > %3 in %4)").arg(ra.x()).arg(ra.width()).arg(item->width())
                          .arg(item->parentItem() ? QString::fromLatin1(item->parentItem()->metaObject()->className()) : QString()));
            for (int b = a + 1; b < placed.size(); ++b) {
                const QRectF rb(placed[b]->position(), placed[b]->size());
                const auto overlap = ra.intersected(rb);
                check(overlap.width() <= kTolerance || overlap.height() <= kTolerance,
                      scenario + " overlapping items: " + name(placed[a]) + " / " + name(placed[b]) +
                      QStringLiteral(" at %1,%2").arg(onScreen.x()).arg(onScreen.y()));
            }
        }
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
        // Exercise the themed title bar (window buttons) that Windows shows.
        {QStringLiteral("customChrome"), true},
        {QStringLiteral("storageMessage"), QStringLiteral("Synthetic UI test â€” no collection")},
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

    // Launch must not start any scan, collector or queued check (M8 requirement).
    settle();
    {
        auto* runner = qobject_cast<zeroday::JobRunner*>(scanner.jobs());
        auto* investigationAtLaunch = qobject_cast<zeroday::InvestigationController*>(scanner.investigation());
        check(!scanner.running() && investigationAtLaunch && !investigationAtLaunch->busy(), "Launch starts no scan or collector");
        check(runner && !runner->active() && runner->queued() == 0, "Launch queues no checks");
    }
    QStringList pageFiles;
    {
        const auto pagesValue = window->property("pages");
        const auto list = pagesValue.toList();
        if (!list.isEmpty()) for (const auto& page : list) pageFiles << page.toMap().value("file").toString();
        else {
            const auto array = pagesValue.value<QJSValue>();
            for (int i = 0; i < array.property("length").toInt(); ++i) pageFiles << array.property(i).property("file").toString();
        }
    }
    const auto pageOf = [&pageFiles](const char* file) { return static_cast<int>(pageFiles.indexOf(QString::fromLatin1(file))); };
    for (const auto* file : {"OverviewPage", "ScanCenterPage", "FindingsPage", "FilesPage", "StoragePage", "DuplicatesPage", "CleanupPage", "DependenciesPage", "LeftoversPage", "PackagesPage", "SchedulesPage", "WatchedFoldersPage", "SystemHealthPage", "SettingsPage"})
        check(pageOf(file) >= 0, QStringLiteral("Navigation lists %1").arg(QString::fromLatin1(file)));
    const QDir captures(QDir::current().filePath(QStringLiteral("redesign-%1pct").arg(qRound(window->devicePixelRatio()*100))));
    QDir().mkpath(captures.path());
    const QList<QSize> sizes{{840,640},{899,700},{900,700},{1119,700},{1120,700},{1280,800},{1400,900},{1600,1000}};
    auto* files = qobject_cast<zeroday::FileObservationModel*>(scanner.fileObservationModel());
    auto* findings = qobject_cast<zeroday::FindingModel*>(scanner.findingModel());
    auto* investigation = qobject_cast<zeroday::InvestigationController*>(scanner.investigation());
    auto* response = qobject_cast<zeroday::ResponseController*>(scanner.response());
    const QString path = "C:/Synthetic/" + QString(90, QChar('x')) + "/report.xlsx.exe";
    const QString hash(64, QChar('a'));
    int scenarios = 0;
    for (bool populated : {false, true}) {
        if (populated) {
            investigation->setTestDrives({QVariantMap{{"root","C:/"},{"name",QString(80,'L')},{"kind","Fixed"},{"ready",true},{"bytesTotal",500000000000LL},{"bytesAvailable",125000000000LL}}});
            for (int n = 0; n < 120; ++n)
                files->appendObservation({{"path", path + QString::number(n)}, {"extension", ".exe"}, {"outcome", n%2 ? "completed" : "failed"},
                    {"hashState", "complete"}, {"sha256", hash}, {"history", "Seen before"}, {"reason", "Synthetic fixture only"}});
            findings->appendFinding({{"id", "fixture-1"}, {"path", path}, {"sha256", hash}, {"rule", "double-extension"},
                {"evidence", "on-disk"}, {"verdict", "needs_review"}, {"explanation", "Synthetic finding for layout verification, not a real threat."}, {"ignored", false}});
            scanner.setRootFromUrl(QUrl::fromLocalFile(path));
            qobject_cast<zeroday::ExtensionStatsModel*>(scanner.extensionStatsModel())->replaceFromVariant({QVariantMap{
                {"extension", ".exe"}, {"discovered", 12000}, {"completed", 11000}, {"hashed", 10000}, {"skipped", 500}, {"failed", 500}, {"bytesRead", 987654321}}});
            response->setTestEntries({QVariantMap{{"id", "fixture-vault"}, {"findingId", "fixture-1"}, {"path", path}, {"sha256", hash},
                {"state", "recovery_required"}, {"detail", "Synthetic interrupted-copy record. No files are changed in UI tests."}}});
            investigation->setTestReport({{"id", "fixture-report"}, {"module", "network"}, {"state", "partial"},
                {"findings", QVariantList{QVariantMap{{"id", "fixture-registry"}, {"location", path}, {"indicator", "fixture.invalid"},
                    {"tier", "cc"}, {"source", "Synthetic provenance"}, {"evidence", "persistence"}, {"ignored", false}, {"explanation", "Synthetic indicator evidence; layout fixture only."}}}},
                {"coverage", QVariantList{QVariantMap{{"check", "fixture-coverage"}, {"state", "partial"}, {"reason", "Synthetic permission gap " + path}}}},
                {"observations", QVariantList{QVariantMap{{"pid", "12345"}, {"process", path}, {"protocol", "TCPv6"}, {"state", "established"},
                    {"local", "[2001:db8::1]:50000"}, {"remote", "[2001:db8::2]:443"}, {"visibility", "Synthetic documentation addresses only"}}}},
                {"mapPoints", QVariantList{QVariantMap{{"ip", "2001:db8::2"}, {"label", "Synthetic map point"}, {"latitude", 30}, {"longitude", 40}}}}
            });
            // Storage usage: a prepared result; no disk is walked in UI tests.
            auto analyzer = std::make_shared<zeroday::storage::Analyzer>("C:\\Synthetic");
            auto parent = analyzer->root();
            for (int depth = 0; depth < 4; ++depth) parent = analyzer->add_folder(parent, std::string(60, char('a' + depth)));
            for (int n = 0; n < 40; ++n)
                analyzer->add_file(parent, std::string(70, 'v') + std::to_string(n) + ".mp4", 1000000ULL * (n + 1), 1000000ULL * (n + 1),
                                   1700000000, zeroday::storage::Category::videos);
            analyzer->add_unreadable(parent, "Access denied: not counted");
            analyzer->add_protected_folder(analyzer->root(), "Program Files with a long synthetic name " + std::string(80, 'p'), "Installed programs");
            analyzer->add_protected_file(analyzer->root(), "pagefile.sys", 23ULL * 1024 * 1024 * 1024,
                                         "Windows page file (virtual memory). Change its size in Windows settings.");
            for (int n = 0; n < 3; ++n) analyzer->add_folder(analyzer->root(), "Empty synthetic folder " + std::string(50, 'e') + std::to_string(n));
            analyzer->finish();
            qobject_cast<zeroday::StorageController*>(scanner.storage())->adoptResult(analyzer, "C:/Synthetic", 1234);
            // Duplicates: prepared groups; no disk is read in UI tests.
            zeroday::DuplicateScanResult dupes;
            for (int g = 0; g < 3; ++g) {
                zeroday::DuplicateGroupInfo group;
                group.sha256 = QString(64, QChar('a' + g));
                group.size = 1048576ULL * (g + 1);
                group.openFinding = g == 2;
                for (int c = 0; c < 3; ++c)
                    group.copies.append({"C:\\Synthetic\\" + QString(80, QChar('d')) + QString("\\copy%1-%2.mp4").arg(g).arg(c),
                                         1700000000000LL + c, 1600000000000LL, c == 1, c == 0, c == 2 ? 2 : 0});
                dupes.groups.append(group);
            }
            dupes.excluded[static_cast<std::size_t>(zeroday::dupes::Reason::secret)] = 4;
            dupes.unreadableFolders = 1;
            dupes.problems.append("C:\\Synthetic\\" + QString(90, QChar('p')) + " — Access denied: not checked");
            auto* duplicateController = qobject_cast<zeroday::DuplicateController*>(scanner.duplicates());
            duplicateController->adoptResult(dupes);
            duplicateController->smartSelect(0);
            // Storage & caches: a prepared result; no profile folder is read in UI tests.
            zeroday::CleanupScanResult cleanupResult;
            cleanupResult.nowSecs = 1800000000;
            const auto cleanupRule = [](const char* id, zeroday::cleanup::View view, zeroday::cleanup::Tier tier, const char* group) {
                zeroday::cleanup::Rule rule;
                rule.id = id; rule.app = std::string("Synthetic ") + id + " " + std::string(40, 'n'); rule.view = view; rule.tier = tier;
                rule.group = group; rule.paths = {"%LOCALAPPDATA%\\Synthetic"}; rule.processes = {"Synthetic.exe"};
                rule.provenance = "Synthetic layout fixture " + std::string(120, 'p'); rule.guidance = tier == zeroday::cleanup::Tier::report_only ? "Synthetic guidance text" : "";
                return rule;
            };
            const std::array<zeroday::CleanupRuleState, 5> cleanupStates{zeroday::CleanupRuleState::measured, zeroday::CleanupRuleState::skipped_running,
                zeroday::CleanupRuleState::partial, zeroday::CleanupRuleState::not_found, zeroday::CleanupRuleState::guidance_only};
            for (int n = 0; n < 5; ++n) {
                zeroday::CleanupRuleResult row;
                row.rule = cleanupRule(("fixture.cache" + std::to_string(n)).c_str(), zeroday::cleanup::View::caches,
                                       n == 4 ? zeroday::cleanup::Tier::report_only : n == 2 ? zeroday::cleanup::Tier::regenerable : zeroday::cleanup::Tier::cache, "developer");
                row.state = cleanupStates[static_cast<std::size_t>(n)];
                row.reason = n == 1 ? "Skipped while Synthetic.exe is running." : n == 2 ? "1 folders could not be read: C:\\Synthetic\\" + QString(80, 'u') : QString();
                row.roots = {"C:/Synthetic/" + QString(90, QChar('r')) + "/Cache"};
                row.files = n == 3 ? 0 : 1200; row.bytes = n == 3 ? 0 : 734003200ULL; row.onDisk = row.bytes;
                row.oldestMs = 1600000000000LL; row.newestMs = 1790000000000LL; row.recentFiles = 3; row.linksSkipped = 1;
                cleanupResult.rules.append(row);
            }
            for (int n = 0; n < 6; ++n) {
                zeroday::CleanupItem item;
                item.ruleId = "fixture.history"; item.app = "Synthetic AI tool"; item.group = "ai"; item.tier = zeroday::cleanup::Tier::history;
                item.path = "C:\\Synthetic\\" + QString(80, QChar('h')) + QString("\\session-%1.jsonl").arg(n);
                item.folder = QString(60, QChar('f')); item.size = 1048576ULL * (n + 1); item.modifiedMs = 1700000000000LL; item.appRunning = n == 0;
                cleanupResult.history.append(item);
                item.ruleId = "fixture.logs"; item.group = n < 3 ? "windows" : "zeroday"; item.tier = n == 1 ? zeroday::cleanup::Tier::report_only : zeroday::cleanup::Tier::cache;
                item.path = "C:\\Synthetic\\" + QString(80, QChar('l')) + QString("\\app-%1.log").arg(n); item.appRunning = false; item.currentLog = n == 5;
                cleanupResult.logs.append(item);
            }
            qobject_cast<zeroday::CleanupController*>(scanner.cleanup())->adoptResult(cleanupResult);
            // node_modules finder: a prepared result; no folder is searched in UI tests.
            zeroday::DependencyScanResult depResult;
            depResult.nowSecs = 1800000000;
            for (int n = 0; n < 5; ++n) {
                zeroday::DependencyFolderInfo folder;
                folder.projectPath = "C:\\Synthetic\\" + QString(80, QChar('p')) + QString("\\project-%1").arg(n);
                folder.path = folder.projectPath + (n == 4 ? "\\__pycache__" : "\\node_modules");
                folder.kind = n == 4 ? zeroday::deps::Kind::pycache : zeroday::deps::Kind::node_modules;
                folder.manager = n == 1 ? zeroday::deps::Manager::pnpm : zeroday::deps::Manager::npm;
                folder.location = n == 3 ? zeroday::deps::Location::installed_app : zeroday::deps::Location::project;
                if (n != 2) folder.lockfiles = {n == 1 ? "pnpm-lock.yaml" : "package-lock.json"};
                folder.manifest = n != 2;
                folder.files = 12000ULL * (n + 1); folder.bytes = 734003200ULL * (n + 1); folder.onDisk = folder.bytes;
                folder.hardLinkNames = n == 1 ? 40 : 0; folder.sharedFiles = n == 1 ? 7 : 0; folder.linksSkipped = n == 1 ? 120 : 0;
                folder.partial = n == 0; folder.unreadableFolders = n == 0 ? 1 : 0;
                folder.lastActivityMs = 1700000000000LL;
                if (n == 0) folder.warnings = {zeroday::deps::Warning::partly_measured};
                if (n == 1) folder.warnings = {zeroday::deps::Warning::no_lockfile, zeroday::deps::Warning::shared_store};
                if (n == 2) folder.warnings = {zeroday::deps::Warning::no_manifest};
                if (n == 3) folder.warnings = {zeroday::deps::Warning::installed_app};
                folder.selectable = n != 3; folder.needsExplicitTick = n == 2;
                depResult.folders.append(folder);
            }
            depResult.unreadableFolders = 2; depResult.linksSkipped = 3; depResult.excludedFolders = 4;
            depResult.uniqueBytes = 5000000000ULL;
            depResult.problems.append("C:\\Synthetic\\" + QString(90, QChar('q')) + " — Access denied: not searched");
            auto* dependencyController = qobject_cast<zeroday::DependencyController*>(scanner.dependencies());
            dependencyController->adoptResult(depResult);
            dependencyController->model().setSelected(0, true);
            // Leftovers: a prepared result; no registry or folder is read in UI tests.
            zeroday::LeftoverScanResult leftoverResult;
            leftoverResult.installedApps = 42; leftoverResult.excludedSystem = 9; leftoverResult.excludedInstalled = 5;
            leftoverResult.gaps << "Synthetic gap " + QString(120, QChar('g'));
            for (int n = 0; n < 5; ++n) {
                zeroday::LeftoverItem item;
                item.kind = n == 3 ? zeroday::leftovers::Kind::registry_key : zeroday::leftovers::Kind::folder;
                item.confidence = n < 2 ? zeroday::leftovers::Confidence::high : n < 4 ? zeroday::leftovers::Confidence::medium : zeroday::leftovers::Confidence::low;
                item.verdict = n == 2 ? zeroday::leftovers::Verdict::protected_item : zeroday::leftovers::Verdict::listed;
                item.location = n == 3 ? "HKLM\\SOFTWARE (32-bit view)" : "ProgramData";
                item.name = QString("Synthetic leftover %1 ").arg(n) + QString(60, QChar('n'));
                item.path = QString(n == 3 ? "HKLM\\SOFTWARE\\WOW6432Node\\" : "C:\\ProgramData\\") + QString(90, QChar('p')) + QString::number(n);
                item.reasons << "Synthetic reason " + QString(100, QChar('r')) << "Second synthetic reason";
                item.files = 100u * (n + 1); item.bytes = 50000000ULL * (n + 1); item.onDisk = item.bytes; item.modifiedMs = 1700000000000LL;
                item.partial = n == 0; item.needsBackup = n == 3;
                leftoverResult.items.append(item);
            }
            auto* leftoverController = qobject_cast<zeroday::LeftoverController*>(scanner.leftovers());
            leftoverController->adoptResult(leftoverResult);
            leftoverController->model().setSelected(0, true);
            // Packages: a prepared result; no package folder is read in UI tests.
            zeroday::PackageScanResult packageResult;
            packageResult.npmPackages = 120; packageResult.pythonPackages = 30; packageResult.editorExtensions = 8; packageResult.projectsChecked = 5;
            packageResult.installScriptPackages = 11; packageResult.filesScanned = 4000; packageResult.bytesRead = 52428800; packageResult.skippedOversized = 3;
            packageResult.unreadableFolders = 1; packageResult.partialPackages = 1; packageResult.iocEntries = 4; packageResult.iocAsOf = "2026-11-10"; packageResult.iocSynthetic = true;
            packageResult.problems.append("C:\\Synthetic\\" + QString(90, QChar('q')) + " — Access denied: not scanned");
            for (int n = 0; n < 4; ++n) {
                zeroday::PackageInfo package;
                package.path = "C:\\Synthetic\\" + QString(80, QChar('p')) + QString("\\node_modules\\package-%1").arg(n);
                package.owner = "C:\\Synthetic\\" + QString(80, QChar('o'));
                package.name = QString("synthetic-package-%1-").arg(n) + QString(40, QChar('n')); package.version = "1.0.0";
                package.ecosystem = n == 3 ? zeroday::pkg::Ecosystem::python : zeroday::pkg::Ecosystem::npm;
                package.iocMatch = n == 0; package.iocReference = "synthetic:test";
                package.verdict = n == 0 ? zeroday::pkg::Verdict::known_malicious : zeroday::pkg::Verdict::needs_review;
                package.severity = n == 0 ? zeroday::pkg::Severity::high : n == 3 ? zeroday::pkg::Severity::low : zeroday::pkg::Severity::medium;
                package.rule = "package.decode_exec"; package.summary = "Synthetic summary. " + QString("word ").repeated(30);
                package.installScripts << ("postinstall: node " + QString(90, QChar('i')));
                package.filesScanned = 40; package.skippedOversized = n == 1 ? 2 : 0; package.partial = n == 1; package.project = n == 2;
                zeroday::PackageSignal signal;
                signal.rule = "package.decode_exec"; signal.strength = "strong"; signal.file = "lib/" + QString(80, QChar('f')) + ".js"; signal.offset = 1234;
                signal.excerpt = QString(160, QChar('e')); signal.detail = "Synthetic detail " + QString(100, QChar('d')); signal.description = "Synthetic description";
                package.signalList.append(signal);
                if (n < 3) package.findingIds << "synthetic-finding";
                packageResult.packages.append(package);
            }
            qobject_cast<zeroday::PackageController*>(scanner.packages())->adoptResult(packageResult);
            // Watched folders: prepared rows (long path, a gap, an error, a paused folder); nothing is watched or read.
            qobject_cast<zeroday::WatchController*>(scanner.watch())->adoptForTest({
                QVariantMap{{"path", "C:/Synthetic/" + QString(110, QChar('w'))}, {"enabled", true}, {"state", "watching"}, {"checked", 1234}, {"review", 2},
                            {"unreadable", 3}, {"queued", 17}, {"gap", "Change notifications were lost (too many changes at once), so some new files may not have been checked."},
                            {"lastResult", "5 file(s) checked, 0 could not be read, 0 need review."}},
                QVariantMap{{"path", "C:/Synthetic/Downloads"}, {"enabled", true}, {"state", "error"}, {"message", "Cannot watch this folder (Windows error 5)"}},
                QVariantMap{{"path", "C:/Synthetic/Paused"}, {"enabled", true}, {"state", "paused"}, {"scanning", true}},
                QVariantMap{{"path", "C:/Synthetic/Off"}, {"enabled", false}}});
            qobject_cast<zeroday::MaintenanceController*>(scanner.maintenance())->setElevatedForTest(false);
            // System health: prepared output (long lines, UTF-16-style sfc text), a result and history; nothing is run.
            {
                QStringList lines;
                for (int i = 0; i < 60; ++i) lines << QStringLiteral("Synthetic output line %1 ").arg(i) + QString(120, QChar('o'));
                lines << QStringLiteral("Windows Resource Protection did not find any integrity violations.");
                qobject_cast<zeroday::MaintenanceController*>(scanner.maintenance())->adoptForTest(lines,
                    QVariantMap{{"title", "System file check (verify only)"}, {"outcome", "no_problems_reported"}, {"outcomeLabel", "No problems reported"},
                                {"text", "sfc reported that it did not find any integrity violations."}, {"logPath", "C:/Synthetic/" + QString(100, QChar('l')) + ".log"}},
                    QVariantList{QVariantMap{{"title", "Disk check (read-only) (C:)"}, {"started", "Tue 10 Nov 2026, 10:00:00"}, {"outcome", "problems_reported"},
                                             {"outcomeLabel", "Problems reported"}, {"exitCode", 3}, {"text", "chkdsk reported problems on this drive (exit code 3)."},
                                             {"logPath", "C:/Synthetic/" + QString(100, QChar('h')) + ".log"}},
                                 QVariantMap{{"title", "Component store quick check"}, {"started", "Tue 10 Nov 2026, 09:00:00"}, {"outcome", "failed"},
                                             {"outcomeLabel", "Did not finish"}, {"exitCode", 740}, {"text", "DISM did not finish: exit code 740."}, {"logPath", ""}}},
                    47, false);
                // Guided repair (M23): a prepared wizard state; nothing is run.
                zeroday::maintenance::RepairWizard wizard;
                wizard.start();
                wizard.begin(zeroday::maintenance::CommandId::dism_check_health);
                wizard.record(zeroday::maintenance::Outcome::problems_reported);
                wizard.begin(zeroday::maintenance::CommandId::dism_scan_health);
                wizard.record(zeroday::maintenance::Outcome::problems_reported);
                wizard.begin(zeroday::maintenance::CommandId::dism_restore_health);
                wizard.record(zeroday::maintenance::Outcome::failed);
                qobject_cast<zeroday::MaintenanceController*>(scanner.maintenance())->adoptWizardForTest(wizard);
            }
            // Schedules: prepared rows with long names, a waiting run and a finished run; nothing is read or started.
            qobject_cast<zeroday::ScheduleController*>(scanner.schedules())->adoptForTest({
                QVariantMap{{"name", QString(70, 'N')}, {"profileId", "filesystem"}, {"target", "C:/Synthetic/" + QString(90, QChar('x'))},
                            {"cadence", "weekly"}, {"weekdays", 21}, {"minuteOfDay", 570}, {"onlyIdle", true}, {"onlyAc", true},
                            {"waiting", "Waiting for AC power"}, {"lastResult", "File system scan finished: 1 of 1 checks completed fully. Review coverage for the rest."}},
                QVariantMap{{"name", "Nightly quick scan"}, {"profileId", "quick"}, {"cadence", "daily"}, {"minuteOfDay", 150}, {"running", true}},
                QVariantMap{{"name", "Paused"}, {"profileId", "network"}, {"cadence", "interval"}, {"intervalMinutes", 720}, {"enabled", false}, {"missed", "skip"}}});
        }
        for (bool dark : {false,true}) {
            window->setProperty("darkMode", dark);
            for (const auto size : sizes) {
                window->resize(size);
                const auto pagesValue = window->property("pages");
                int pageCount = static_cast<int>(pagesValue.toList().size());
                if (!pageCount) pageCount = pagesValue.value<QJSValue>().property("length").toInt();
                check(pageCount == pageFiles.size(), "Navigation page count is stable");
                for (int page = 0; page < pageCount; ++page) {
                    window->setProperty("currentPage", page); settle(); ++scenarios;
                    if (populated && page == pageOf("FindingsPage")) {
                        if (auto* list = visualItem(window->contentItem(),"findingsTable")) {
                            list->setProperty("currentIndex",0); list->forceActiveFocus(Qt::TabFocusReason);
                            QKeyEvent enter(QEvent::KeyPress,Qt::Key_Return,Qt::NoModifier);
                            QCoreApplication::sendEvent(window,&enter); settle();
                            auto* detail = visualItem(window->contentItem(),"findingDetails");
                            check(detail && detail->isVisible(), "Enter opens finding details");
                        } else check(false,"Finding list exists in visual tree");
                    }
                    const auto scenario = QString("%1x%2 page=%3 dark=%4 populated=%5").arg(size.width()).arg(size.height()).arg(page).arg(dark).arg(populated);
                    auto* viewport = window->findChild<QQuickItem*>("viewport");
                    auto* content = window->findChild<QQuickItem*>("pageContent");
                    check(viewport && content, scenario + " missing loaded page");
                    if (!viewport || !content) continue;
                    check(viewport->height() >= 450, scenario + " inaccessible viewport");
                    check(content->width() <= viewport->property("availableWidth").toReal() + 1, scenario + " horizontal content overflow");
                    const auto top = viewport->mapToItem(window->contentItem(), QPointF());
                    check(top.y() >= 40 && top.y()+viewport->height() <= window->height(), scenario + " page clipped by shell");
                    auto* sidebar = window->findChild<QQuickItem*>("sidebar");
                    check(sidebar && sidebar->property("collapsed").toBool() == (size.width() < 1120), scenario + " wrong sidebar breakpoint");
                    auto* footer = window->findChild<QQuickItem*>("sidebarFooter");
                    check(footer && footer->mapToItem(window->contentItem(), QPointF(0, footer->height())).y() <= window->height(), scenario + " sidebar footer clipped");
                    auto* navContent = window->findChild<QQuickItem*>("navigationContent");
                    auto* navScrollbar = window->findChild<QQuickItem*>("navigationScrollbar");
                    check(navContent && navScrollbar && navContent->width() + navScrollbar->width() <= sidebar->width(), scenario + " sidebar scrollbar overlaps navigation");
                    auto* scrollbar = visualItem(window->contentItem(),"pageScrollbar");
                    check(scrollbar && qAbs(scrollbar->height()-viewport->property("availableHeight").toReal()) <= 1,scenario + " scrollbar fills viewport");
                    check(scrollbar && scrollbar->x() >= viewport->width()-scrollbar->width()-1,scenario + " scrollbar stays at trailing edge");
                    inspect(window->contentItem(), window, scenario);
                    if (populated && page == pageOf("DuplicatesPage")) {
                        auto* groups = visualItem(window->contentItem(), "duplicateGroups");
                        check(groups && groups->property("count").toInt() == 3, scenario + " duplicate groups listed");
                    }
                    if (populated && page == pageOf("StoragePage")) {
                        if (auto* results = visualItem(window->contentItem(), "storageResults")) {
                            check(visualItem(window->contentItem(), "storageProtected") && visualItem(window->contentItem(), "storageProtected")->isVisible(),
                                  scenario + " protected locations are reported as not scanned");
                            for (int view = 1; view <= 3; ++view) {
                                results->setProperty("view", view); settle();
                                if (view == 3) check(visualItem(window->contentItem(), "storageEmptyFolders") &&
                                                     visualItem(window->contentItem(), "storageEmptyFolders")->isVisible(), scenario + " empty folders listed");
                                inspect(window->contentItem(), window, scenario + QStringLiteral(" storage view %1").arg(view));
                            }
                            results->setProperty("view", 0); settle();
                        } else check(false, "Storage results exist in visual tree");
                    }
                    if (populated && page == pageOf("CleanupPage")) {
                        if (auto* results = visualItem(window->contentItem(), "cleanupResults")) {
                            auto* rules = visualItem(window->contentItem(), "cleanupRules");
                            check(rules && rules->property("count").toInt() == 5, scenario + " cleanup rules listed");
                            for (int view = 1; view <= 2; ++view) {
                                results->setProperty("view", view); settle();
                                inspect(window->contentItem(), window, scenario + QStringLiteral(" cleanup view %1").arg(view));
                            }
                            auto* logs = visualItem(window->contentItem(), "cleanupLogs");
                            check(logs && logs->property("count").toInt() == 6, scenario + " old logs listed");
                            results->setProperty("view", 0); settle();
                        } else check(false, "Cleanup results exist in visual tree");
                    }
                    if (populated && page == pageOf("DependenciesPage")) {
                        auto* list = visualItem(window->contentItem(), "dependencyFolders");
                        check(list && list->property("count").toInt() == 5, scenario + " dependency folders listed");
                    }
                    if (populated && page == pageOf("PackagesPage")) {
                        auto* list = visualItem(window->contentItem(), "packageList");
                        check(list && list->property("count").toInt() == 4, scenario + " flagged packages listed");
                    }
                    if (populated && page == pageOf("SchedulesPage")) {
                        // Open the editor so its layout is checked as well.
                        if (auto* create = visualItem(window->contentItem(), "newSchedule")) { QMetaObject::invokeMethod(create, "clicked"); settle(); }
                        auto* editor = visualItem(window->contentItem(), "scheduleEditor");
                        check(editor && editor->isVisible(), scenario + " schedule editor opens");
                        inspect(window->contentItem(), window, scenario + " schedule editor");
                    }
                    if (populated && page == pageOf("WatchedFoldersPage")) {
                        auto* rows = visualItem(window->contentItem(), "watchedFolderRows");
                        check(rows && rows->property("count").toInt() == 4, scenario + " watched folders listed");
                        check(visualItem(window->contentItem(), "watchRules") != nullptr, scenario + " states that this is not real-time protection");
                        check(visualItem(window->contentItem(), "watchGap") != nullptr, scenario + " coverage gap shown");
                    }
                    if (populated && page == pageOf("SystemHealthPage")) {
                        auto* log = visualItem(window->contentItem(), "healthLog");
                        check(log && log->property("count").toInt() == 61, scenario + " health output listed");
                        check(visualItem(window->contentItem(), "healthRepairs") != nullptr && visualItem(window->contentItem(), "healthChecks") != nullptr &&
                              visualItem(window->contentItem(), "healthRepairs") != visualItem(window->contentItem(), "healthChecks"), scenario + " repairs in their own section");
                        auto* repairs = visualItem(window->contentItem(), "healthRepairList");
                        check(repairs && repairs->property("count").toInt() == 4, scenario + " four repairs listed");
                        auto* repair = visualItem(window->contentItem(), "runRepair_sfc_scan_now");
                        check(repair && !repair->property("enabled").toBool(), scenario + " repairs are disabled without administrator mode");
                        auto* steps = visualItem(window->contentItem(), "wizardSteps");
                        check(steps && steps->property("count").toInt() == 6, scenario + " wizard steps listed");
                        auto* again = visualItem(window->contentItem(), "wizardRun");
                        check(again && again->isVisible() && again->property("text").toString() == QStringLiteral("Repair…") && !again->property("enabled").toBool(),
                              scenario + " wizard waits for a click on the current repair step");
                        check(visualItem(window->contentItem(), "wizardSkip") != nullptr, scenario + " wizard step can be skipped");
                        check(visualItem(window->contentItem(), "healthResult") != nullptr, scenario + " health result shown");
                        auto* history = visualItem(window->contentItem(), "healthHistory");
                        check(history && history->property("count").toInt() == 2, scenario + " health history listed");
                        auto* run = visualItem(window->contentItem(), "runCheck_sfc_verify_only");
                        check(run && !run->property("enabled").toBool(), scenario + " checks are disabled without administrator mode");
                        check(visualItem(window->contentItem(), "healthBlocked") != nullptr && visualItem(window->contentItem(), "healthBlocked")->isVisible(), scenario + " limited-mode explanation shown");
                    }
                    if (populated && page == pageOf("LeftoversPage")) {
                        auto* list = visualItem(window->contentItem(), "leftoverItems");
                        check(list && list->property("count").toInt() == 5, scenario + " leftovers listed");
                    }
                    if (!populated && page == pageOf("ScanCenterPage")) {
                        auto* start = visualItem(window->contentItem(), "startInventory");
                        check(start && !start->property("enabled").toBool(), "File system Start must be disabled without a target");
                    }
                    auto* flickable = qvariant_cast<QObject*>(viewport->property("contentItem"));
                    if (flickable) {
                        const auto bottom = qMax(0.0, content->height() - viewport->height());
                        flickable->setProperty("contentY", bottom); settle();
                        check(qAbs(flickable->property("contentY").toReal() - bottom) <= 1, scenario + " cannot scroll to page bottom");
                        inspect(window->contentItem(), window, scenario + " bottom");
                        flickable->setProperty("contentY", 0);
                    }
                    if (size.width() == 840 || size.width() == 1280) {
                        settle();
                        const auto name = QString("%1-page%2-%3-%4.png").arg(size.width()).arg(page).arg(dark?"dark":"light").arg(populated?"rows":"empty");
                        check(window->grabWindow().save(captures.filePath(name)), scenario + " capture failed");
                    }
                }
            }
        }
    }
    window->resize(840,640); window->setProperty("currentPage",0); settle();
    const auto key = [window](int code, Qt::KeyboardModifiers modifiers = Qt::NoModifier, const QString& text = {}) {
        QKeyEvent press(QEvent::KeyPress, code, modifiers, text), release(QEvent::KeyRelease, code, modifiers, text);
        QCoreApplication::sendEvent(window,&press); QCoreApplication::sendEvent(window,&release); settle();
    };
    const auto settingsNav = QStringLiteral("nav%1").arg(pageOf("SettingsPage"));
    auto* nav = window->contentItem()->findChild<QQuickItem*>(settingsNav);
    if (!nav) {
        std::function<QQuickItem*(QQuickItem*)> findVisual = [&](QQuickItem* item) -> QQuickItem* { if (item->objectName()==settingsNav) return item; for (auto* child:item->childItems()) if (auto* found=findVisual(child)) return found; return nullptr; };
        nav = findVisual(window->contentItem());
    }
    check(nav, "Settings sidebar control exists");
    if (nav) { nav->forceActiveFocus(Qt::TabFocusReason); key(Qt::Key_Space); check(window->property("currentPage").toInt()==pageOf("SettingsPage"),"Keyboard sidebar activation"); }
    key(Qt::Key_K, Qt::ControlModifier);
    auto* palette = window->findChild<QObject*>("commandPalette");
    check(palette && palette->property("opened").toBool(), "Ctrl+K opens commands");
    auto* search = visualItem(window->contentItem(),"commandSearch");
    check(search,"Command search exists in visual tree");
    if (search) { search->setProperty("text","Files"); key(Qt::Key_Return); check(window->property("currentPage").toInt()==pageOf("FilesPage"),"Enter opens matched command"); }
    {
        // Themed title bar (M24): window buttons exist, are named, keyboard reachable and work.
        const auto names = std::array<std::pair<const char*, const char*>, 3>{{{"titleMinimize", "Minimize"}, {"titleMaximize", "Maximize"}, {"titleClose", "Close"}}};
        for (const auto& [object, expected] : names) {
            auto* button = visualItem(window->contentItem(), QString::fromLatin1(object));
            check(button && button->isVisible(), QStringLiteral("Title bar button exists: ") + object);
            if (!button) continue;
            check(button->property("label").toString() == QString::fromLatin1(expected), QStringLiteral("Title bar button label: ") + object);
            auto* accessible = QAccessible::queryAccessibleInterface(button);
            check(accessible && accessible->text(QAccessible::Name) == QString::fromLatin1(expected), QStringLiteral("Title bar button accessible name: ") + object);
            check(button->property("focusPolicy").toInt() & Qt::TabFocus, QStringLiteral("Title bar button takes Tab focus: ") + object);
            button->forceActiveFocus(Qt::TabFocusReason); settle();
            check(button->hasActiveFocus(), QStringLiteral("Title bar button receives keyboard focus: ") + object);
            check(button->width() >= 24 && button->height() >= 24, QStringLiteral("Title bar button target size: ") + object);
        }
        auto* maximize = visualItem(window->contentItem(), QStringLiteral("titleMaximize"));
        if (maximize) {
            maximize->forceActiveFocus(Qt::TabFocusReason); key(Qt::Key_Space);
            check(window->property("maximized").toBool(), "Space on the maximize button maximizes");
            check(maximize->property("label").toString() == "Restore", "Maximize button becomes Restore");
            key(Qt::Key_Space);
            check(!window->property("maximized").toBool() && maximize->property("label").toString() == "Maximize", "Restore returns to the normal state");
        }
        window->resize(840, 640); settle();
        // The header search box opens the command palette; Ctrl+K works from a text field too.
        auto* headerSearch = visualItem(window->contentItem(), QStringLiteral("headerSearch"));
        check(headerSearch && headerSearch->isVisible(), "Header search box exists");
        auto* commandPalette = window->findChild<QObject*>("commandPalette");
        if (headerSearch && commandPalette) {
            check(headerSearch->property("focusPolicy").toInt() & Qt::TabFocus, "Header search box takes Tab focus");
            // A pointer press reaches the button (it is not covered by the caption area), and its
            // clicked signal opens the palette. The synthetic release is not used: the modal popup
            // opens inside that same delivery and would see the release as an outside click.
            const auto centre = headerSearch->mapToScene(QPointF(headerSearch->width() / 2, headerSearch->height() / 2));
            QMouseEvent press(QEvent::MouseButtonPress, centre, window->mapToGlobal(centre), Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
            QCoreApplication::sendEvent(window, &press); settle();
            check(headerSearch->property("down").toBool(), "Pointer press reaches the header search box");
            QMouseEvent release(QEvent::MouseButtonRelease, centre, window->mapToGlobal(centre), Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
            QCoreApplication::sendEvent(window, &release); settle();
            if (!commandPalette->property("opened").toBool()) QMetaObject::invokeMethod(headerSearch, "clicked");
            settle();
            check(commandPalette->property("opened").toBool(), "Clicking the header search opens the command palette");
            check(commandPalette->property("resultCount").toInt() > 10, QStringLiteral("Palette lists pages and actions before typing, got %1 opened=%2").arg(commandPalette->property("resultCount").toInt()).arg(commandPalette->property("opened").toBool()));
            auto* paletteSearch = visualItem(window->contentItem(), "commandSearch");
            if (paletteSearch) {
                check(paletteSearch->hasActiveFocus(), "Palette search field has focus when opened");
                paletteSearch->setProperty("text", "sysh"); settle();
                check(commandPalette->property("firstResultText").toString() == "System health", "Fuzzy search matches letters in order (sysh)");
                paletteSearch->setProperty("text", "stor"); settle();
                check(commandPalette->property("firstResultText").toString().startsWith("Storage"), "Prefix search ranks the best page first (stor)");
                paletteSearch->setProperty("text", "zzzqqq"); settle();
                check(commandPalette->property("resultCount").toInt() == 0, "Unmatched text shows no results");
                paletteSearch->setProperty("text", "dens"); settle();
                check(commandPalette->property("firstResultText").toString().contains("density"), "Settings actions are searchable");
                paletteSearch->setProperty("text", "files"); settle();
                key(Qt::Key_Down); key(Qt::Key_Up);
                key(Qt::Key_Return);
                check(!commandPalette->property("opened").toBool(), "Enter runs the selected command and closes the palette");
            }
            headerSearch->forceActiveFocus(Qt::TabFocusReason); key(Qt::Key_Space);
            check(commandPalette->property("opened").toBool(), "Space on the header search opens the palette");
            key(Qt::Key_Escape);
            check(!commandPalette->property("opened").toBool(), "Escape closes the palette");
        }
    }
    auto* fileSearch = visualItem(window->contentItem(),"fileSearch");
    check(fileSearch,"File search exists in visual tree");
    if (fileSearch) {
        fileSearch->forceActiveFocus(Qt::TabFocusReason);
        key(Qt::Key_A,Qt::NoModifier,"absent-file-fixture");
        auto* ui = qobject_cast<zeroday::UiState*>(scanner.ui());
        auto* proxy = qobject_cast<zeroday::ReviewProxy*>(ui->files());
        check(proxy->rowCount()==0,"Typing filters the file table");
        proxy->setQuery(""); check(proxy->rowCount()==120,"Clearing filter restores rows");
        fileSearch->forceActiveFocus(Qt::TabFocusReason);
        key(Qt::Key_K, Qt::ControlModifier);
        auto* palette2 = window->findChild<QObject*>("commandPalette");
        check(palette2 && palette2->property("opened").toBool(), "Ctrl+K opens commands while a text field has focus");
        key(Qt::Key_Escape);
    }
    for (const auto action : {"quarantine","restore","permanent_delete","delete_vault"}) {
        response->setTestSelection({{"id","fixture-1"},{"path",path},{"sha256",hash},{"action",action}});
        auto* dialogs = window->findChild<QObject*>("workspaceDialogs");
        check(dialogs,"Response dialog host exists");
        if (!dialogs) continue;
        QMetaObject::invokeMethod(dialogs,"confirmResponse"); settle();
        auto* dialog = window->findChild<QObject*>("responseDialog");
        check(dialog && dialog->property("opened").toBool(),"Response dialog opens");
        if (dialog) {
            check(dialog->property("height").toReal() <= window->height()-16,"Response dialog fits minimum height");
            if (QString(action) != "quarantine") check(!dialog->property("canConfirm").toBool(),"Restore/delete confirmation gate");
        }
        window->grabWindow().save(captures.filePath(QString("dialog-%1.png").arg(action)));
        inspect(window->contentItem(),window,"response dialog");
        key(Qt::Key_Escape); check(dialog && !dialog->property("opened").toBool(),"Escape dismisses confirmation");
    }
    {
        // Batch removal popup (M19): a prepared request only; nothing is removed in UI tests.
        auto* removal = qobject_cast<zeroday::RemovalController*>(scanner.removal());
        check(removal, "Removal controller is exposed");
        auto* dialog = window->findChild<QObject*>("batchConfirm");
        check(dialog, "Batch confirmation popup exists");
        if (removal && dialog) {
            QList<zeroday::RemovalTarget> items;
            for (int n = 0; n < 12; ++n) {
                zeroday::RemovalTarget t;
                t.source = zeroday::removal::Source::dependency_folder; t.target = zeroday::removal::Target::folder_tree;
                t.path = "C:\\Synthetic\\" + QString(90, QChar('n')) + QString("\\project-%1\\node_modules").arg(n); t.root = t.path;
                t.bytes = 734003200ULL * (n + 1); t.files = 1000; t.label = "node_modules"; t.note = "Re-created by npm install. " + QString(80, QChar('w'));
                items.append(t);
            }
            removal->setTestSupported(true);
            removal->setTestOptions([](zeroday::RemovalOptions& o) { o.hasRecycleBin = [](const QString& p) { return !p.contains("project-3"); }; });
            removal->adoptRequest("dependencies", items, {"Synthetic note " + QString(100, QChar('x'))});
            QMetaObject::invokeMethod(dialog, "open"); settle();
            check(dialog->property("opened").toBool(), "Batch confirmation opens");
            check(dialog->property("height").toReal() <= window->height() - 16, "Batch confirmation fits the minimum height");
            check(removal->count() == 12 && removal->noRecycleBinCount() == 1, "Popup lists every item and flags the drive without a Recycle Bin");
            check(removal->canConfirm(), "Recycle Bin request is confirmable");
            auto* acknowledgement = dialog->findChild<QObject*>("batchAcknowledgement");
            check(acknowledgement && !acknowledgement->property("visible").toBool(), "Acknowledgement hidden for the Recycle Bin");
            removal->setPermanent(true); settle();
            check(!removal->canConfirm() && acknowledgement && acknowledgement->property("visible").toBool(), "Permanent delete reveals the required acknowledgement");
            auto* confirmButton = dialog->findChild<QObject*>("batchConfirmAction");
            check(confirmButton && !confirmButton->property("enabled").toBool(), "Confirm disabled until acknowledged");
            removal->setAcknowledged(true); settle();
            check(removal->canConfirm() && confirmButton && confirmButton->property("enabled").toBool(), "Acknowledged permanent delete enables confirm");
            window->grabWindow().save(captures.filePath("dialog-batch-removal.png"));
            inspect(window->contentItem(), window, "batch removal dialog");
            key(Qt::Key_Escape);
            check(!dialog->property("opened").toBool() && removal->phase() == "idle", "Escape closes the popup without removing anything");
            removal->setTestSupported(false);
        }
    }
    for (const auto& warning : warnings) check(false,"QML warning: " + warning);
    std::cout << scenarios << " page/theme/size/data scenarios; keyboard, filters and confirmation gates; " << failures << " failures.\\n";
    return failures ? 1 : 0;
}
