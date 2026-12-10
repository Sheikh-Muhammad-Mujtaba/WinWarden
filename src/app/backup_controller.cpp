#include "app/backup_controller.hpp"

#include "platform/maintenance_runner.hpp"

#include <QDir>
#include <QFileInfo>
#include <QRegularExpression>
#include <QStorageInfo>

namespace zeroday {
namespace {
QString normalizedDrive(QString value) {
    value = QDir::toNativeSeparators(value.trimmed());
    if (value.size() == 1 && value[0].isLetter()) return value.toUpper() + QLatin1Char(':');
    if (value.size() >= 2 && value[1] == QLatin1Char(':')) return value.left(2).toUpper();
    return {};
}
}

BackupController::BackupController(bool elevated, QObject* parent) : QObject(parent), elevated_(elevated) {
    status_ = tr("No Windows image backup has been started in this session.");
    refreshTargets();
}

bool BackupController::supported() const {
#ifdef Q_OS_WIN
    return true;
#else
    return false;
#endif
}

QString BackupController::targetProblem(const QString& target, const QString& systemDrive) {
    const auto drive = normalizedDrive(target);
    if (drive.isEmpty()) return tr("Choose a mounted destination drive.");
    if (drive.compare(normalizedDrive(systemDrive), Qt::CaseInsensitive) == 0)
        return tr("The backup destination must be different from the Windows system drive.");
    return {};
}

QString BackupController::commandText(const QString& target) {
    const auto drive = normalizedDrive(target);
    if (drive.isEmpty()) return {};
    return QStringLiteral("wbadmin.exe start backup -backupTarget:%1 -allCritical -vssCopy -quiet").arg(drive);
}

void BackupController::refreshTargets() {
    QVariantList next;
    const auto system = systemDriveLetter();
    for (const auto& volume : QStorageInfo::mountedVolumes()) {
        if (!volume.isValid() || !volume.isReady() || volume.isReadOnly()) continue;
        const auto drive = normalizedDrive(volume.rootPath());
        if (!targetProblem(drive, system).isEmpty()) continue;
        next.append(QVariantMap{{"drive", drive}, {"name", volume.displayName()},
                                {"free", QVariant::fromValue<qulonglong>(volume.bytesAvailable())},
                                {"total", QVariant::fromValue<qulonglong>(volume.bytesTotal())}});
    }
    targets_ = next;
    emit targetsChanged();
}

QVariantMap BackupController::describe(const QString& target) const {
    if (!supported()) return {{"ok", false}, {"message", tr("Windows image backup is available only on Windows.")}};
    const auto problem = targetProblem(target, systemDriveLetter());
    if (!problem.isEmpty()) return {{"ok", false}, {"message", problem}};
    return {{"ok", true}, {"target", normalizedDrive(target)}, {"command", commandText(target)},
            {"message", tr("Creates a one-time VSS copy backup of every volume Windows marks critical. Recovery is performed from Windows Recovery Environment; this build has not completed a restore drill.")}};
}

QVariantMap BackupController::start(const QString& target, const QString& confirmedCommand) {
    const auto description = describe(target);
    if (!description.value("ok").toBool()) return description;
    if (!elevated_) return {{"ok", false}, {"message", tr("Restart ZeroDay Scanner as administrator before creating an image backup.")}};
    if (running()) return {{"ok", false}, {"message", tr("A Windows image backup is already running.")}};
    if (confirmedCommand != description.value("command").toString())
        return {{"ok", false}, {"message", tr("The confirmed command changed. Review it again; nothing was started.")}};
    const QString executable = QDir::toNativeSeparators(qEnvironmentVariable("SystemRoot") + QStringLiteral("/System32/wbadmin.exe"));
    if (!QFileInfo::exists(executable)) return {{"ok", false}, {"message", tr("Windows Backup (wbadmin.exe) is unavailable on this computer.")}};
    log_.clear(); emit logChanged();
    auto* process = new QProcess(this);
    process_ = process;
    process->setProgram(executable);
    process->setArguments({QStringLiteral("start"), QStringLiteral("backup"),
                           QStringLiteral("-backupTarget:%1").arg(normalizedDrive(target)),
                           QStringLiteral("-allCritical"), QStringLiteral("-vssCopy"), QStringLiteral("-quiet")});
    process->setProcessChannelMode(QProcess::MergedChannels);
    connect(process, &QProcess::readyRead, this, &BackupController::appendOutput);
    connect(process, &QProcess::errorOccurred, this, [this](QProcess::ProcessError) {
        status_ = tr("Windows image backup could not be started: %1").arg(process_ ? process_->errorString() : QString{});
        emit changed();
    });
    connect(process, qOverload<int, QProcess::ExitStatus>(&QProcess::finished), this,
            [this, process](int code, QProcess::ExitStatus state) {
        appendOutput();
        status_ = state == QProcess::NormalExit && code == 0
            ? tr("Windows reported that the image backup finished successfully.")
            : tr("Windows image backup did not finish successfully (exit code %1). Review the output.").arg(code);
        process->deleteLater(); process_ = nullptr; emit changed();
    });
    process->start();
    if (!process->waitForStarted(3000)) {
        status_ = tr("Windows image backup could not be started: %1").arg(process->errorString());
        process->deleteLater(); process_ = nullptr; emit changed();
        return {{"ok", false}, {"message", status_}};
    }
    status_ = tr("Windows image backup is running. Keep the destination connected and the computer on AC power.");
    emit changed();
    return {{"ok", true}, {"message", status_}};
}

void BackupController::appendOutput() {
    if (!process_) return;
    const auto lines = QString::fromLocal8Bit(process_->readAll()).split(QRegularExpression(QStringLiteral("[\\r\\n]+")), Qt::SkipEmptyParts);
    log_.append(lines);
    while (log_.size() > 500) log_.removeFirst();
    emit logChanged();
}
}
