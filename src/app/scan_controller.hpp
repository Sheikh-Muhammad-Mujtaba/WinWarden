#pragma once

#include "core/domain.hpp"
#include "app/ui_state.hpp"
#include <QElapsedTimer>
#include <QTimer>
#include <condition_variable>
#include <mutex>
#include "app/investigation_controller.hpp"
#include "app/indicator_store.hpp"
#include "app/response_controller.hpp"
#include "app/job_runner.hpp"
#include "app/elevation.hpp"
#include "app/notifications.hpp"
#include "app/storage_controller.hpp"
#include "app/duplicate_controller.hpp"
#include "app/cleanup_controller.hpp"
#include "app/docker_controller.hpp"
#include "app/dependency_controller.hpp"
#include "app/leftover_controller.hpp"
#include "app/package_controller.hpp"
#include "app/removal_controller.hpp"
#include "app/schedule_controller.hpp"
#include "app/watch_controller.hpp"
#include "app/maintenance_controller.hpp"
#include "app/backup_controller.hpp"
#include "app/startup_entry.hpp"

#include <QAbstractListModel>
#include <QDateTime>
#include <QHash>
#include <QPointer>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QString>
#include <QThread>
#include <QUrl>
#include <QVariantMap>

#include <atomic>

class QFileInfo;

namespace zeroday {

class ExtensionStatsModel final : public QAbstractListModel {
    Q_OBJECT
public:
    enum Roles {
        ExtensionRole = Qt::UserRole + 1,
        DiscoveredRole,
        CompletedRole,
        SkippedRole,
        FailedRole,
        HashedRole,
        BytesReadRole
    };

    explicit ExtensionStatsModel(QObject* parent = nullptr);
    [[nodiscard]] int rowCount(const QModelIndex& parent = {}) const override;
    [[nodiscard]] QVariant data(const QModelIndex& index, int role) const override;
    [[nodiscard]] QHash<int, QByteArray> roleNames() const override;

    void replaceFromVariant(const QVariantList& rows);
    void clear();

private:
    struct Row {
        QString extension;
        quint64 discovered{0};
        quint64 completed{0};
        quint64 skipped{0};
        quint64 failed{0};
        quint64 hashed{0};
        quint64 bytes_read{0};
    };
    QList<Row> rows_;
};

class FileObservationModel final : public QAbstractListModel {
    Q_OBJECT
public:
    enum Roles {
        PathRole = Qt::UserRole + 1,
        ExtensionRole,
        OutcomeRole,
        HashStateRole,
        Sha256Role,
        HistoryRole,
        ReasonRole,
        ObservedUtcRole
    };

    explicit FileObservationModel(QObject* parent = nullptr);
    [[nodiscard]] int rowCount(const QModelIndex& parent = {}) const override;
    [[nodiscard]] QVariant data(const QModelIndex& index, int role) const override;
    [[nodiscard]] QHash<int, QByteArray> roleNames() const override;

    void appendObservation(const QVariantMap& row);
    void clear();

private:
    static constexpr int max_rows_ = 500;
    QList<QVariantMap> rows_;
};

class FindingModel final : public QAbstractListModel {
    Q_OBJECT
public:
    enum Roles {
        IdRole = Qt::UserRole + 1,
        PathRole,
        RuleRole,
        EvidenceRole,
        VerdictRole,
        ExplanationRole,
        Sha256Role,
        IgnoredRole,
        TierRole,
        ArtifactKindRole,
        TrustedRole,
        TrustedUtcRole,
        TrustNoteRole,
        TrustConflictRole,
        ScanIdRole
    };

    explicit FindingModel(QObject* parent = nullptr);
    [[nodiscard]] int rowCount(const QModelIndex& parent = {}) const override;
    [[nodiscard]] QVariant data(const QModelIndex& index, int role) const override;
    [[nodiscard]] QHash<int, QByteArray> roleNames() const override;

    void appendFinding(const QVariantMap& row);
    [[nodiscard]] bool markIgnored(const QString& id, bool ignored = true);
    // Updates every row with this content hash; returns newly trusted minus newly untrusted rows.
    int markTrusted(const QString& sha256, bool trusted, const QString& trusted_utc, const QString& note);
    void clear();

private:
    QList<QVariantMap> rows_;
};

class NetworkObservationModel final : public QAbstractListModel {
    Q_OBJECT
public:
    enum Roles {
        ProtocolRole = Qt::UserRole + 1,
        KindRole,
        LocalRole,
        RemoteRole,
        StateRole,
        PidRole,
        VisibilityRole
    };

