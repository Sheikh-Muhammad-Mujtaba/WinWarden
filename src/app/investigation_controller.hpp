#pragma once
#include <QObject>
#include <QPointer>
#include <QThread>
#include <QVariantMap>
#include <QUrl>
#include <atomic>

namespace zeroday {
class InvestigationController final : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantList drives READ drives NOTIFY drivesChanged)
    Q_PROPERTY(bool drivesBusy READ drivesBusy NOTIFY drivesChanged)
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(QString status READ status NOTIFY changed)
    Q_PROPERTY(QString indicatorInfo READ indicatorInfo CONSTANT)
    Q_PROPERTY(QVariantMap report READ report NOTIFY reportChanged)
    Q_PROPERTY(QVariantList history READ history NOTIFY historyChanged)
    Q_PROPERTY(QVariantMap contentHistory READ contentHistory NOTIFY changed)
    Q_PROPERTY(QVariantList landPolygons READ landPolygons CONSTANT)
    Q_PROPERTY(QString geoStatus READ geoStatus NOTIFY changed)
    Q_PROPERTY(bool patternsAvailable READ patternsAvailable CONSTANT)
    Q_PROPERTY(QVariantList trustedContent READ trustedContent NOTIFY trustChanged)
    Q_PROPERTY(bool exporting READ exporting NOTIFY changed)
public:
    InvestigationController(bool ready, QString database, QObject* parent = nullptr);
    ~InvestigationController() override;
    QVariantList drives() const { return drives_; }
    bool drivesBusy() const { return drive_thread_; }
    bool busy() const { return busy_; }
    QString status() const { return status_; }
    QString indicatorInfo() const { return indicator_info_; }
    QVariantMap report() const { return report_; }
    QVariantList history() const { return history_; }
    QVariantMap contentHistory() const { return content_history_; }
    QVariantList landPolygons() const { return land_; }
    QString geoStatus() const { return geo_status_; }
    QVariantList trustedContent() const { return trusted_; }
    bool patternsAvailable() const;
    bool exporting() const { return export_thread_; }
    Q_INVOKABLE void refreshDrives();
    Q_INVOKABLE void scanRegistry();
    Q_INVOKABLE void scanBrowsers();
    Q_INVOKABLE void scanHost();
    Q_INVOKABLE void scanNetwork();
    Q_INVOKABLE void scanPatterns(const QString& root);
    Q_INVOKABLE void cancel();
    // Starts one collector; false when another check is running or storage is unavailable.
    bool startModule(const QString& module, const QString& root = {});
    Q_INVOKABLE void reloadHistory();
    Q_INVOKABLE void loadScan(const QString& id);
    Q_INVOKABLE void exportReport(const QUrl& destination);
    // Saves the loaded report as one self-contained HTML file on a worker thread
    // (PLAN.md §22). `redact` hides the computer and user names everywhere.
    Q_INVOKABLE void exportHtmlReport(const QUrl& destination, bool redact);
    Q_INVOKABLE bool setIgnored(const QString& finding, bool ignored);
    Q_INVOKABLE void lookupHash(const QString& sha256);
    Q_INVOKABLE void forgetScan(const QString& id);
    Q_INVOKABLE void importGeo(const QUrl& source);
    // "Mark as safe": trusts exact content of the named findings. Published indicator
    // matches and findings without a complete hash are skipped and reported.
    Q_INVOKABLE QVariantMap trustFindings(const QStringList& findings, const QString& note);
    Q_INVOKABLE bool revokeTrust(const QString& sha256);
    Q_INVOKABLE void reloadTrust();
    Q_INVOKABLE void exportTrust(const QUrl& destination);
    Q_INVOKABLE void importTrust(const QUrl& source);
    // Runs collectors without persisting or touching real registry roots in tests.
    void setTestDrives(const QVariantList& drives) { drives_ = drives; emit drivesChanged(); }
    void setTestReport(const QVariantMap& report) { report_ = report; emit reportChanged(); emit changed(); }
private:
    bool start(const QString& module, const QString& root = {});
    QString database_, status_, indicator_info_;
    bool ready_ = false, busy_ = false;
    QVariantList drives_, history_;
    QVariantMap report_;
    QVariantMap content_history_;
    QVariantList land_;
    QVariantList trusted_;
    void annotateTrust(QVariantMap* report);
    QString geo_status_;
    std::atomic_bool cancelled_{false};
    QPointer<QThread> thread_, drive_thread_, export_thread_;
    QString exportDestinationProblem(const QUrl& destination) const;
signals:
    void dispositionChanged(const QString& finding, bool ignored);
    void trustStateChanged(const QString& sha256, bool trusted, const QString& trustedUtc, const QString& note);
    void trustChanged();
    void operationFinished(const QString& module, const QString& state, const QString& message);
    void changed();
    void reportChanged();
    void drivesChanged();
    void historyChanged();
    void exportFinished(bool ok, const QString& path);
};
}
