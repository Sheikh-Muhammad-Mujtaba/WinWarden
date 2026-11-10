#pragma once
#include "app/package_scan.hpp"
#include <QAbstractListModel>
#include <QDateTime>
#include <QPointer>
#include <QThread>
#include <QUrl>
#include <QVariantList>
#include <QVariantMap>
#include <atomic>
#include <vector>

namespace zeroday {

// Flagged packages (PLAN.md section 10). Read-only list with filters; the rows are what the
// scanner found, never a verdict beyond "needs review" unless an offline IOC matched.
class PackageModel final : public QAbstractListModel {
    Q_OBJECT
    Q_PROPERTY(qulonglong totalCount READ totalCount NOTIFY summaryChanged)
    Q_PROPERTY(qulonglong shownCount READ shownCount NOTIFY summaryChanged)
public:
    enum Role { PathRole = Qt::UserRole + 1, NameRole, VersionRole, EcosystemRole, OwnerRole, SeverityRole, VerdictRole, RuleRole,
                SummaryRole, SignalsRole, InstallScriptsRole, FilesScannedRole, SkippedRole, PartialRole, IocRole, IocReferenceRole,
                FindingIdsRole, ProjectRole, ProjectNoteRole };
    explicit PackageModel(QObject* parent = nullptr) : QAbstractListModel(parent) {}
    int rowCount(const QModelIndex& parent = {}) const override;
    QVariant data(const QModelIndex& index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    void replace(QList<PackageInfo> packages);
    // ecosystem: "" all, "npm", "python", "editor"; level: "" all, "ioc", "review" (medium and above), "low";
    // installScriptsOnly: only packages that declare preinstall, install or postinstall scripts.
    Q_INVOKABLE void setFilter(const QString& ecosystem, const QString& level, const QString& text, bool installScriptsOnly);
    qulonglong totalCount() const { return static_cast<qulonglong>(packages_.size()); }
    qulonglong shownCount() const { return static_cast<qulonglong>(visible_.size()); }
    const QList<PackageInfo>& packages() const { return packages_; }

signals:
    void summaryChanged();

private:
    bool matches(const PackageInfo& package) const;
    void rebuild();
    QList<PackageInfo> packages_;
    std::vector<int> visible_;
    QString ecosystem_, level_, text_;
    bool install_only_ = false;
};

class PackageController final : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(bool hasResult READ hasResult NOTIFY resultChanged)
    Q_PROPERTY(QString status READ status NOTIFY changed)
    Q_PROPERTY(QString progressText READ progressText NOTIFY progressChanged)
    Q_PROPERTY(QString asOf READ asOf NOTIFY resultChanged)
    Q_PROPERTY(QObject* packages READ packages CONSTANT)
    Q_PROPERTY(QVariantMap summary READ summary NOTIFY resultChanged)
    Q_PROPERTY(QVariantList coverage READ coverage NOTIFY resultChanged)
    Q_PROPERTY(QVariantList problems READ problems NOTIFY resultChanged)
    Q_PROPERTY(QVariantMap ioc READ ioc NOTIFY resultChanged)
    Q_PROPERTY(bool includeNpm READ includeNpm WRITE setIncludeNpm NOTIFY optionsChanged)
    Q_PROPERTY(bool includePython READ includePython WRITE setIncludePython NOTIFY optionsChanged)
    Q_PROPERTY(bool includeEditors READ includeEditors WRITE setIncludeEditors NOTIFY optionsChanged)
public:
    // `database` is the app database where findings are saved; empty disables saving (tests, no storage).
    explicit PackageController(QString database = {}, QObject* parent = nullptr);
    ~PackageController() override;

    bool busy() const { return thread_; }
    bool hasResult() const { return has_result_; }
    QString status() const { return status_; }
    QString progressText() const;
    QString asOf() const;
    QObject* packages() { return &model_; }
    PackageModel& model() { return model_; }
    QVariantMap summary() const { return summary_; }
    QVariantList coverage() const { return coverage_; }
    QVariantList problems() const { return problems_; }
    QVariantMap ioc() const { return ioc_; }
    bool includeNpm() const { return npm_; }
    bool includePython() const { return python_; }
    bool includeEditors() const { return editors_; }
    void setIncludeNpm(bool value);
    void setIncludePython(bool value);
    void setIncludeEditors(bool value);

    // Starts a read-only scan of the given folders or drive roots. False when busy or invalid.
    Q_INVOKABLE bool start(const QStringList& roots);
    Q_INVOKABLE void cancel() { cancel_ = true; }
    Q_INVOKABLE QString pathFromUrl(const QUrl& url) const { return url.toLocalFile(); }
    // Shows a listed package in File Explorer; never opens or runs anything in it.
    Q_INVOKABLE bool reveal(const QString& path);

    void waitForIdle();
    // Tests: the IOC list the next scans use (default: the bundled list).
    void setIocList(pkg::IocList list);
    // Tests: shows a prepared result without reading the disk.
    void adoptResult(PackageScanResult result);

signals:
    void changed();
    void progressChanged();
    void resultChanged();
    void optionsChanged();
    void finished(bool complete, const QString& summary);
    // Rows for the Findings page, after they were saved.
    void findingsReady(const QVariantList& rows);

private:
    void showIoc(const pkg::IocList& list);
    PackageModel model_;
    QString database_;
    pkg::IocList iocs_;
    QPointer<QThread> thread_;
    std::atomic_bool cancel_{false};
    bool has_result_ = false;
    bool npm_ = true, python_ = true, editors_ = true;
    QString status_;
    quint64 searched_ = 0, scanned_ = 0, flagged_ = 0;
    QDateTime finished_at_;
    QVariantMap summary_, ioc_;
    QVariantList coverage_, problems_;
};

} // namespace zeroday
