#pragma once
#include "app/duplicate_scan.hpp"
#include <QAbstractListModel>
#include <QDateTime>
#include <QPointer>
#include <QThread>
#include <QUrl>
#include <QVariantList>
#include <atomic>
#include <vector>

namespace zeroday {
class UiState;

// Duplicate groups with the user's keep/remove marks (PLAN.md §8). The marks live
// here, never in QML, and the keep-one invariant is enforced on every change.
class DuplicateGroupModel final : public QAbstractListModel {
    Q_OBJECT
public:
    enum Role { Sha256Role = Qt::UserRole + 1, SizeRole, WastedRole, CopyCountRole, CopiesRole, SelectedRole, ReasonRole, OpenFindingRole };
    explicit DuplicateGroupModel(QObject* parent = nullptr) : QAbstractListModel(parent) {}
    int rowCount(const QModelIndex& parent = {}) const override;
    QVariant data(const QModelIndex& index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    void replace(QList<DuplicateGroupInfo> groups);
    // Filters: drive ("C:"), folder text, extension (".mp4") and minimum size in bytes.
    void setFilter(const QString& drive, const QString& folder, const QString& extension, quint64 minimumBytes);
    // Returns an empty string on success, or why the change was refused.
    QString setRemove(int row, int copy, bool remove);
    // Applies a Smart select strategy to the groups shown; returns how many copies were marked.
    int smartSelect(dupes::Strategy strategy, const std::vector<std::string>& preferred);
    void clearSelection();
    // Copies marked for removal, each with a kept copy of its group (batch removal, M19).
    struct MarkedCopy { QString path, keptPath, sha256; quint64 size = 0; qint64 modifiedMs = 0; };
    [[nodiscard]] QList<MarkedCopy> markedCopies() const;
    quint64 groupCount() const { return groups_.size(); }
    quint64 shownCount() const { return visible_.size(); }
    quint64 fileCount() const;
    quint64 wastedBytes() const;
    quint64 selectedFiles() const;
    quint64 selectedBytes() const;
    QStringList drives() const;

private:
    struct Group {
        DuplicateGroupInfo info;
        std::vector<bool> remove;
        QString reason;
    };
    bool matches(const Group& group) const;
    void rebuild();
    std::vector<Group> groups_;
    std::vector<int> visible_;
    QString drive_, folder_, extension_;
    quint64 minimum_ = 0;
};

class DuplicateController final : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(bool hasResult READ hasResult NOTIFY resultChanged)
    Q_PROPERTY(QString status READ status NOTIFY changed)
    Q_PROPERTY(QString phase READ phase NOTIFY progressChanged)
    Q_PROPERTY(double progress READ progress NOTIFY progressChanged)
    Q_PROPERTY(QString progressText READ progressText NOTIFY progressChanged)
    Q_PROPERTY(QString asOf READ asOf NOTIFY resultChanged)
    Q_PROPERTY(QObject* groups READ groups CONSTANT)
    Q_PROPERTY(QVariantMap summary READ summary NOTIFY selectionChanged)
    Q_PROPERTY(QVariantList coverage READ coverage NOTIFY resultChanged)
    Q_PROPERTY(QVariantList problems READ problems NOTIFY resultChanged)
    Q_PROPERTY(QStringList drives READ drives NOTIFY resultChanged)
    Q_PROPERTY(QStringList strategies READ strategies CONSTANT)
    Q_PROPERTY(bool excludeSecrets READ excludeSecrets WRITE setExcludeSecrets NOTIFY rulesChanged)
    Q_PROPERTY(bool excludeDependencies READ excludeDependencies WRITE setExcludeDependencies NOTIFY rulesChanged)
    Q_PROPERTY(bool excludeProjects READ excludeProjects WRITE setExcludeProjects NOTIFY rulesChanged)
    Q_PROPERTY(bool excludeToolData READ excludeToolData WRITE setExcludeToolData NOTIFY rulesChanged)
    Q_PROPERTY(int minimumKiB READ minimumKiB WRITE setMinimumKiB NOTIFY rulesChanged)
    Q_PROPERTY(QStringList preferredFolders READ preferredFolders NOTIFY rulesChanged)
public:
    DuplicateController(QString database, UiState* ui, QObject* parent = nullptr);
    ~DuplicateController() override;

    bool busy() const { return thread_; }
    bool hasResult() const { return has_result_; }
    QString status() const { return status_; }
    QString phase() const { return phase_; }
    double progress() const;
    QString progressText() const;
    QString asOf() const;
    QObject* groups() { return &model_; }
    DuplicateGroupModel& model() { return model_; }
    QVariantMap summary() const;
    QVariantList coverage() const { return coverage_; }
    QVariantList problems() const { return problems_; }
    QStringList drives() const { return model_.drives(); }
    QStringList strategies() const;
    bool excludeSecrets() const { return rules_.secrets; }
    bool excludeDependencies() const { return rules_.dependency_trees; }
    bool excludeProjects() const { return rules_.code_projects; }
    bool excludeToolData() const { return rules_.tool_data; }
    int minimumKiB() const { return static_cast<int>(rules_.minimum_bytes / 1024); }
    QStringList preferredFolders() const { return preferred_; }
    void setExcludeSecrets(bool value);
    void setExcludeDependencies(bool value);
    void setExcludeProjects(bool value);
    void setExcludeToolData(bool value);
    void setMinimumKiB(int value);

    // Starts a read-only search of the given folders or drive roots. False when busy or invalid.
    Q_INVOKABLE bool start(const QStringList& roots);
    Q_INVOKABLE void cancel() { cancel_ = true; }
    Q_INVOKABLE QString pathFromUrl(const QUrl& url) const { return url.toLocalFile(); }
    Q_INVOKABLE void setFilter(const QString& drive, const QString& folder, const QString& extension, int minimumMiB);
    Q_INVOKABLE bool setRemove(int row, int copy, bool remove);
    Q_INVOKABLE void smartSelect(int strategy);
    Q_INVOKABLE void clearSelection();
    Q_INVOKABLE void addPreferredFolder(const QString& path);
    Q_INVOKABLE void removePreferredFolder(int index);
    Q_INVOKABLE bool reveal(const QString& path);

    void waitForIdle();
    // Tests: shows prepared groups without reading the disk.
    void adoptResult(DuplicateScanResult result);

signals:
    void changed();
    void progressChanged();
    void resultChanged();
    void selectionChanged();
    void rulesChanged();
    void finished(bool complete, const QString& summary);

private:
    QString database_;
    UiState* ui_ = nullptr;
    DuplicateGroupModel model_;
    dupes::Exclusions rules_;
    QStringList preferred_;
    QPointer<QThread> thread_;
    std::atomic_bool cancel_{false};
    bool has_result_ = false;
    QString status_, phase_;
    quint64 done_ = 0, total_ = 0;
    QDateTime finished_at_;
    QVariantList coverage_, problems_;
};

} // namespace zeroday