    explicit NetworkObservationModel(QObject* parent = nullptr);
    [[nodiscard]] int rowCount(const QModelIndex& parent = {}) const override;
    [[nodiscard]] QVariant data(const QModelIndex& index, int role) const override;
    [[nodiscard]] QHash<int, QByteArray> roleNames() const override;

    void replaceRows(const QList<QVariantMap>& rows);

private:
    QList<QVariantMap> rows_;
};

class FileScanWorker final : public QObject {
    Q_OBJECT
public:
    FileScanWorker(QString database_path, QString scan_id, QString root_path,
                   QString indicator_path = ":/indicators/adfection_iocs.txt");
    void requestCancel();
    void requestPause(bool paused);
    // Reuse a stored hash when file ID, size and times are unchanged (off for Deep scans).
    void setReuseHashes(bool value) { reuse_hashes_ = value; }
    // 0 = automatic (resource governor).
    void setMaxHashWorkers(unsigned value) { max_hash_workers_ = value; }
    // Watched folders: check exactly these files (read-only) instead of walking `root_path`.
    // The files go through the same hash, rule and indicator pipeline and are saved as usual.
    void setExplicitFiles(QStringList files) { explicit_files_ = std::move(files); }
    // Background plan: fewer readers, so a watched-folder check does not compete with the user.
    void setBackgroundPriority(bool value) { background_ = value; }
    void waitWhilePaused();

public slots:
    void run();

signals:
    void statusChanged(const QString& status);
    void currentPathChanged(const QString& path);
    void totalsChanged(const QVariantMap& totals, const QVariantList& extension_rows);
    void observationReady(const QVariantMap& observation);
    void findingReady(const QVariantMap& finding);
    void finished(bool cancelled, bool failed, const QString& message);

private:
    struct HashResult {
        QString state;
        QString outcome;
        QString sha256;
        quint64 bytes_read{0};
        QString reason;
    };

    [[nodiscard]] HashResult hashFile(const QFileInfo& info, const QString& identity);
    [[nodiscard]] bool persistScanStart(QSqlDatabase& db, QString* error);
    // Per-scan prepared statements: each SQL text is compiled once, then rebound per file.
    [[nodiscard]] QSqlQuery* prepared(QSqlDatabase& db, const QString& sql, QString* error);
    [[nodiscard]] bool runPrepared(QSqlDatabase& db, const QString& sql, const QVariantList& values, QString* error);
    [[nodiscard]] bool lookupCachedHash(QSqlDatabase& db, const QFileInfo& info, const QString& identity,
                                        QString* sha256, QString* error);
    [[nodiscard]] bool storeCachedHash(QSqlDatabase& db, const QFileInfo& info, const QString& identity,
                                       const QString& sha256, QString* error);
    [[nodiscard]] bool persistObservation(QSqlDatabase& db, const QFileInfo& info, const QString& identity,
                                          HashResult* hash, bool* seen_before, QString* observation_id,
                                          QString* error);
    [[nodiscard]] bool persistHeuristicFinding(QSqlDatabase& db, const QFileInfo& info, const QString& scan_observation_id,
                                               const QString& sha256, QVariantMap* finding, QString* error);
    [[nodiscard]] bool persistStatistics(QSqlDatabase& db, const ScanStatistics& stats, QString* error);
    [[nodiscard]] bool finishScan(QSqlDatabase& db, QStringView state, QString* error);
    [[nodiscard]] QVariantMap totalsMap(const ScanStatistics& stats) const;
    [[nodiscard]] QVariantList extensionRows(const ScanStatistics& stats) const;

