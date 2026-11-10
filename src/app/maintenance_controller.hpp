#pragma once
#include "core/maintenance.hpp"
#include "platform/maintenance_runner.hpp"

#include <QMutex>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QStringList>
#include <QThread>
#include <QVariantList>
#include <QVariantMap>
#include <atomic>
#include <functional>
#include <memory>
#include <optional>
#include <string>

namespace zeroday {

// System health page (PLAN.md section 14, M22): runs the four READ-ONLY Windows checks from the
// fixed allow-list (core/maintenance.hpp) directly from the elevated app and streams their output.
// Nothing here repairs anything: RestoreHealth, `sfc /scannow` and `chkdsk /f` or `/r` are not
// reachable from this class. A check starts only from an explicit call by the user (a button);
// nothing starts at launch, from a schedule, or from the tray. Each run writes an app-owned log
// file and a `maintenance_runs` row. Only one run at a time.
class MaintenanceController final : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool available READ available CONSTANT)
    Q_PROPERTY(bool supported READ supported CONSTANT)
    Q_PROPERTY(bool elevated READ elevated CONSTANT)
    Q_PROPERTY(bool running READ running NOTIFY changed)
    Q_PROPERTY(bool canRun READ canRun NOTIFY changed)
    Q_PROPERTY(QString blockedReason READ blockedReason NOTIFY changed)
    Q_PROPERTY(QVariantList commands READ commands CONSTANT)
    Q_PROPERTY(QStringList drives READ drives NOTIFY drivesChanged)
    Q_PROPERTY(QString currentTitle READ currentTitle NOTIFY changed)
    Q_PROPERTY(QString currentCommand READ currentCommand NOTIFY changed)
    Q_PROPERTY(int progress READ progress NOTIFY progressChanged)
    Q_PROPERTY(QStringList logLines READ logLines NOTIFY logChanged)
    Q_PROPERTY(int droppedLines READ droppedLines NOTIFY logChanged)
    Q_PROPERTY(QString status READ status NOTIFY changed)
    Q_PROPERTY(QVariantMap lastResult READ lastResult NOTIFY changed)
    Q_PROPERTY(QString currentLogPath READ currentLogPath NOTIFY changed)
    Q_PROPERTY(QVariantList history READ history NOTIFY historyChanged)
    Q_PROPERTY(QString componentLogPath READ componentLogPath CONSTANT)
    Q_PROPERTY(QString dismLogPath READ dismLogPath CONSTANT)
public:
    MaintenanceController(bool storageReady, QString database, bool elevated, QObject* parent = nullptr);
    ~MaintenanceController() override;

    bool available() const { return ready_; }
    bool supported() const;
    bool elevated() const { return elevated_; }
    bool running() const { return !thread_.isNull(); }
    bool canRun() const { return blockedReason().isEmpty() && !running(); }
    QString blockedReason() const;
    QVariantList commands() const;
    QStringList drives() const { return drives_; }
    QString currentTitle() const { return current_title_; }
    QString currentCommand() const { return current_command_; }
    int progress() const { return progress_; }
    QStringList logLines() const { return log_; }
    int droppedLines() const { return dropped_; }
    QString status() const { return status_; }
    QVariantMap lastResult() const { return last_result_; }
    QString currentLogPath() const { return current_log_; }
    QVariantList history() const { return history_; }
    QString componentLogPath() const;
    QString dismLogPath() const;

    // Starts one allow-listed check. `command` is a stable id such as "sfc_verify_only"; `drive`
    // is one letter and only for chkdsk. Returns {ok, message}. Nothing else can be started.
    Q_INVOKABLE QVariantMap run(const QString& command, const QString& drive = {});
    // Stops the running read-only check; Windows is not changed by stopping it.
    Q_INVOKABLE void cancel();
    Q_INVOKABLE void refreshDrives();
    Q_INVOKABLE void reloadHistory();
    // Puts the lines shown (a bounded view) on the clipboard.
    Q_INVOKABLE void copyLog() const;
    // Shows an existing log file selected in File Explorer; never opens it.
    Q_INVOKABLE bool revealLog(const QString& path) const;

    // Tests: replace the process launch, the drive check and the "already running" check.
    void setLaunchResolver(LaunchResolver resolver) { resolver_ = std::move(resolver); }
    void setDriveProbe(std::function<bool(const QString&)> probe) { drive_probe_ = std::move(probe); }
    void setRunningProbe(std::function<QStringList()> probe) { running_probe_ = std::move(probe); }
    void setElevatedForTest(bool value) { elevated_ = value; }
    void setLogDirectoryForTest(const QString& path) { log_directory_ = path; }
    // Tests: show prepared lines and results without running anything.
    void adoptForTest(const QStringList& lines, const QVariantMap& lastResult, const QVariantList& history, int progress,
                      bool running);
    [[nodiscard]] bool workerRunningForTest() const { return !thread_.isNull(); }

signals:
    void changed();
    void progressChanged();
    void logChanged();
    void drivesChanged();
    void historyChanged();
    // Counts and the tool's own result text only; never a path.
    void finished(const QString& title, int outcome, const QString& summary);

private:
    struct Shared {
        QMutex mutex;
        QStringList lines;
        int progress = -1;
        bool posted = false;
    };
    struct Finished {
        std::string key, drive, text, outcome_name;
        std::optional<std::uint32_t> exit_code;
        maintenance::Outcome outcome{};
        QString log_path;
        bool timed_out = false;
    };
    void flush(const std::shared_ptr<Shared>& shared);
    void finishRun(const QString& runId, const QString& title, const Finished& result);
    void appendLines(const QStringList& lines);
    bool insertRun(const QString& id, const QString& key, const QString& drive, const QString& started, const QString& logPath);
    void updateRun(const QString& id, const QString& state, const Finished& result);
    QString logDirectory() const;

    bool ready_ = false, elevated_ = false;
    QString database_, log_directory_;
    QStringList drives_;
    LaunchResolver resolver_;
    std::function<bool(const QString&)> drive_probe_;
    std::function<QStringList()> running_probe_;
    QPointer<QThread> thread_;
    std::atomic<bool> cancel_{false};
    QString current_title_, current_command_, current_log_, status_;
    QStringList log_;
    int dropped_ = 0;
    int progress_ = -1;
    QVariantMap last_result_;
    QVariantList history_;
};

} // namespace zeroday
