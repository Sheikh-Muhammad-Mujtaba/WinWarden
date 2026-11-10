#pragma once
#include "app/leftover_scan.hpp"
#include "response/removal_service.hpp"

#include <QAbstractListModel>
#include <QPointer>
#include <QThread>
#include <QVariantList>
#include <QVariantMap>
#include <atomic>
#include <optional>

namespace zeroday {
class StorageController;
class DuplicateController;
class CleanupController;
class DependencyController;
class LeftoverController;

// The items of one removal request, exactly as the confirmation popup lists them.
class RemovalItemModel final : public QAbstractListModel {
    Q_OBJECT
public:
    enum Role { PathRole = Qt::UserRole + 1, LabelRole, NoteRole, BytesRole, FilesRole, TargetRole, PlanRole, RecycleBinRole, RegistryRole };
    explicit RemovalItemModel(QObject* parent = nullptr) : QAbstractListModel(parent) {}
    int rowCount(const QModelIndex& parent = {}) const override;
    QVariant data(const QModelIndex& index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    void replace(QList<RemovalTarget> items, QList<bool> recycleBin);
    void setMode(removal::Mode mode);
    [[nodiscard]] const QList<RemovalTarget>& items() const { return items_; }
    [[nodiscard]] removal::Plan plan(int row) const;

private:
    QList<RemovalTarget> items_;
    QList<bool> recycle_bin_;
    removal::Mode mode_ = removal::Mode::recycle_bin;
};

// Shared batch removal (PLAN.md §8 "Removal action"). A page asks for a request with
// prepare(source); the popup lists every item; confirm() runs the batch on a worker
// thread, one item at a time, with progress and cancel. Nothing here is automatic or
// scheduled: a request exists only after a user action and runs only after confirm().
class RemovalController final : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool supported READ supported NOTIFY changed)
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(QString phase READ phase NOTIFY changed)
    Q_PROPERTY(QString status READ status NOTIFY changed)
    Q_PROPERTY(QString source READ source NOTIFY requestChanged)
    Q_PROPERTY(QString sourceLabel READ sourceLabel NOTIFY requestChanged)
    Q_PROPERTY(QObject* items READ items CONSTANT)
    Q_PROPERTY(int count READ count NOTIFY requestChanged)
    Q_PROPERTY(qulonglong totalBytes READ totalBytes NOTIFY requestChanged)
    Q_PROPERTY(int registryCount READ registryCount NOTIFY requestChanged)
    Q_PROPERTY(int folderCount READ folderCount NOTIFY requestChanged)
    Q_PROPERTY(int noRecycleBinCount READ noRecycleBinCount NOTIFY requestChanged)
    Q_PROPERTY(QStringList notes READ notes NOTIFY requestChanged)
    Q_PROPERTY(bool permanent READ permanent WRITE setPermanent NOTIFY requestChanged)
    Q_PROPERTY(bool acknowledged READ acknowledged WRITE setAcknowledged NOTIFY requestChanged)
    Q_PROPERTY(bool canConfirm READ canConfirm NOTIFY requestChanged)
    Q_PROPERTY(QString gateText READ gateText NOTIFY requestChanged)
    Q_PROPERTY(int skippedInMode READ skippedInMode NOTIFY requestChanged)
    Q_PROPERTY(int progressDone READ progressDone NOTIFY progressChanged)
    Q_PROPERTY(QString currentPath READ currentPath NOTIFY progressChanged)
    Q_PROPERTY(QVariantMap summary READ summary NOTIFY changed)
    Q_PROPERTY(QVariantList results READ results NOTIFY changed)
    Q_PROPERTY(QVariantList backups READ backups NOTIFY backupsChanged)
    Q_PROPERTY(QString lastSource READ lastSource NOTIFY changed)
public:
    RemovalController(bool ready, QString database, QString appDataFolder, QObject* parent = nullptr);
    ~RemovalController() override;

    void setSources(StorageController* storage, DuplicateController* duplicates, CleanupController* cleanup,
                    DependencyController* dependencies, LeftoverController* leftovers);

    bool supported() const;
    bool busy() const { return thread_; }
    QString phase() const { return phase_; }
    QString status() const { return status_; }
    QString source() const { return source_; }
    QString sourceLabel() const;
    QObject* items() { return &model_; }
    RemovalItemModel& model() { return model_; }
    int count() const { return static_cast<int>(model_.items().size()); }
    qulonglong totalBytes() const;
    int registryCount() const;
    int folderCount() const;
    int noRecycleBinCount() const;
    QStringList notes() const { return notes_; }
    bool permanent() const { return mode_ == removal::Mode::permanent; }
    void setPermanent(bool value);
    bool acknowledged() const { return acknowledged_; }
    void setAcknowledged(bool value);
    bool canConfirm() const;
    QString gateText() const;
    int skippedInMode() const;
    int progressDone() const { return progress_done_; }
    QString currentPath() const { return current_path_; }
    QVariantMap summary() const { return summary_; }
    QVariantList results() const { return results_; }
    QVariantList backups() const { return backups_; }
    QString lastSource() const { return last_source_; }

    // Builds a request from the page's marks: "storage", "duplicates", "caches", "history",
    // "logs", "dependencies" or "leftovers". False (with status) when nothing can be removed.
    Q_INVOKABLE bool prepare(const QString& source);
    // Closes the popup without removing anything.
    Q_INVOKABLE void dismiss();
    Q_INVOKABLE bool confirm();
    Q_INVOKABLE void cancel() { cancel_ = true; }
    Q_INVOKABLE bool restore(const QString& actionId);
    Q_INVOKABLE void refreshBackups();

    // Tests: a prepared request without page marks, and test-only options.
    void adoptRequest(const QString& source, QList<RemovalTarget> items, QStringList notes = {});
    void setTestOptions(std::function<void(RemovalOptions&)> adjust) { test_adjust_ = std::move(adjust); }
    void setLeftoverEnvironment(LeftoverEnvironment environment) { leftover_env_ = std::move(environment); }
    void waitForIdle();
    // UI tests without storage: lets the popup gate be exercised; confirm() still needs a database.
    void setTestSupported(bool value) { test_supported_ = value; emit changed(); emit requestChanged(); }

signals:
    void changed();
    void requestChanged();
    void progressChanged();
    void backupsChanged();
    // Counts only, never paths (notifications).
    void finished(const QString& sourceLabel, int removed, int skipped, int failed);
    void restoreFinished(bool ok, const QString& message);

private:
    RemovalOptions options() const;
    void setRequest(const QString& source, QList<RemovalTarget> items, QStringList notes);
    void clearSourceMarks(const QString& source);
    QList<RemovalTarget> collect(const QString& source, QStringList& notes);

    QString database_, app_data_;
    bool ready_ = false;
    bool test_supported_ = false;
    QPointer<StorageController> storage_;
    QPointer<DuplicateController> duplicates_;
    QPointer<CleanupController> cleanup_;
    QPointer<DependencyController> dependencies_;
    QPointer<LeftoverController> leftovers_;
    RemovalItemModel model_;
    QPointer<QThread> thread_;
    std::atomic_bool cancel_{false};
    removal::Mode mode_ = removal::Mode::recycle_bin;
    bool acknowledged_ = false;
    QString phase_ = QStringLiteral("idle");
    QString status_, source_, current_path_, last_source_;
    QStringList notes_;
    int progress_done_ = 0;
    QVariantMap summary_;
    QVariantList results_, backups_;
    std::function<void(RemovalOptions&)> test_adjust_;
    std::optional<LeftoverEnvironment> leftover_env_;
};

}  // namespace zeroday
