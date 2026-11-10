#include "app/job_runner.hpp"

#include "app/investigation_controller.hpp"
#include "app/response_controller.hpp"
#include "app/scan_controller.hpp"
#include "core/scan_profiles.hpp"
#include "platform/local_paths.hpp"

#include <QDateTime>
#include <QDebug>
#include <algorithm>
#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QTimer>
#include <QUuid>

namespace zeroday {
namespace {
constexpr int kRecentLimit = 50;

QString uid() { return QUuid::createUuid().toString(QUuid::WithoutBraces); }
QString now() { return QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs); }

// Short-lived connection owned by the calling (main) thread.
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

QString checkLabel(const QString& kind) {
    if (kind == "registry") return QObject::tr("Windows registry");
    if (kind == "browser") return QObject::tr("Browser artifacts");
    if (kind == "host") return QObject::tr("Processes & modules");
    if (kind == "filesystem") return QObject::tr("File system inventory");
    if (kind == "patterns") return QObject::tr("YARA patterns");
    if (kind == "network") return QObject::tr("Network connections");
    return kind;
}

QString checkDescription(const QString& kind) {
    if (kind == "registry") return QObject::tr("Run keys, COM objects and known driver paths.");
    if (kind == "browser") return QObject::tr("History, cookie metadata and storage, without reading secrets.");
    if (kind == "host") return QObject::tr("Running processes, loaded modules, hosts file and DNS cache.");
    if (kind == "filesystem") return QObject::tr("Every file in the target: SHA-256 and indicator matching.");
    if (kind == "patterns") return QObject::tr("Pinned research patterns (optional engine) on the target.");
    if (kind == "network") return QObject::tr("Local TCP/UDP connections and listeners with owning processes.");
    return {};
}
} // namespace

JobRunner::JobRunner(bool ready, QString database, ScanController* scanner, InvestigationController* investigation,
                     ResponseController* response, QObject* parent)
    : QObject(parent), ready_(ready), database_(std::move(database)), scanner_(scanner),
      investigation_(investigation), response_(response) {
    connect(scanner_, &ScanController::scanFinished, this, [this](bool cancelled, bool failed, const QString& message) {
        if (!current_ || current_->kind != "filesystem") return;
        const auto state = cancelled ? QStringLiteral("cancelled") : failed ? QStringLiteral("failed")
                         : message.contains("partial") ? QStringLiteral("partial") : QStringLiteral("completed");
        finishCurrent(state, message);
    });
    connect(investigation_, &InvestigationController::operationFinished, this,
            [this](const QString& module, const QString& state, const QString& message) {
        if (!current_ || current_->kind != module) return;
        finishCurrent(state, message);
    });
    // Another manual operation may have been holding the workers; retry when they settle.
    connect(scanner_, &ScanController::runningChanged, this, &JobRunner::scheduleDispatch);
    connect(investigation_, &InvestigationController::changed, this, &JobRunner::scheduleDispatch);
    connect(response_, &ResponseController::changed, this, &JobRunner::scheduleDispatch);
    loadProfiles();
    loadRecent();
}

QVariantList JobRunner::checks() const {
    QVariantList rows;
    for (const auto kind : {CheckKind::registry, CheckKind::browser, CheckKind::host, CheckKind::filesystem,
                            CheckKind::patterns, CheckKind::network}) {
        const auto id = QString::fromStdString(std::string(check_name(kind)));
        rows.append(QVariantMap{{"id", id}, {"name", checkLabel(id)}, {"description", checkDescription(id)},
                                {"needsTarget", check_needs_target(kind)}});
    }
    return rows;
}

QVariantMap JobRunner::toMap(const Job& job) const {
    return {{"id", job.id}, {"batch", job.batch}, {"profile", job.profile}, {"kind", job.kind},
            {"name", checkLabel(job.kind)}, {"target", job.target}, {"state", job.state}, {"message", job.message},
            {"created", job.created}, {"started", job.started}, {"finished", job.finished}};
}

QVariantList JobRunner::jobs() const {
    QVariantList rows;
    if (current_) rows.append(toMap(*current_));
    for (const auto& job : queue_) rows.append(toMap(job));
    for (const auto& job : recent_) rows.append(toMap(job));
    return rows;
}

QVariantMap JobRunner::current() const { return current_ ? toMap(*current_) : QVariantMap{}; }

