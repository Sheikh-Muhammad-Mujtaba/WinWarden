#pragma once
#include <QList>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QVariantList>
#include <QVariantMap>
#include <optional>

namespace zeroday {
class ScanController;
class InvestigationController;
class ResponseController;

// Runs read-only checks one at a time from a queue. Nothing is queued except by
// an explicit user action; construction only loads saved profiles and history.
class JobRunner final : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantList profiles READ profiles NOTIFY profilesChanged)
    Q_PROPERTY(QVariantList checks READ checks CONSTANT)
    Q_PROPERTY(QVariantList jobs READ jobs NOTIFY changed)
    Q_PROPERTY(QVariantMap current READ current NOTIFY changed)
    Q_PROPERTY(int queued READ queued NOTIFY changed)
    Q_PROPERTY(bool active READ active NOTIFY changed)
public:
    JobRunner(bool ready, QString database, ScanController* scanner, InvestigationController* investigation,
              ResponseController* response, QObject* parent = nullptr);

    QVariantList profiles() const { return profiles_; }
    QVariantList checks() const;
    QVariantList jobs() const;
    QVariantMap current() const;
    int queued() const { return static_cast<int>(queue_.size()); }
    bool active() const { return current_.has_value() || !queue_.isEmpty(); }

    // Each returns {ok, message, queued, batch}. Targets are validated before queueing.
    Q_INVOKABLE QVariantMap startProfile(const QString& id, const QString& target);
    Q_INVOKABLE QVariantMap startChecks(const QStringList& checks, const QString& target, const QString& label = {});
    Q_INVOKABLE QVariantMap saveProfile(const QString& name, const QStringList& checks, const QString& target);
    Q_INVOKABLE bool deleteProfile(const QString& id);
    Q_INVOKABLE void cancelJob(const QString& id);
    Q_INVOKABLE void cancelAll();

signals:
    void changed();
    void profilesChanged();
    void batchFinished(const QString& label, const QString& summary);
    // Every queued batch ends exactly once with this (finished or cancelled); schedules use it.
    void batchCompleted(const QString& batch, const QString& summary);
    void checkFailed(const QString& checkName);

private:
    struct Job {
        QString id, batch, profile, kind, target, state, message, created, started, finished;
        bool full_hash = false;  // Deep scan: re-read every file instead of reusing stored hashes
    };
    QVariantMap enqueue(const QString& label, const QStringList& checks, const QStringList& targets, bool full_hash = false);
    QVariantMap toMap(const Job& job) const;
    void scheduleDispatch();
    void dispatch();
    void finishCurrent(const QString& state, const QString& message);
    void record(Job job);
    void persist(const Job& job, bool insert);
    void loadProfiles();
    void loadRecent();
    QStringList fixedDriveTargets() const;

    bool ready_ = false;
    bool dispatch_pending_ = false;
    QString database_;
    ScanController* scanner_ = nullptr;
    InvestigationController* investigation_ = nullptr;
    ResponseController* response_ = nullptr;
    QList<Job> queue_;
    std::optional<Job> current_;
    QList<Job> recent_;  // finished jobs, newest first
    QVariantList profiles_;
};
} // namespace zeroday
