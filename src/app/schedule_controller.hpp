#pragma once
#include "core/schedule.hpp"

#include <QList>
#include <QObject>
#include <QString>
#include <QTimer>
#include <QVariantList>
#include <QVariantMap>

namespace zeroday {
class JobRunner;

// Clock, time zone and system state, injectable so tests need no real time or OS.
class ScheduleEnvironment {
public:
    virtual ~ScheduleEnvironment() = default;
    [[nodiscard]] virtual qint64 nowMs() const = 0;
    [[nodiscard]] virtual const TimeZoneRules& zone() const = 0;
    [[nodiscard]] virtual SystemState systemState() const = 0;
};

// What the scheduler may ask of the job runner: start one read-only profile, and report when
// that batch ends. There is deliberately no way to start anything else.
class ScheduleJobs : public QObject {
    Q_OBJECT
public:
    using QObject::QObject;
    // Returns {ok, message, batch}.
    virtual QVariantMap startProfile(const QString& id, const QString& target) = 0;
    virtual bool busy() const = 0;
    // Profiles a schedule may name: {id, name, checks, needsTarget, allDrives, target}.
    virtual QVariantList profiles() const = 0;
signals:
    void finished(const QString& batch, const QString& summary);
};

// Real adapter over the app's JobRunner.
class JobRunnerSchedules final : public ScheduleJobs {
    Q_OBJECT
public:
    explicit JobRunnerSchedules(JobRunner* runner, QObject* parent = nullptr);
    QVariantMap startProfile(const QString& id, const QString& target) override;
    bool busy() const override;
    QVariantList profiles() const override;

private:
    JobRunner* runner_;
};

// Persisted schedules and the in-app scheduler (PLAN.md section 13, phase 1). Runs only while the
// app runs (window or tray). A due schedule starts its read-only profile through the job runner;
// it never quarantines, deletes or repairs. Events carry counts, never paths.
class ScheduleController final : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantList schedules READ schedules NOTIFY changed)
    Q_PROPERTY(QVariantList profiles READ profiles NOTIFY changed)
    Q_PROPERTY(QString nextRunSummary READ nextRunSummary NOTIFY changed)
    Q_PROPERTY(bool available READ available CONSTANT)
public:
    // `env` and `jobs` are not owned; both must outlive the controller.
    ScheduleController(bool ready, QString database, const ScheduleEnvironment* env, ScheduleJobs* jobs,
                       QObject* parent = nullptr);

    QVariantList schedules() const;
    QVariantList profiles() const;
    QString nextRunSummary() const;
    bool available() const { return ready_; }

    // fields: name, profileId, target, cadence (daily|weekly|interval), weekdays (bit mask, Monday = 1),
    // minuteOfDay, intervalMinutes, enabled, onlyIdle, onlyAc, skipFullscreen, missed (run|skip).
    // An empty or missing `id` creates a schedule. Returns {ok, message, id}.
    Q_INVOKABLE QVariantMap save(const QVariantMap& fields);
    Q_INVOKABLE bool remove(const QString& id);
    Q_INVOKABLE bool setEnabled(const QString& id, bool enabled);

    // Evaluates every schedule once. The timer calls this; tests call it with a fake clock.
    void tick();
    // Tests: shows prepared rows without storage. Keys as in save(), plus lastResult, waiting, running.
    void adoptForTest(const QVariantList& rows);
    // Starts the periodic check. Nothing is evaluated until this is called.
    void start(int intervalMs = 30'000);

signals:
    void changed();
    // A skipped or failed scheduled run: title and body hold counts and names only.
    void eventRaised(const QString& title, const QString& body, bool warning);

private:
    struct Entry {
        Schedule core;
        qint64 created_ms = 0, last_run_ms = 0, last_result_ms = 0;
        QString last_result;
        QString waiting;  // memory only: why a due run is waiting
        QString batch;    // memory only: the running batch
    };
    void load();
    void insertRow(const Entry& entry);
    void saveRow(const Entry& entry);
    void saveOutcome(const Entry& entry);
    Entry* find(const QString& id);
    QVariantMap toMap(const Entry& entry) const;
    bool checkProfile(const QString& profileId, const QString& target, QString* error) const;
    void onFinished(const QString& batch, const QString& summary);
    void record(Entry& entry, const QString& result);

    bool ready_ = false;
    QString database_;
    const ScheduleEnvironment* env_;
    ScheduleJobs* jobs_;
    QList<Entry> entries_;
    QTimer timer_;
};

} // namespace zeroday
