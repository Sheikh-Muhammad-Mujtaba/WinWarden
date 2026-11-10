#pragma once
#include "core/maintenance.hpp"
#include "core/repair_wizard.hpp"
#include "platform/maintenance_runner.hpp"

#include <QMutex>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QStringList>
#include <QThread>
#include <QUrl>
#include <QVariantList>
#include <QVariantMap>
#include <atomic>
#include <functional>
#include <memory>
#include <optional>
#include <string>

namespace zeroday {

// System health page (PLAN.md section 14). M22: the four READ-ONLY Windows checks from the fixed
// allow-list (core/maintenance.hpp), run directly from the elevated app with live output. M23: the
// four REPAIRS (RestoreHealth, sfc /scannow, chkdsk /f and /r) through a separate entry point
// (runRepair) that needs a confirmation naming the exact command, plus the guided wizard.
// Anything starts only from an explicit call by the user (a button); nothing starts at launch, from
// a schedule, the tray or a watched folder. Each run writes an app-owned log file and a
// `maintenance_runs` row. Only one tool runs at a time. Repairs cannot be stopped once they work
// (chkdsk only before it starts checking) and are never ended by a time or output limit.
class MaintenanceController final : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool available READ available CONSTANT)
    Q_PROPERTY(bool supported READ supported CONSTANT)
    Q_PROPERTY(bool elevated READ elevated CONSTANT)
    Q_PROPERTY(bool running READ running NOTIFY changed)
    Q_PROPERTY(bool repairRunning READ repairRunning NOTIFY changed)
    Q_PROPERTY(bool canRun READ canRun NOTIFY changed)
    Q_PROPERTY(bool canStop READ canStop NOTIFY changed)
    Q_PROPERTY(QString stopNote READ stopNote NOTIFY changed)
    Q_PROPERTY(QString blockedReason READ blockedReason NOTIFY changed)
    Q_PROPERTY(QVariantList commands READ commands CONSTANT)
    Q_PROPERTY(QVariantList repairs READ repairs CONSTANT)
    Q_PROPERTY(QStringList drives READ drives NOTIFY drivesChanged)
    Q_PROPERTY(QString systemDrive READ systemDrive CONSTANT)
    Q_PROPERTY(QString currentTitle READ currentTitle NOTIFY changed)
    Q_PROPERTY(QString currentCommand READ currentCommand NOTIFY changed)
    Q_PROPERTY(int progress READ progress NOTIFY progressChanged)
    Q_PROPERTY(QStringList logLines READ logLines NOTIFY logChanged)
    Q_PROPERTY(int droppedLines READ droppedLines NOTIFY logChanged)
    Q_PROPERTY(QString status READ status NOTIFY changed)
    Q_PROPERTY(QVariantMap lastResult READ lastResult NOTIFY changed)
    Q_PROPERTY(QString currentLogPath READ currentLogPath NOTIFY changed)
    Q_PROPERTY(QVariantList history READ history NOTIFY historyChanged)
    Q_PROPERTY(QVariantMap wizard READ wizard NOTIFY wizardChanged)
    Q_PROPERTY(QString componentLogPath READ componentLogPath CONSTANT)
    Q_PROPERTY(QString dismLogPath READ dismLogPath CONSTANT)