    QString database_path_;
    QString scan_id_;
    QString root_path_;
    std::atomic_bool cancel_requested_{false};
    std::mutex pause_mutex_;
    std::condition_variable pause_condition_;
    bool pause_requested_ = false;
    IndicatorStore indicators_;
    QString indicator_path_;
    bool reuse_hashes_ = true;
    unsigned max_hash_workers_ = 0;
    QStringList explicit_files_;
    bool background_ = false;
    QHash<QString, QSqlQuery> statements_;
};

class ScanController final : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool running READ running NOTIFY runningChanged)
    Q_PROPERTY(bool paused READ paused NOTIFY progressChanged)
    Q_PROPERTY(double elapsedSeconds READ elapsedSeconds NOTIFY progressChanged)
    Q_PROPERTY(double filesPerSecond READ filesPerSecond NOTIFY progressChanged)
    Q_PROPERTY(QObject* ui READ ui CONSTANT)
    Q_PROPERTY(bool storageReady READ storageReady CONSTANT)
    Q_PROPERTY(QString selectedRoot READ selectedRoot NOTIFY selectedRootChanged)
    Q_PROPERTY(QString status READ status NOTIFY statusChanged)
    Q_PROPERTY(QString currentPath READ currentPath NOTIFY currentPathChanged)
    Q_PROPERTY(QString scanId READ scanId NOTIFY scanIdChanged)
    Q_PROPERTY(qulonglong discovered READ discovered NOTIFY metricsChanged)
    Q_PROPERTY(qulonglong completed READ completed NOTIFY metricsChanged)
    Q_PROPERTY(qulonglong skipped READ skipped NOTIFY metricsChanged)
    Q_PROPERTY(qulonglong failed READ failed NOTIFY metricsChanged)
    Q_PROPERTY(qulonglong hashed READ hashed NOTIFY metricsChanged)
    Q_PROPERTY(qulonglong bytesRead READ bytesRead NOTIFY metricsChanged)
    Q_PROPERTY(qulonglong findingCount READ findingCount NOTIFY findingCountChanged)
    Q_PROPERTY(qulonglong networkCount READ networkCount NOTIFY networkCountChanged)
    Q_PROPERTY(QObject* extensionStatsModel READ extensionStatsModel CONSTANT)
    Q_PROPERTY(QObject* fileObservationModel READ fileObservationModel CONSTANT)
    Q_PROPERTY(QObject* findingModel READ findingModel CONSTANT)
    Q_PROPERTY(QObject* networkModel READ networkModel CONSTANT)
    Q_PROPERTY(QObject* investigation READ investigation CONSTANT)
    Q_PROPERTY(QObject* response READ response CONSTANT)
    Q_PROPERTY(QObject* jobs READ jobs CONSTANT)
    Q_PROPERTY(QObject* elevation READ elevation CONSTANT)
    Q_PROPERTY(QObject* notifications READ notifications CONSTANT)
    Q_PROPERTY(QObject* storage READ storage CONSTANT)
    Q_PROPERTY(QObject* duplicates READ duplicates CONSTANT)
    Q_PROPERTY(QObject* cleanup READ cleanup CONSTANT)
    Q_PROPERTY(QObject* docker READ docker CONSTANT)
    Q_PROPERTY(QObject* dependencies READ dependencies CONSTANT)
    Q_PROPERTY(QObject* leftovers READ leftovers CONSTANT)
    Q_PROPERTY(QObject* packages READ packages CONSTANT)
    Q_PROPERTY(QObject* removal READ removal CONSTANT)
    Q_PROPERTY(QObject* schedules READ schedules CONSTANT)
    Q_PROPERTY(QObject* watch READ watch CONSTANT)
    Q_PROPERTY(QObject* maintenance READ maintenance CONSTANT)
    Q_PROPERTY(QObject* backup READ backup CONSTANT)
    Q_PROPERTY(QObject* startup READ startup CONSTANT)
    Q_PROPERTY(bool darkTheme READ darkTheme WRITE setDarkTheme NOTIFY themeChanged)