QStringList JobRunner::fixedDriveTargets() const {
    QStringList roots;
    for (const auto& value : investigation_->drives()) {
        const auto drive = value.toMap();
        if (drive.value("ready").toBool() && drive.value("kind").toString().compare("Fixed", Qt::CaseInsensitive) == 0)
            roots.append(drive.value("root").toString());
    }
    return roots;
}

QVariantMap JobRunner::startProfile(const QString& id, const QString& target) {
    for (const auto& profile : built_in_profiles()) {
        if (QString::fromStdString(profile.id) != id) continue;
        QStringList checks;
        for (const auto kind : profile.checks) checks.append(QString::fromStdString(std::string(check_name(kind))));
        const bool needsTarget = std::any_of(profile.checks.begin(), profile.checks.end(), check_needs_target);
        QStringList targets;
        if (profile.all_fixed_drives) targets = fixedDriveTargets();
        else if (needsTarget && !target.isEmpty()) targets = {target};
        if (profile.all_fixed_drives && targets.isEmpty())
            return {{"ok", false}, {"message", tr("No ready fixed drive was found. Refresh drives and try again.")}};
        return enqueue(QString::fromStdString(profile.name), checks, targets, profile.all_fixed_drives);
    }
    for (const auto& value : profiles_) {
        const auto profile = value.toMap();
        if (profile.value("id") != id || profile.value("builtIn").toBool()) continue;
        const auto saved = profile.value("target").toString();
        return startChecks(profile.value("checks").toStringList(), target.isEmpty() ? saved : target, profile.value("name").toString());
    }
    return {{"ok", false}, {"message", tr("Unknown scan profile")}};
}

QVariantMap JobRunner::startChecks(const QStringList& checks, const QString& target, const QString& label) {
    std::vector<std::string> names;
    for (const auto& check : checks) names.push_back(check.toStdString());
    const auto validation = validate_profile(label.isEmpty() ? "Custom scan" : label.toStdString(), names);
    if (!validation.ok) return {{"ok", false}, {"message", QString::fromStdString(validation.error)}};
    // A target is only used (and validated) when a chosen check reads files.
    const bool needsTarget = std::any_of(validation.checks.begin(), validation.checks.end(), check_needs_target);
    return enqueue(label.isEmpty() ? tr("Custom scan") : label, checks,
                   needsTarget && !target.isEmpty() ? QStringList{target} : QStringList{});
}

QVariantMap JobRunner::enqueue(const QString& label, const QStringList& checkNames, const QStringList& rawTargets, bool full_hash) {
    if (!ready_) return {{"ok", false}, {"message", tr("Local storage is unavailable; scanning is disabled")}};
    PlanInputs inputs;
    for (const auto& name : checkNames)
        if (const auto kind = parse_check(name.toStdString())) inputs.checks.push_back(*kind);
    QStringList rejected;
    for (const auto& raw : rawTargets) {
        const auto target = QDir::cleanPath(raw);
        const QFileInfo info(target);
        if (target.isEmpty() || !info.isDir() || !localPathProblem(target).isEmpty()) rejected.append(raw);
        else inputs.targets.push_back(target.toStdString());
    }
    if (!rejected.isEmpty())
        return {{"ok", false}, {"message", tr("Choose a local folder or drive that exists: %1").arg(rejected.join(", "))}};
    inputs.patterns_available = investigation_->patternsAvailable();
    const auto planned = plan_jobs(inputs);
    const auto batch = uid();
    const auto created = now();
    int added = 0;
    for (const auto& item : planned) {
        Job job{uid(), batch, label, QString::fromStdString(std::string(check_name(item.kind))),
                QString::fromStdString(item.target), QStringLiteral("queued"), {}, created, {}, {}, full_hash};
        if (!item.skip_reason.empty()) {
            job.state = QStringLiteral("skipped");
            job.message = QString::fromStdString(item.skip_reason);
            job.finished = created;
            persist(job, true);
            record(job);
            continue;
        }
        persist(job, true);
        queue_.append(job);
        ++added;
    }
    emit changed();
    scheduleDispatch();
    return {{"ok", added > 0}, {"queued", added}, {"batch", added > 0 ? batch : QString()},
            {"message", added ? tr("%1: %2 check(s) queued").arg(label).arg(added) : tr("%1: nothing could run").arg(label)}};
}

