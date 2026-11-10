#include "app/schedule_controller.hpp"

#include "app/job_runner.hpp"
#include "platform/local_paths.hpp"
#include "platform/system_state.hpp"

#include <QDateTime>
#include <QDebug>
#include <QDir>
#include <QFileInfo>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QTimeZone>
#include <QUuid>
#include <algorithm>

namespace zeroday {
namespace {

constexpr int kResultLimit = 500;
const QString kRunning = QStringLiteral("Running");

QString uid() { return QUuid::createUuid().toString(QUuid::WithoutBraces); }
QString iso(qint64 ms) { return QDateTime::fromMSecsSinceEpoch(ms, QTimeZone::UTC).toString(Qt::ISODateWithMs); }
qint64 parseIso(const QString& text) {
    return text.isEmpty() ? 0 : QDateTime::fromString(text, Qt::ISODateWithMs).toMSecsSinceEpoch();
}
QVariant nullable(qint64 ms) { return ms > 0 ? QVariant(iso(ms)) : QVariant(); }
QString localText(qint64 ms) {
    return ms > 0 ? QDateTime::fromMSecsSinceEpoch(ms).toLocalTime().toString(QStringLiteral("ddd d MMM, HH:mm")) : QString();
}

class SystemEnvironment final : public ScheduleEnvironment {
public:
    qint64 nowMs() const override { return QDateTime::currentMSecsSinceEpoch(); }
    const TimeZoneRules& zone() const override { return systemTimeZone(); }
    SystemState systemState() const override { return readSystemState(); }
};

struct Connection {
    QString name = uid();
    QSqlDatabase db;
    explicit Connection(const QString& path) : db(QSqlDatabase::addDatabase("QSQLITE", name)) {
        db.setDatabaseName(path);
        db.setConnectOptions("QSQLITE_BUSY_TIMEOUT=5000");
        if (db.open()) QSqlQuery(db).exec("PRAGMA foreign_keys=ON");
    }
    ~Connection() { db.close(); db = {}; QSqlDatabase::removeDatabase(name); }
    bool exec(const QString& sql, const QVariantList& args, QString* error = nullptr) {
        QSqlQuery query(db);
        if (!query.prepare(sql)) { if (error) *error = query.lastError().text(); return false; }
        for (const auto& arg : args) query.addBindValue(arg);
        if (!query.exec()) { if (error) *error = query.lastError().text(); return false; }
        return true;
    }
};

} // namespace

JobRunnerSchedules::JobRunnerSchedules(JobRunner* runner, QObject* parent) : ScheduleJobs(parent), runner_(runner) {
    connect(runner_, &JobRunner::batchCompleted, this, &ScheduleJobs::finished);
}

QVariantMap JobRunnerSchedules::startProfile(const QString& id, const QString& target) { return runner_->startProfile(id, target); }
bool JobRunnerSchedules::busy() const { return runner_->active(); }
QVariantList JobRunnerSchedules::profiles() const { return runner_->profiles(); }

ScheduleController::ScheduleController(bool ready, QString database, const ScheduleEnvironment* env, ScheduleJobs* jobs,
                                       QObject* parent)
    : QObject(parent), ready_(ready), database_(std::move(database)), env_(env), jobs_(jobs) {
    static const SystemEnvironment system;
    if (!env_) env_ = &system;
    connect(jobs_, &ScheduleJobs::finished, this, &ScheduleController::onFinished);
    connect(&timer_, &QTimer::timeout, this, &ScheduleController::tick);
    load();
}

void ScheduleController::load() {
    entries_.clear();
    if (!ready_) return;
    Connection connection(database_);
    QSqlQuery query(connection.db);
    if (!query.exec("SELECT id,name,profile_id,COALESCE(target,''),cadence,weekdays,minute_of_day,interval_minutes,enabled,"
                    "only_when_idle,only_on_ac_power,skip_when_fullscreen,missed_policy,created_utc,anchor_utc,"
                    "COALESCE(last_run_utc,''),last_result,COALESCE(last_result_utc,'') FROM schedules ORDER BY created_utc, rowid"))
        return;
    bool repaired = false;
    while (query.next()) {
        Entry entry;
        auto& core = entry.core;
        core.id = query.value(0).toString().toStdString();
        core.name = query.value(1).toString().toStdString();
        core.profile_id = query.value(2).toString().toStdString();
        core.target = query.value(3).toString().toStdString();
        core.cadence = parse_cadence(query.value(4).toString().toStdString()).value_or(Cadence::daily);
        core.weekdays = query.value(5).toInt();
        core.minute_of_day = query.value(6).toInt();
        core.interval_minutes = query.value(7).toInt();
        core.enabled = query.value(8).toInt() != 0;
        core.conditions.only_when_idle = query.value(9).toInt() != 0;
        core.conditions.only_on_ac_power = query.value(10).toInt() != 0;
        core.conditions.skip_when_fullscreen = query.value(11).toInt() != 0;
        core.conditions.missed = parse_missed_policy(query.value(12).toString().toStdString()).value_or(MissedPolicy::run_when_possible);
        entry.created_ms = parseIso(query.value(13).toString());
        core.anchor_ms = parseIso(query.value(14).toString());
        entry.last_run_ms = parseIso(query.value(15).toString());
        entry.last_result = query.value(16).toString();
        entry.last_result_ms = parseIso(query.value(17).toString());
        // A run that was still going when the app closed did not report back.
        if (entry.last_result == kRunning) {
            entry.last_result = tr("Interrupted: the app closed before this scan finished");
            repaired = true;
        }
        entries_.append(entry);
    }
    query.finish();
    if (repaired)
        for (const auto& entry : entries_)
            if (entry.last_result.startsWith(tr("Interrupted:"))) saveOutcome(entry);
}

void ScheduleController::insertRow(const Entry& entry) {
    const auto& c = entry.core;
    Connection connection(database_);
    QString error;
    if (!connection.exec("INSERT INTO schedules(id,name,profile_id,target,cadence,weekdays,minute_of_day,interval_minutes,enabled,"
                         "only_when_idle,only_on_ac_power,skip_when_fullscreen,missed_policy,created_utc,anchor_utc,last_run_utc,"
                         "last_result,last_result_utc) VALUES(?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?)",
                         {QString::fromStdString(c.id), QString::fromStdString(c.name), QString::fromStdString(c.profile_id),
                          c.target.empty() ? QVariant() : QVariant(QString::fromStdString(c.target)),
                          QString::fromUtf8(cadence_name(c.cadence).data()), c.weekdays, c.minute_of_day, c.interval_minutes,
                          c.enabled ? 1 : 0, c.conditions.only_when_idle ? 1 : 0, c.conditions.only_on_ac_power ? 1 : 0,
                          c.conditions.skip_when_fullscreen ? 1 : 0, QString::fromUtf8(missed_policy_name(c.conditions.missed).data()),
                          iso(entry.created_ms), iso(c.anchor_ms), nullable(entry.last_run_ms), QStringLiteral(""),
                          nullable(entry.last_result_ms)}, &error))
        qWarning().noquote() << "Schedule" << QString::fromStdString(c.id) << "could not be saved:" << error;
}

void ScheduleController::saveRow(const Entry& entry) {
    const auto& c = entry.core;
    Connection connection(database_);
    QString error;
    if (!connection.exec("UPDATE schedules SET name=?,profile_id=?,target=?,cadence=?,weekdays=?,minute_of_day=?,interval_minutes=?,"
                         "enabled=?,only_when_idle=?,only_on_ac_power=?,skip_when_fullscreen=?,missed_policy=?,anchor_utc=? WHERE id=?",
                         {QString::fromStdString(c.name), QString::fromStdString(c.profile_id),
                          c.target.empty() ? QVariant() : QVariant(QString::fromStdString(c.target)),
                          QString::fromUtf8(cadence_name(c.cadence).data()), c.weekdays, c.minute_of_day, c.interval_minutes,
                          c.enabled ? 1 : 0, c.conditions.only_when_idle ? 1 : 0, c.conditions.only_on_ac_power ? 1 : 0,
                          c.conditions.skip_when_fullscreen ? 1 : 0, QString::fromUtf8(missed_policy_name(c.conditions.missed).data()),
                          iso(c.anchor_ms), QString::fromStdString(c.id)}, &error))
        qWarning().noquote() << "Schedule" << QString::fromStdString(c.id) << "could not be updated:" << error;
}

void ScheduleController::saveOutcome(const Entry& entry) {
    Connection connection(database_);
    QString error;
    if (!connection.exec("UPDATE schedules SET anchor_utc=?,last_run_utc=?,last_result=?,last_result_utc=? WHERE id=?",
                         {iso(entry.core.anchor_ms), nullable(entry.last_run_ms), entry.last_result.left(kResultLimit),
                          nullable(entry.last_result_ms), QString::fromStdString(entry.core.id)}, &error))
        qWarning().noquote() << "Schedule result could not be saved:" << error;
}

ScheduleController::Entry* ScheduleController::find(const QString& id) {
    for (auto& entry : entries_)
        if (QString::fromStdString(entry.core.id) == id) return &entry;
    return nullptr;
}

bool ScheduleController::checkProfile(const QString& profileId, const QString& target, QString* error) const {
    for (const auto& value : jobs_->profiles()) {
        const auto profile = value.toMap();
        if (profile.value("id").toString() != profileId) continue;
        std::vector<std::string> checks;
        for (const auto& check : profile.value("checks").toStringList()) checks.push_back(check.toStdString());
        if (!profile_checks_schedulable(checks)) {
            *error = tr("This profile contains a check that cannot be scheduled");
            return false;
        }
        if (!target.isEmpty()) {
            const auto cleaned = QDir::cleanPath(target);
            if (!QFileInfo(cleaned).isDir() || !localPathProblem(cleaned).isEmpty()) {
                *error = tr("Choose a local folder or drive that exists");
                return false;
            }
        } else if (profile.value("needsTarget").toBool()) {
            *error = tr("This profile scans files. Choose a folder or drive for the schedule");
            return false;
        }
        return true;
    }
    *error = tr("Unknown scan profile");
    return false;
}

QVariantMap ScheduleController::save(const QVariantMap& fields) {
    if (!ready_) return {{"ok", false}, {"message", tr("Local storage is unavailable; schedules are disabled")}};
    const auto id = fields.value("id").toString();
    Entry next;
    Entry* existing = id.isEmpty() ? nullptr : find(id);
    if (!id.isEmpty() && !existing) return {{"ok", false}, {"message", tr("Unknown schedule")}};
    if (existing) next = *existing;
    auto& c = next.core;
    c.name = fields.value("name").toString().trimmed().toStdString();
    c.profile_id = fields.value("profileId").toString().toStdString();
    c.target = fields.value("target").toString().isEmpty() ? std::string{} : QDir::cleanPath(fields.value("target").toString()).toStdString();
    const auto cadence = parse_cadence(fields.value("cadence", "daily").toString().toStdString());
    if (!cadence) return {{"ok", false}, {"message", tr("Unknown cadence")}};
    c.cadence = *cadence;
    c.weekdays = fields.value("weekdays", kAllWeekdays).toInt();
    c.minute_of_day = fields.value("minuteOfDay", c.minute_of_day).toInt();
    c.interval_minutes = fields.value("intervalMinutes", c.interval_minutes).toInt();
    c.enabled = fields.value("enabled", true).toBool();
    c.conditions.only_when_idle = fields.value("onlyIdle", false).toBool();
    c.conditions.only_on_ac_power = fields.value("onlyAc", false).toBool();
    c.conditions.skip_when_fullscreen = fields.value("skipFullscreen", true).toBool();
    const auto missed = parse_missed_policy(fields.value("missed", "run").toString().toStdString());
    if (!missed) return {{"ok", false}, {"message", tr("Unknown missed-run setting")}};
    c.conditions.missed = *missed;
    const auto validation = validate_schedule(c);
    if (!validation.ok) return {{"ok", false}, {"message", QString::fromStdString(validation.error)}};
    QString error;
    if (!checkProfile(QString::fromStdString(c.profile_id), QString::fromStdString(c.target), &error))
        return {{"ok", false}, {"message", error}};
    // Slots before this moment are never replayed after an edit.
    c.anchor_ms = env_->nowMs();
    if (existing) {
        *existing = next;
        saveRow(*existing);
    } else {
        c.id = uid().toStdString();
        next.created_ms = c.anchor_ms;
        insertRow(next);
        entries_.append(next);
    }
    emit changed();
    return {{"ok", true}, {"id", QString::fromStdString(c.id)},
            {"message", tr("Saved schedule \"%1\"").arg(QString::fromStdString(c.name))}};
}

bool ScheduleController::remove(const QString& id) {
    if (!ready_ || !find(id)) return false;
    Connection connection(database_);
    if (!connection.exec("DELETE FROM schedules WHERE id=?", {id})) return false;
    entries_.removeIf([&](const Entry& entry) { return QString::fromStdString(entry.core.id) == id; });
    emit changed();
    return true;
}

bool ScheduleController::setEnabled(const QString& id, bool enabled) {
    auto* entry = find(id);
    if (!ready_ || !entry) return false;
    entry->core.enabled = enabled;
    entry->core.anchor_ms = env_->nowMs();  // no catching up on slots that passed while it was off
    entry->waiting.clear();
    saveRow(*entry);
    emit changed();
    return true;
}

void ScheduleController::record(Entry& entry, const QString& result) {
    entry.last_result = result.left(kResultLimit);
    entry.last_result_ms = env_->nowMs();
    entry.waiting.clear();
    saveOutcome(entry);
}

void ScheduleController::tick() {
    if (!ready_ || entries_.isEmpty()) return;
    const auto now = env_->nowMs();
    const auto& zone = env_->zone();
    const auto state = env_->systemState();
    bool dirty = false;
    for (auto& entry : entries_) {
        if (!entry.batch.isEmpty()) continue;  // already running
        const auto name = QString::fromStdString(entry.core.name);
        const auto decision = decide_schedule(entry.core, now, zone, state);
        const auto reason = QString::fromStdString(decision.reason);
        switch (decision.action) {
        case ScheduleAction::wait:
            if (!entry.waiting.isEmpty()) { entry.waiting.clear(); dirty = true; }
            break;
        case ScheduleAction::defer:
            if (entry.waiting != reason) { entry.waiting = reason; dirty = true; }
            break;
        case ScheduleAction::skip_missed:
            entry.core.anchor_ms = now;
            record(entry, tr("Skipped: a scheduled run was missed"));
            emit eventRaised(tr("Scheduled scan skipped"), tr("\"%1\" missed its scheduled time and was skipped.").arg(name), true);
            dirty = true;
            break;
        case ScheduleAction::run: {
            if (jobs_->busy()) {
                const auto busy = tr("Waiting: another scan is running");
                if (entry.waiting != busy) { entry.waiting = busy; dirty = true; }
                break;
            }
            const auto result = jobs_->startProfile(QString::fromStdString(entry.core.profile_id), QString::fromStdString(entry.core.target));
            entry.core.anchor_ms = now;
            entry.last_run_ms = now;
            dirty = true;
            if (result.value("ok").toBool()) {
                entry.batch = result.value("batch").toString();
                record(entry, entry.batch.isEmpty() ? tr("Started") : kRunning);
            } else {
                record(entry, tr("Could not start: %1").arg(result.value("message").toString()));
                emit eventRaised(tr("Scheduled scan could not start"), tr("\"%1\" did not start. Open Schedules for the reason.").arg(name), true);
            }
            break;
        }
        }
    }
    if (dirty) emit changed();
}

void ScheduleController::onFinished(const QString& batch, const QString& summary) {
    for (auto& entry : entries_) {
        if (entry.batch.isEmpty() || entry.batch != batch) continue;
        entry.batch.clear();
        record(entry, summary);
        emit changed();
        return;
    }
}

void ScheduleController::adoptForTest(const QVariantList& rows) {
    entries_.clear();
    int index = 0;
    for (const auto& value : rows) {
        const auto row = value.toMap();
        Entry entry;
        auto& c = entry.core;
        c.id = QStringLiteral("test-%1").arg(++index).toStdString();
        c.name = row.value("name").toString().toStdString();
        c.profile_id = row.value("profileId").toString().toStdString();
        c.target = row.value("target").toString().toStdString();
        c.cadence = parse_cadence(row.value("cadence", "daily").toString().toStdString()).value_or(Cadence::daily);
        c.weekdays = row.value("weekdays", kAllWeekdays).toInt();
        c.minute_of_day = row.value("minuteOfDay", 120).toInt();
        c.interval_minutes = row.value("intervalMinutes", 360).toInt();
        c.enabled = row.value("enabled", true).toBool();
        c.conditions.only_when_idle = row.value("onlyIdle").toBool();
        c.conditions.only_on_ac_power = row.value("onlyAc").toBool();
        c.conditions.missed = parse_missed_policy(row.value("missed", "run").toString().toStdString()).value_or(MissedPolicy::run_when_possible);
        c.anchor_ms = env_->nowMs();
        entry.last_result = row.value("lastResult").toString();
        entry.last_result_ms = entry.last_result.isEmpty() ? 0 : env_->nowMs();
        entry.waiting = row.value("waiting").toString();
        if (row.value("running").toBool()) entry.batch = QStringLiteral("test-batch");
        entries_.append(entry);
    }
    emit changed();
}

void ScheduleController::start(int intervalMs) {
    timer_.start(intervalMs);
    QTimer::singleShot(0, this, &ScheduleController::tick);
}

QVariantMap ScheduleController::toMap(const Entry& entry) const {
    const auto& c = entry.core;
    qint64 next = 0;
    if (const auto value = next_run(c, c.anchor_ms, env_->zone())) next = *value;
    QString profileName = QString::fromStdString(c.profile_id);
    for (const auto& value : jobs_->profiles()) {
        const auto profile = value.toMap();
        if (profile.value("id").toString() == profileName) { profileName = profile.value("name").toString(); break; }
    }
    return {{"id", QString::fromStdString(c.id)}, {"name", QString::fromStdString(c.name)},
            {"profileId", QString::fromStdString(c.profile_id)}, {"profileName", profileName},
            {"target", QString::fromStdString(c.target)}, {"cadence", QString::fromUtf8(cadence_name(c.cadence).data())},
            {"cadenceText", QString::fromStdString(describe_cadence(c))}, {"weekdays", c.weekdays},
            {"minuteOfDay", c.minute_of_day}, {"intervalMinutes", c.interval_minutes}, {"enabled", c.enabled},
            {"onlyIdle", c.conditions.only_when_idle}, {"onlyAc", c.conditions.only_on_ac_power},
            {"skipFullscreen", c.conditions.skip_when_fullscreen},
            {"missed", QString::fromUtf8(missed_policy_name(c.conditions.missed).data())},
            {"nextRunMs", next}, {"nextRun", c.enabled ? localText(next) : QString()},
            {"lastRun", localText(entry.last_run_ms)}, {"lastResult", entry.last_result},
            {"lastResultTime", localText(entry.last_result_ms)}, {"waiting", entry.waiting},
            {"running", !entry.batch.isEmpty()}};
}

QVariantList ScheduleController::schedules() const {
    QVariantList rows;
    for (const auto& entry : entries_) rows.append(toMap(entry));
    return rows;
}

QVariantList ScheduleController::profiles() const { return jobs_->profiles(); }

QString ScheduleController::nextRunSummary() const {
    const Entry* best = nullptr;
    qint64 bestMs = 0;
    for (const auto& entry : entries_) {
        if (!entry.core.enabled) continue;
        const auto value = next_run(entry.core, entry.core.anchor_ms, env_->zone());
        if (value && (!best || *value < bestMs)) { best = &entry; bestMs = *value; }
    }
    if (!best) return tr("No scheduled scans. Nothing runs on its own.");
    return tr("Next scheduled scan: %1, %2").arg(QString::fromStdString(best->core.name), localText(bestMs));
}

} // namespace zeroday