public:
    ScanController(bool storage_ready, QString database_path, QObject* parent = nullptr);
    ~ScanController() override;

    [[nodiscard]] bool running() const { return running_; }
    bool paused() const { return paused_; }
    double elapsedSeconds() const;
    double filesPerSecond() const;
    QObject* ui() { return &ui_; }
    Q_INVOKABLE void setPaused(bool value);
    [[nodiscard]] bool storageReady() const { return storage_ready_; }
    [[nodiscard]] QString selectedRoot() const { return selected_root_; }
    [[nodiscard]] QString status() const { return status_; }
    [[nodiscard]] QString currentPath() const { return current_path_; }
    [[nodiscard]] QString scanId() const { return scan_id_; }
    [[nodiscard]] qulonglong discovered() const { return totals_.discovered; }
    [[nodiscard]] qulonglong completed() const { return totals_.completed; }
    [[nodiscard]] qulonglong skipped() const { return totals_.skipped; }
    [[nodiscard]] qulonglong failed() const { return totals_.failed; }
    [[nodiscard]] qulonglong hashed() const { return totals_.hashed; }
    [[nodiscard]] qulonglong bytesRead() const { return totals_.bytes_read; }
    [[nodiscard]] qulonglong findingCount() const { return finding_count_; }
    [[nodiscard]] qulonglong networkCount() const { return network_count_; }
    [[nodiscard]] QObject* extensionStatsModel() { return &extension_model_; }
    [[nodiscard]] QObject* fileObservationModel() { return &observation_model_; }
    [[nodiscard]] QObject* findingModel() { return &finding_model_; }
    [[nodiscard]] QObject* networkModel() { return &network_model_; }
    [[nodiscard]] QObject* investigation() { return &investigation_; }
    [[nodiscard]] QObject* response() { return &response_; }
    [[nodiscard]] QObject* jobs() { return &jobs_; }
    [[nodiscard]] QObject* elevation() { return &elevation_; }
    ElevationState& elevationState() { return elevation_; }
    [[nodiscard]] QObject* notifications() { return &notifications_; }
    NotificationCenter& notificationCenter() { return notifications_; }
    [[nodiscard]] QObject* storage() { return &storage_; }
    [[nodiscard]] QObject* duplicates() { return &duplicates_; }
    [[nodiscard]] QObject* cleanup() { return &cleanup_; }
    [[nodiscard]] QObject* docker() { return &docker_; }
    [[nodiscard]] DockerController& dockerController() { return docker_; }
    [[nodiscard]] QObject* dependencies() { return &dependencies_; }
    [[nodiscard]] QObject* leftovers() { return &leftovers_; }
    [[nodiscard]] QObject* packages() { return &packages_; }
    [[nodiscard]] QObject* schedules() { return &schedules_; }
    [[nodiscard]] QObject* startup() { return &startup_; }
    [[nodiscard]] QObject* watch() { return &watch_; }
    [[nodiscard]] QObject* maintenance() { return &maintenance_; }
    [[nodiscard]] QObject* backup() { return &backup_; }
    MaintenanceController& maintenanceController() { return maintenance_; }
    WatchController& watchController() { return watch_; }
    ScheduleController& scheduleController() { return schedules_; }
    [[nodiscard]] QObject* removal() { return &removal_; }
    bool darkTheme() const { return dark_theme_; }
    void setDarkTheme(bool value);

    Q_INVOKABLE void setRootFromUrl(const QUrl& url);
    Q_INVOKABLE void setDriveRoot(const QString& path) { setRootFromUrl(QUrl::fromLocalFile(path)); }
    Q_INVOKABLE void startScan();
    // Sets the target and starts an inventory; false when it could not start.
    bool startScanAt(const QString& root, bool full_hash = false);
    Q_INVOKABLE void cancelScan();
    // Quit: asks every background task (scans, checks, measurements, removal batches) to stop
    // at its next safe point so the process can end. A running Windows repair is left alone;
    // the window and tray refuse to quit while one runs.
    void requestShutdown();
    Q_INVOKABLE void ignoreFinding(const QString& finding_id, bool ignored = true);
    Q_INVOKABLE void refreshNetworkSnapshot();

signals:
    void runningChanged();
    void scanFinished(bool cancelled, bool failed, const QString& message);
    void selectedRootChanged();
    void statusChanged();
    void currentPathChanged();
    void scanIdChanged();
    void metricsChanged();
    void findingCountChanged();
    void networkCountChanged();
    void themeChanged();
    void progressChanged();

private:
    void setStatus(QString status);
    void setRunning(bool running);
    void notifyScanFindings(quint64 review, quint64 malicious);
    void resetMetrics();
    void stopWorkerThread();

    bool storage_ready_{false};
    bool running_{false};
    bool dark_theme_{true};
    bool paused_ = false;
    QElapsedTimer elapsed_;
    QTimer progress_timer_;
    qint64 finished_ms_ = 0, paused_ms_ = 0, pause_start_ms_ = 0;
    QString database_path_;
    QString selected_root_;
    QString status_;
    QString current_path_;
    QString scan_id_;
    Counters totals_;
    qulonglong finding_count_{0};
    qulonglong network_count_{0};
    ExtensionStatsModel extension_model_;
    FileObservationModel observation_model_;
    FindingModel finding_model_;
    NetworkObservationModel network_model_;
    InvestigationController investigation_;
    ResponseController response_;
    UiState ui_;
    JobRunner jobs_;
    ElevationState elevation_;
    NotificationCenter notifications_;
    StorageController storage_;
    DuplicateController duplicates_;
    CleanupController cleanup_;
    DockerController docker_;
    DependencyController dependencies_;
    LeftoverController leftovers_;
    PackageController packages_;
    RemovalController removal_;
    JobRunnerSchedules schedule_jobs_;
    ScheduleController schedules_;
    StartupController startup_;
    WatchController watch_;
    MaintenanceController maintenance_;
    BackupController backup_;
    quint64 scan_review_findings_ = 0, scan_known_malicious_ = 0;
    QPointer<QThread> scan_thread_;
    QPointer<FileScanWorker> worker_;
    bool next_full_hash_ = false;
};

} // namespace zeroday