void JobRunner::scheduleDispatch() {
    if (dispatch_pending_) return;
    dispatch_pending_ = true;
    QTimer::singleShot(0, this, [this] { dispatch_pending_ = false; dispatch(); });
}

void JobRunner::dispatch() {
    if (current_ || queue_.isEmpty()) return;
    // Wait for any operation the user started outside the queue.
    if (scanner_->running() || investigation_->busy() || response_->busy()) return;
    Job job = queue_.takeFirst();
    job.state = QStringLiteral("running");
    job.started = now();
    current_ = job;
    persist(job, false);
    emit changed();
    const bool started = job.kind == "filesystem" ? scanner_->startScanAt(job.target, job.full_hash)
                                                  : investigation_->startModule(job.kind, job.target);
    if (!started) {
        const auto reason = job.kind == "filesystem" ? scanner_->status() : investigation_->status();
        finishCurrent(QStringLiteral("failed"), tr("Could not start: %1").arg(reason));
    }
}

void JobRunner::finishCurrent(const QString& state, const QString& message) {
    if (!current_) return;
    Job job = *current_;
    current_.reset();
    job.state = state;
    job.message = message;
    job.finished = now();
    persist(job, false);
    record(job);
    if (state == QStringLiteral("failed")) emit checkFailed(checkLabel(job.kind));
    const bool batchDone = std::none_of(queue_.begin(), queue_.end(), [&](const Job& queued) { return queued.batch == job.batch; });
    if (batchDone) {
        int ok = 0, total = 0;
        for (const auto& done : recent_) {
            if (done.batch != job.batch) continue;
            ++total;
            ok += done.state == "completed";
        }
        const auto summary = tr("%1 finished: %2 of %3 checks completed fully. Review coverage for the rest.")
                                 .arg(job.profile).arg(ok).arg(total);
        emit batchFinished(job.profile, summary);
        emit batchCompleted(job.batch, summary);
    }
    emit changed();
    scheduleDispatch();
}

void JobRunner::record(Job job) {
    recent_.prepend(std::move(job));
    while (recent_.size() > kRecentLimit) recent_.removeLast();
}

void JobRunner::cancelJob(const QString& id) {
    for (int index = 0; index < queue_.size(); ++index) {
        if (queue_[index].id != id) continue;
        Job job = queue_.takeAt(index);
        job.state = QStringLiteral("cancelled");
        job.message = tr("Cancelled before it started");
        job.finished = now();
        persist(job, false);
        record(job);
        emit changed();
        // Cancelling the last waiting check of a batch ends it without a notification.
        const bool batchOpen = std::any_of(queue_.begin(), queue_.end(), [&](const Job& queued) { return queued.batch == job.batch; }) ||
                               (current_ && current_->batch == job.batch);
        if (!batchOpen) emit batchCompleted(job.batch, tr("%1 was cancelled before it finished.").arg(job.profile));
        return;
    }
    if (current_ && current_->id == id) {
        if (current_->kind == "filesystem") scanner_->cancelScan();
        else investigation_->cancel();
    }
}

void JobRunner::cancelAll() {
    const auto queued = queue_;
    for (const auto& job : queued) cancelJob(job.id);
    if (current_) cancelJob(current_->id);
}

void JobRunner::persist(const Job& job, bool insert) {
    if (!ready_) return;
    Connection connection(database_);
    const QVariant target = job.target.isEmpty() ? QVariant{} : QVariant(job.target);
    // A null QString binds as SQL NULL; the message column is NOT NULL, so bind an empty string.
    const QString message = job.message.isNull() ? QStringLiteral("") : job.message;
    QString error;
    bool ok = false;
    if (insert) {
        ok = connection.exec("INSERT INTO jobs(id,batch_id,profile_name,kind,target,state,message,created_utc,started_utc,finished_utc) "
                        "VALUES(?,?,?,?,?,?,?,?,?,?)",
                        {job.id, job.batch, job.profile, job.kind, target, job.state, message, job.created,
                         job.started.isEmpty() ? QVariant{} : QVariant(job.started),
                         job.finished.isEmpty() ? QVariant{} : QVariant(job.finished)}, &error);
    } else {
        ok = connection.exec("UPDATE jobs SET state=?, message=?, started_utc=?, finished_utc=? WHERE id=?",
                             {job.state, message, job.started.isEmpty() ? QVariant{} : QVariant(job.started),
                              job.finished.isEmpty() ? QVariant{} : QVariant(job.finished), job.id}, &error);
    }
    if (!ok) qWarning().noquote() << "Job record" << job.id << "could not be saved:" << error;
}

