#include "app/database.hpp"
#include "app/scan_controller.hpp"

#include <QGuiApplication>
#include <QIcon>
#include <QQmlApplicationEngine>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QSGRendererInterface>
#include <QVariant>
#include <QVariantMap>
#include <QDir>
#include <QLockFile>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTimer>

#include <string_view>

namespace {
// Compatibility path for older GPUs, remote sessions and virtual machines where
// the default Direct3D 11 scene graph cannot create a device. Opt-in only.
bool requestsSoftwareRenderer(int argc, char* argv[]) {
    for (int index = 1; index < argc; ++index) {
        if (std::string_view(argv[index]) == "--software-renderer") return true;
    }
    return false;
}
}  // namespace

int main(int argc, char* argv[]) {
    if (requestsSoftwareRenderer(argc, argv)) {
        QQuickWindow::setGraphicsApi(QSGRendererInterface::Software);
    }
    QGuiApplication application(argc, argv);
    QCoreApplication::setOrganizationName(QStringLiteral("ZeroDayScanner"));
    QCoreApplication::setApplicationName(QStringLiteral("ZeroDayScanner"));
    QCoreApplication::setApplicationVersion(QStringLiteral("0.1.0-dev"));
    QQuickStyle::setStyle(QStringLiteral("Basic"));
    application.setWindowIcon(QIcon(QStringLiteral(":/brand/zeroday.ico")));

    const bool smokeTest = application.arguments().contains("--smoke-test");
    QTemporaryDir smokeDirectory;
    if (smokeTest && !smokeDirectory.isValid()) return 2;
    const auto dataRoot = smokeTest ? smokeDirectory.path() : QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
    QDir().mkpath(dataRoot);
    QLockFile instance(QDir(dataRoot).filePath("instance.lock"));
    instance.setStaleLockTime(0);
    const auto database = instance.tryLock(0) ? zeroday::initialize_database(smokeTest ? dataRoot + "/zeroday.sqlite3" : QString{}) :
        zeroday::DatabaseStatus{false, "Another instance is using this workspace. Close it before scanning or changing files.", {}};
    zeroday::ScanController scanner(database.ready, database.path);
    QQmlApplicationEngine engine;
    engine.setInitialProperties({
        {QStringLiteral("scanner"), QVariant::fromValue(&scanner)},
        {QStringLiteral("storageReady"), database.ready},
        {QStringLiteral("storageMessage"), database.message},
        {QStringLiteral("storagePath"), database.path}
    });
    QObject::connect(&engine, &QQmlApplicationEngine::objectCreationFailed,
                     &application, [] { QCoreApplication::exit(1); }, Qt::QueuedConnection);
    engine.loadFromModule(QStringLiteral("ZeroDayScanner"), QStringLiteral("Main"));
    if (smokeTest) QTimer::singleShot(2500, &application, &QCoreApplication::quit);
    return application.exec();
}