public:
    MaintenanceController(bool storageReady, QString database, bool elevated, QObject* parent = nullptr);
    ~MaintenanceController() override;

    bool available() const { return ready_; }
    bool supported() const;
    bool elevated() const { return elevated_; }
    bool running() const { return !thread_.isNull(); }
    bool repairRunning() const { return running() && current_repair_; }
    bool canRun() const { return blockedReason().isEmpty() && !running(); }
    bool canStop() const;
    QString stopNote() const;
    QString blockedReason() const;
    QVariantList commands() const;
    QVariantList repairs() const;
    QStringList drives() const { return drives_; }
    QString systemDrive() const { return system_drive_probe_(); }
    QString currentTitle() const { return current_title_; }
    QString currentCommand() const { return current_command_; }
    int progress() const { return progress_; }
    QStringList logLines() const { return log_; }
    int droppedLines() const { return dropped_; }
    QString status() const { return status_; }
    QVariantMap lastResult() const { return last_result_; }
    QString currentLogPath() const { return current_log_; }
    QVariantList history() const { return history_; }
    QVariantMap wizard() const;
    QString componentLogPath() const;
    QString dismLogPath() const;

    // Starts one allow-listed READ-ONLY check. `command` is a stable id such as "sfc_verify_only";
    // `drive` is one letter and only for chkdsk. Returns {ok, message}. Never starts a repair.
    Q_INVOKABLE QVariantMap run(const QString& command, const QString& drive = {});
    // What the confirmation dialog must show for a repair. `request` holds command, drive (chkdsk),
    // sourceKind ("none", "wim", "esd", "folder"), sourcePath and sourceIndex (RestoreHealth).
    // Returns {ok, message} plus command, changes, duration, network, restart, stopping, power,
    // answers, needsUpdateAck, needsRestartAck, systemVolume. Starts nothing.
    Q_INVOKABLE QVariantMap describeRepair(const QVariantMap& request) const;
    // Starts one allow-listed REPAIR. `request` is describeRepair's plus confirmedCommand (the exact
    // text the dialog showed), windowsUpdateAcknowledged, restartAcknowledged and wizard (true when
    // started as the wizard's current step). Everything is validated again here. Returns {ok, message}.
    Q_INVOKABLE QVariantMap runRepair(const QVariantMap& request);
    // Stops the running tool only when that is safe (checks; chkdsk before it starts checking).
    Q_INVOKABLE void cancel();
    Q_INVOKABLE void refreshDrives();
    Q_INVOKABLE void reloadHistory();
    // Puts the lines shown (a bounded view) on the clipboard.
    Q_INVOKABLE void copyLog() const;
    // Shows an existing log file selected in File Explorer; never opens it.
    Q_INVOKABLE bool revealLog(const QString& path) const;
    // A local path (native separators) from a file dialog URL, for the RestoreHealth source.
    Q_INVOKABLE QString pathFromUrl(const QUrl& url) const;

    // Guided "Repair Windows" wizard. Each step still needs a click: wizardRunCheck runs the current
    // read-only step; a repair step goes through describeRepair/runRepair with wizard=true.
    Q_INVOKABLE void wizardStart();
    Q_INVOKABLE QVariantMap wizardRunCheck();
    Q_INVOKABLE bool wizardSkip();
    Q_INVOKABLE void wizardClose();

    // Tests: replace the process launch, the drive check and the "already running" check.
    void setLaunchResolver(LaunchResolver resolver) { resolver_ = std::move(resolver); }
    void setDriveProbe(std::function<bool(const QString&)> probe) { drive_probe_ = std::move(probe); }
    void setRunningProbe(std::function<QStringList()> probe) { running_probe_ = std::move(probe); }
    void setSystemDriveProbe(std::function<QString()> probe) { system_drive_probe_ = std::move(probe); }
    void setSourceProbe(std::function<QString(const QString&, const QString&)> probe) { source_probe_ = std::move(probe); }
    void setElevatedForTest(bool value) { elevated_ = value; }
    void setLogDirectoryForTest(const QString& path) { log_directory_ = path; }
    // Tests: the fixed stdin answers of the last started run.
    [[nodiscard]] std::string lastInputForTest() const { return last_input_; }
    // Tests: show prepared lines and results without running anything.
    void adoptForTest(const QStringList& lines, const QVariantMap& lastResult, const QVariantList& history, int progress,
                      bool running);
    void adoptWizardForTest(const maintenance::RepairWizard& wizard) { wizard_ = wizard; emit wizardChanged(); }
    [[nodiscard]] bool workerRunningForTest() const { return !thread_.isNull(); }

signals:
    void changed();
    void progressChanged();
    void logChanged();
    void drivesChanged();
    void historyChanged();
    void wizardChanged();
    // Counts and the tool's own result text only; never a path.
    void finished(const QString& title, int outcome, const QString& summary);

private:
    struct Shared {
        QMutex mutex;
        QStringList lines;
        int progress = -1;
        bool work_started = false;
        bool posted = false;
    };
    struct Finished {
        std::string key, drive, text, outcome_name;
        std::optional<std::uint32_t> exit_code;
        maintenance::Outcome outcome{};
        QString log_path;
        bool timed_out = false;
    };
    struct Prepared {
        std::optional<maintenance::ResolvedCommand> command;
        bool system_volume = false;
        QString problem;
    };
    struct LaunchPlan {
        bool repair = false;
        bool wizard = false;
        std::string input;            // fixed stdin answers
        QStringList header;           // extra log header lines (confirmation details)
    };
    QVariantMap refuse(const QString& why);
    QVariantMap runCheck(const QString& command, const QString& drive, bool wizard);
    Prepared prepareRepair(const QVariantMap& request) const;
    QVariantMap launch(const maintenance::ResolvedCommand& command, const LaunchSpec& spec, const LaunchPlan& plan);
    void flush(const std::shared_ptr<Shared>& shared);
    void finishRun(const QString& runId, const QString& title, const Finished& result, bool wizardStep);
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
    std::function<QString()> system_drive_probe_;
    std::function<QString(const QString&, const QString&)> source_probe_;
    QPointer<QThread> thread_;
    std::atomic<bool> cancel_{false};
    std::atomic<bool> abandon_{false};
    std::atomic<bool> work_started_{false};
    bool current_repair_ = false;
    bool work_started_shown_ = false;
    maintenance::CommandId current_id_{};
    QString current_title_, current_command_, current_log_, status_;
    QStringList log_;
    int dropped_ = 0;
    int progress_ = -1;
    QVariantMap last_result_;
    QVariantList history_;
    maintenance::RepairWizard wizard_;
    std::string last_input_;
};

} // namespace zeroday