void JobRunner::loadRecent() {
    if (!ready_) return;
    Connection connection(database_);
    QSqlQuery query(connection.db);
    if (!query.exec(QString("SELECT id,batch_id,profile_name,kind,COALESCE(target,''),state,message,created_utc,"
                            "COALESCE(started_utc,''),COALESCE(finished_utc,'') FROM jobs ORDER BY created_utc DESC, rowid DESC LIMIT %1")
                        .arg(kRecentLimit)))
        return;
    while (query.next()) {
        recent_.append(Job{query.value(0).toString(), query.value(1).toString(), query.value(2).toString(),
                           query.value(3).toString(), query.value(4).toString(), query.value(5).toString(),
                           query.value(6).toString(), query.value(7).toString(), query.value(8).toString(),
                           query.value(9).toString(), false});
    }
}

void JobRunner::loadProfiles() {
    profiles_.clear();
    for (const auto& profile : built_in_profiles()) {
        QStringList checks;
        for (const auto kind : profile.checks) checks.append(QString::fromStdString(std::string(check_name(kind))));
        const bool needsTarget = !profile.all_fixed_drives &&
            std::any_of(profile.checks.begin(), profile.checks.end(), check_needs_target);
        profiles_.append(QVariantMap{{"id", QString::fromStdString(profile.id)}, {"name", QString::fromStdString(profile.name)},
                                     {"description", QString::fromStdString(profile.description)}, {"checks", checks},
                                     {"allDrives", profile.all_fixed_drives}, {"builtIn", true}, {"target", QString{}},
                                     {"needsTarget", needsTarget}});
    }
    if (ready_) {
        Connection connection(database_);
        QSqlQuery query(connection.db);
        if (query.exec("SELECT id,name,checks_json,COALESCE(target,'') FROM scan_profiles ORDER BY created_utc")) {
            while (query.next()) {
                QStringList checks;
                bool needsTarget = false;
                for (const auto& value : QJsonDocument::fromJson(query.value(2).toByteArray()).array()) {
                    checks.append(value.toString());
                    const auto kind = parse_check(value.toString().toStdString());
                    needsTarget |= kind && check_needs_target(*kind);
                }
                profiles_.append(QVariantMap{{"id", query.value(0)}, {"name", query.value(1)}, {"description", QString{}},
                                             {"checks", checks}, {"allDrives", false}, {"builtIn", false}, {"target", query.value(3)},
                                             {"needsTarget", needsTarget && query.value(3).toString().isEmpty()}});
            }
        }
    }
    emit profilesChanged();
}

QVariantMap JobRunner::saveProfile(const QString& name, const QStringList& checks, const QString& target) {
    if (!ready_) return {{"ok", false}, {"message", tr("Local storage is unavailable")}};
    std::vector<std::string> names;
    for (const auto& check : checks) names.push_back(check.toStdString());
    const auto validation = validate_profile(name.trimmed().toStdString(), names);
    if (!validation.ok) return {{"ok", false}, {"message", QString::fromStdString(validation.error)}};
    QJsonArray array;
    for (const auto kind : validation.checks) array.append(QString::fromStdString(std::string(check_name(kind))));
    Connection connection(database_);
    QString error;
    if (!connection.exec("INSERT INTO scan_profiles(id,name,checks_json,target,created_utc) VALUES(?,?,?,?,?)",
                         {uid(), name.trimmed(), QString::fromUtf8(QJsonDocument(array).toJson(QJsonDocument::Compact)),
                          target.isEmpty() ? QVariant{} : QVariant(QDir::cleanPath(target)), now()}, &error))
        return {{"ok", false}, {"message", tr("Could not save profile: %1").arg(error)}};
    loadProfiles();
    return {{"ok", true}, {"message", tr("Saved profile \"%1\"").arg(name.trimmed())}};
}

bool JobRunner::deleteProfile(const QString& id) {
    if (!ready_) return false;
    Connection connection(database_);
    const bool ok = connection.exec("DELETE FROM scan_profiles WHERE id=?", {id});
    loadProfiles();
    return ok;
}

} // namespace zeroday
