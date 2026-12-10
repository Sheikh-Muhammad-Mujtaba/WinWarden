#include "app/database.hpp"
#include "app/scan_controller.hpp"
#include "app/elevation.hpp"
#include <QSettings>
#include <QApplication>
#include "app/tray.hpp"
#include "app/window_chrome.hpp"
#include <memory>
#include <QIcon>
#include <QQmlApplicationEngine>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QSGRendererInterface>
#include <QVariant>
#include <QVariantMap>
#include <QGuiApplication>
#include <QDir>
#include <QLockFile>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTimer>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <string_view>
#include <thread>
#ifdef Q_OS_WIN
#define NOMINMAX
#include <windows.h>
#endif
namespace {
// Compatibility path for older GPUs, remote sessions and virtual machines where
// the default Direct3D 11 scene graph cannot create a device. Opt-in only.
bool hasArgument(int argc, char* argv[], std::string_view name) {
    for (int index = 1; index < argc; ++index) {
        if (std::string_view(argv[index]) == name) return true;
    }
    return false;
}
bool requestsSoftwareRenderer(int argc, char* argv[]) { return hasArgument(argc, argv, "--software-renderer"); }
// Administrator mode (PLAN.md §17): ask through UAC once at launch unless the user
// turned this off, this is already the relaunched copy, or it is a smoke test.
zeroday::RelaunchResult askForAdministrator(int argc, char* argv[]) {
    QStringList forwarded;
    for (int index = 1; index < argc; ++index) forwarded.append(QString::fromLocal8Bit(argv[index]));
    forwarded.append(QStringLiteral("--elevated-relaunch"));
    return zeroday::relaunchElevated(forwarded);
}
}  // namespace
// How long worker threads get to stop after Quit before the process is ended.
constexpr std::chrono::seconds kShutdownGrace{8};

int main(int argc, char* argv[]) {
    zeroday::hardenDllSearch();
    const bool relaunched = hasArgument(argc, argv, "--elevated-relaunch");
    bool declined = false;
    if (!relaunched && !hasArgument(argc, argv, "--smoke-test") && !hasArgument(argc, argv, "--no-elevate") &&
        !zeroday::isProcessElevated() &&
        QSettings(QStringLiteral("ZeroDayScanner"), QStringLiteral("ZeroDayScanner"))
            .value(QString::fromLatin1(zeroday::kPromptAtLaunchKey), true).toBool()) {
        const auto result = askForAdministrator(argc, argv);
        if (result == zeroday::RelaunchResult::started) return 0;
        declined = result == zeroday::RelaunchResult::declined;
    }
    if (requestsSoftwareRenderer(argc, argv)) {
        QQuickWindow::setGraphicsApi(QSGRendererInterface::Software);
    }
    // QApplication (not QGuiApplication) because the tray icon uses Qt Widgets.
    QApplication application(argc, argv);
    QCoreApplication::setOrganizationName(QStringLiteral("ZeroDayScanner"));
    QCoreApplication::setApplicationName(QStringLiteral("ZeroDayScanner"));
    QCoreApplication::setApplicationVersion(QStringLiteral("0.2.0-preview"));
    QQuickStyle::setStyle(QStringLiteral("Basic"));
    application.setWindowIcon(QIcon(QStringLiteral(":/brand/zeroday.ico")));
    const bool smokeTest = application.arguments().contains("--smoke-test");
    QTemporaryDir smokeDirectory;
    if (smokeTest && !smokeDirectory.isValid()) return 2;
    const auto dataRoot = smokeTest ? smokeDirectory.path() : QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
    QDir().mkpath(dataRoot);
    QLockFile instance(QDir(dataRoot).filePath("instance.lock"));
    instance.setStaleLockTime(0);
    // A relaunched administrator copy waits briefly for the first copy to release the workspace.
    const auto database = instance.tryLock(relaunched ? 15000 : 0) ? zeroday::initialize_database(smokeTest ? dataRoot + "/zeroday.sqlite3" : QString{}) :
        zeroday::DatabaseStatus{false, "Another instance is using this workspace. Close it before scanning or changing files.", {}};
    zeroday::ScanController scanner(database.ready, database.path);
    scanner.elevationState().setDeclined(declined);
    QQmlApplicationEngine engine;
    engine.setInitialProperties({
        {QStringLiteral("scanner"), QVariant::fromValue(&scanner)},
        {QStringLiteral("storageReady"), database.ready},
        {QStringLiteral("storageMessage"), database.message},
        {QStringLiteral("storagePath"), QDir::toNativeSeparators(database.path)},
        // Themed title bar with native caption behaviour; other platforms keep the system frame.
        {QStringLiteral("customChrome"), zeroday::WindowChrome::supported()},
        {QStringLiteral("waitForChrome"), zeroday::WindowChrome::supported()},
        // "Start with Windows" launches with --background: hidden in the tray, never without a tray icon.
        {QStringLiteral("startMinimized"), hasArgument(argc, argv, "--background") && !smokeTest && zeroday::TrayController::available()}
    });
    QObject::connect(&engine, &QQmlApplicationEngine::objectCreationFailed,
                     &application, [] { QCoreApplication::exit(1); }, Qt::QueuedConnection);
    scanner.notificationCenter().setTrayAvailable(!smokeTest && zeroday::TrayController::available());
    engine.loadFromModule(QStringLiteral("ZeroDayScanner"), QStringLiteral("Main"));
    // Install the native caption handling before the window is first shown, then reveal it.
    std::unique_ptr<zeroday::WindowChrome> chrome;
    if (zeroday::WindowChrome::supported() && !engine.rootObjects().isEmpty()) {
        if (auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().first())) {
            chrome = std::make_unique<zeroday::WindowChrome>(window);
            chrome->apply();
            window->setProperty("waitForChrome", false);
        }
    }
    std::unique_ptr<zeroday::TrayController> tray;
    if (!smokeTest && zeroday::TrayController::available() && !engine.rootObjects().isEmpty())
        tray = std::make_unique<zeroday::TrayController>(scanner, engine.rootObjects().first());
    if (smokeTest) QTimer::singleShot(2500, &application, &QCoreApplication::quit);
    // Quit means quit: stop background work as soon as the event loop ends...
    QObject::connect(&application, &QCoreApplication::aboutToQuit, &scanner, [&scanner] { scanner.requestShutdown(); });
    const int code = application.exec();
    // ...and never leave a windowless process behind. Worker threads get a bounded grace
    // period to reach a safe point (SQLite transactions and the removal journal are
    // crash-safe); after that the process ends anyway.
    std::thread([code] {
        std::this_thread::sleep_for(kShutdownGrace);
        std::fputs("ZeroDay Scanner: background work did not stop in time; ending the process.\n", stderr);
#ifdef Q_OS_WIN
        TerminateProcess(GetCurrentProcess(), static_cast<UINT>(code));
#else
        std::_Exit(code);
#endif
    }).detach();
    return code;
}
