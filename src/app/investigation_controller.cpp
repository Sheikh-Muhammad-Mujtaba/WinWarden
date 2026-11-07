#include "app/investigation_controller.hpp"
#include "app/geo_store.hpp"
#include "app/report_store.hpp"
#include <QFile>
#include "platform/collectors.hpp"
#include "platform/patterns.hpp"
#include "platform/local_paths.hpp"
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QSet>
#include <QRegularExpression>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QTimer>
#include <QUuid>

namespace zeroday {
namespace {
QString uid() { return QUuid::createUuid().toString(QUuid::WithoutBraces); }
QString now() { return QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs); }
struct Db {
    QString name = uid(); QSqlDatabase connection;
    explicit Db(const QString& path) : connection(QSqlDatabase::addDatabase("QSQLITE", name)) {
        connection.setDatabaseName(path); connection.setConnectOptions("QSQLITE_BUSY_TIMEOUT=5000");
        if (connection.open()) { QSqlQuery query(connection); query.exec("PRAGMA foreign_keys=ON"); }
    }
    ~Db() { connection.close(); connection = {}; QSqlDatabase::removeDatabase(name); }
};
bool sql(QSqlDatabase& db, const QString& statement, const QVariantList& args, QString* error) {
    QSqlQuery query(db);
    if (!query.prepare(statement)) { *error = query.lastError().text(); return false; }
    for (const auto& arg : args) query.addBindValue(arg);
    if (!query.exec()) { *error = query.lastError().text(); return false; }
    return true;
}
QString saveReport(const QString& path, QVariantMap* report, const QString& started, const QString& feedDate) {
    Db db(path); QString error;
    if (!db.connection.isOpen()) return db.connection.lastError().text();
    if (!db.connection.transaction()) return db.connection.lastError().text();
    const auto id = uid();
    const auto finished = now();
    QString state = "completed";
    for (const auto& entry : report->value("coverage").toList()) {
        const auto status = entry.toMap().value("state").toString();
        if (status == "cancelled") { state = "cancelled"; break; }
        if (status != "completed") state = "partial";
    }
    report->insert("id", id); report->insert("started", started); report->insert("finished", finished);
    report->insert("state", state); report->insert("indicatorDate", feedDate);
    if (!sql(db.connection, "INSERT INTO scans(id,started_utc,finished_utc,platform,mode,state,configuration_json) VALUES(?,?,?,?,?,?,?)",
        {id, started, finished,
#ifdef Q_OS_WIN
        "windows",
#else
        "other",
#endif
        "standard", state, QString::fromUtf8(QJsonDocument::fromVariant(QVariantMap{{"collector", report->value("module")}}).toJson(QJsonDocument::Compact))}, &error)) return error;
    auto findings = report->value("findings").toList();
    QSet<QString> seen;
    QHash<QString, QString> fileObservations;
    QVariantList persisted;
    for (auto entry : findings) {
        auto row = entry.toMap();
        const auto digest = QString::fromLatin1(QCryptographicHash::hash((row.value("location").toString() + "|" + row.value("indicator").toString() + "|" + row.value("evidence").toString()).toUtf8(), QCryptographicHash::Sha256).toHex());
        if (seen.contains(digest)) continue;
        seen.insert(digest);
        const QString findingId = uid(); row.insert("id", findingId); row.insert("ignored", false);
        const auto module = report->value("module").toString();
        QString kind = module == "registry" ? "registry_record" : module == "browser" ? "browser_record" : "network_endpoint";
        QVariant fileObservation;
        if (!row.value("fileSha256").toString().isEmpty()) {
            kind = "local_file";
            const auto sha = row.value("fileSha256").toString(), identity = row.value("fileIdentity").toString(), filePath = row.value("filePath").toString();
            if (!sql(db.connection, "INSERT INTO file_contents(sha256,size_bytes,first_seen_utc,last_seen_utc) VALUES(?,?,?,?) ON CONFLICT(sha256) DO UPDATE SET last_seen_utc=excluded.last_seen_utc",
                {sha, row.value("fileSize"), finished, finished}, &error)) return error;
            if (!fileObservations.contains(identity)) {
                const auto observation = uid();
                if (!sql(db.connection, "INSERT INTO file_observations(id,scan_id,platform_identity,observed_path,extension,sha256,hash_state,outcome,observed_utc) VALUES(?,?,?,?,?,?,'complete','completed',?)",
                    {observation, id, identity, filePath, "." + QFileInfo(filePath).suffix().toLower(), sha, finished}, &error)) return error;
                fileObservations.insert(identity, observation);
            }
            fileObservation = fileObservations.value(identity); row["sha256"] = sha;
        }
        row["artifactKind"] = kind;
        if (!sql(db.connection, "INSERT INTO findings(id,scan_id,file_observation_id,artifact_kind,evidence_digest,evidence_grade,verdict,indicator,indicator_tier,source,rule_id,rule_version,observed_utc,explanation) VALUES(?,?,?,?,?,?,?,?,?,?,?,?,?,?)",
            {findingId, id, fileObservation, kind, digest, row.value("evidence"), row.value("verdict", "needs_review"), row.value("indicator"), row.value("tier"), row.value("source"),
                row.value("ruleId", module + "-ioc"), row.value("ruleVersion", "1"), finished, row.value("explanation")}, &error)) return error;
        persisted.append(row);
    }
    report->insert("findings", persisted);
    if (report->value("module") == "network") {
        if (!sql(db.connection, "INSERT INTO network_sessions(id,started_utc,finished_utc,provider,visibility_note) VALUES(?,?,?,?,?)",
            {id, started, finished, "windows-ip-helper-owner-pid", "Passive snapshot; no URLs, payloads or request/byte counts"}, &error)) return error;
        for (const auto& item : report->value("observations").toList()) {
            const auto row = item.toMap();
            const auto observation = uid();
            if (!sql(db.connection, "INSERT INTO network_observations(id,session_id,protocol,address_family,kind,pid,process_started_utc,process_path,local_address,local_port,remote_address,remote_port,socket_state,observed_utc,source,visibility_note) VALUES(?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?)",
                {observation, id, row.value("protocol").toString().toLower(), row.value("family"), row.value("kind"), row.value("pid").toInt(),
                    row.value("processStarted"), row.value("process"), row.value("localAddress"), row.value("localPort"), row.value("remoteAddress"),
                    row.value("remotePort"), row.value("state"), row.value("observed"), "IP Helper owner-PID", row.value("visibility")}, &error)) return error;
            for (const auto& finding : persisted) {
                const auto evidence = finding.toMap();
                if (evidence.value("pid") == row.value("pid") && evidence.value("indicator") == row.value("remoteAddress"))
                    if (!sql(db.connection, "INSERT INTO network_finding_links(observation_id,finding_id) VALUES(?,?)", {observation, evidence.value("id")}, &error)) return error;
            }
        }
    }
    for (const auto& entry : report->value("coverage").toList()) {
        const auto row = entry.toMap();
        if (!sql(db.connection, "INSERT OR REPLACE INTO coverage(scan_id,check_id,state,reason) VALUES(?,?,?,?)", {id, row.value("check"), row.value("state"), row.value("reason")}, &error)) return error;
    }
    if (!sql(db.connection, "INSERT INTO investigation_reports(scan_id,report_json) VALUES(?,?)", {id, QString::fromUtf8(QJsonDocument::fromVariant(*report).toJson(QJsonDocument::Compact))}, &error)) return error;
    if (!db.connection.commit()) return db.connection.lastError().text();
    return {};
}
}
QString persistInvestigationReport(const QString& database, QVariantMap* report, const QString& started, const QString& indicatorDate) {
    auto persisted = *report;
    const auto error = saveReport(database, &persisted, started, indicatorDate);
    if (error.isEmpty()) *report = std::move(persisted);
    return error;
}
InvestigationController::InvestigationController(bool ready, QString database, QObject* parent)
    : QObject(parent), database_(std::move(database)), ready_(ready) {
    IndicatorStore store;
    indicator_info_ = store.load() ? QString("%1 published indicators · curated %2 · offline matching").arg(store.size()).arg(store.asOf()) : store.error();
    status_ = "Choose a check. Registry and browser scans read local artifacts only.";
    land_ = GeoStore::landPolygons();
    geo_status_ = ready_ && QFileInfo::exists(QFileInfo(database_).absolutePath() + "/geo.json") ?
        "Offline dataset installed; refresh a network snapshot to apply it." : "No location dataset. Import licensed offline prefix data to map observed endpoints.";
    if (ready_) {
        reloadHistory();
        QTimer::singleShot(0, this, &InvestigationController::refreshDrives);
        auto* timer = new QTimer(this);
        timer->setInterval(15000);
        connect(timer, &QTimer::timeout, this, &InvestigationController::refreshDrives); timer->start();
    }
}
InvestigationController::~InvestigationController() {
    cancelled_ = true;
    if (thread_) thread_->wait();
    if (drive_thread_) drive_thread_->wait();
}
void InvestigationController::refreshDrives() {
    if (drive_thread_) return;
    auto* worker = QThread::create([this] {
        const auto rows = discoverDrives();
        QMetaObject::invokeMethod(this, [this, rows] { drives_ = rows; emit drivesChanged(); }, Qt::QueuedConnection);
    });
    drive_thread_ = worker;
    connect(worker, &QThread::finished, this, [this, worker] { drive_thread_ = nullptr; worker->deleteLater(); emit drivesChanged(); });
    worker->start(); emit drivesChanged();
}
void InvestigationController::scanRegistry() { start("registry"); }
void InvestigationController::scanBrowsers() { start("browser"); }
void InvestigationController::scanHost() { start("host"); }
void InvestigationController::scanNetwork() { start("network"); }
bool InvestigationController::patternsAvailable() const { return patternEngineAvailable(); }
void InvestigationController::scanPatterns(const QString& root) { start("patterns", root); }
void InvestigationController::cancel() { cancelled_ = true; status_ = "Cancelling; partial coverage will be recorded."; emit changed(); }
void InvestigationController::start(const QString& module, const QString& root) {
    if (busy_) return;
    if (!ready_) { status_ = "Database unavailable"; emit changed(); return; }
    busy_ = true; cancelled_ = false; status_ = "Starting " + module + " checks"; emit changed();
    const auto started = now();
    auto* worker = QThread::create([this, module, started, root] {
        IndicatorStore indicators; QVariantMap report; QString error;
        if (!indicators.load()) error = indicators.error();
        else {
            Progress progress = [this](const QString& status) { QMetaObject::invokeMethod(this, [this, status] { status_ = status; emit changed(); }, Qt::QueuedConnection); };
            if (module == "registry") report = collectRegistry(indicators, cancelled_, progress);
            else if (module == "browser") report = collectBrowsers(indicators, cancelled_, progress);
            else if (module == "patterns") report = collectPatterns(root, cancelled_, progress, QFileInfo(database_).absolutePath());
            else if (module == "network") {
                report = collectNetwork(indicators, cancelled_, progress);
                enrichNetworkMap(&report, QFileInfo(database_).absolutePath() + "/geo.json", cancelled_);
            }
            else report = collectHosts(indicators, cancelled_, progress);
            error = persistInvestigationReport(database_, &report, started, indicators.asOf());
        }
        QMetaObject::invokeMethod(this, [this, report, error] {
            report_ = report;
            status_ = error.isEmpty() ? QString("%1 scan %2: %3 checked, %4 indicator findings. Review coverage below.")
                .arg(report.value("module").toString(), report.value("state").toString()).arg(report.value("checked").toInt()).arg(report.value("findings").toList().size())
                : "Scan/report error: " + error;
            reloadHistory(); emit reportChanged(); emit changed();
        }, Qt::QueuedConnection);
    });
    thread_ = worker;
    connect(worker, &QThread::finished, this, [this, worker] { thread_ = nullptr; busy_ = false; worker->deleteLater(); emit changed(); });
    worker->start();
}
void InvestigationController::reloadHistory() {
    if (!ready_) return;
    Db db(database_); QSqlQuery query(db.connection);
    if (!query.exec("SELECT id,started_utc,finished_utc,state,configuration_json,(SELECT count(*) FROM findings f WHERE f.scan_id=s.id) FROM scans s ORDER BY started_utc DESC LIMIT 200")) return;
    history_.clear();
    while (query.next()) history_.append(QVariantMap{{"id", query.value(0)}, {"started", query.value(1)}, {"finished", query.value(2)}, {"state", query.value(3)},
        {"configuration", query.value(4)}, {"findings", query.value(5)}});
    emit historyChanged();
}
void InvestigationController::loadScan(const QString& id) {
    if (!ready_ || busy_) return;
    Db db(database_); QSqlQuery query(db.connection);
    query.prepare("SELECT started_utc,finished_utc,state,configuration_json FROM scans WHERE id=?"); query.addBindValue(id);
    if (!query.exec() || !query.next()) { status_ = "Saved scan unavailable"; emit changed(); return; }
    const QVariantMap metadata{{"started", query.value(0)}, {"finished", query.value(1)}, {"state", query.value(2)}, {"configuration", query.value(3)}};
    query.finish();
    query.prepare("SELECT report_json FROM investigation_reports WHERE scan_id=?"); query.addBindValue(id);
    if (query.exec() && query.next()) report_ = QJsonDocument::fromJson(query.value(0).toByteArray()).toVariant().toMap();
    else {
        report_ = {{"id", id}, {"module", "filesystem"}};
        query.prepare("SELECT f.id, o.observed_path, f.indicator, f.indicator_tier, f.evidence_grade, f.verdict, f.explanation, f.source, o.sha256 FROM findings f LEFT JOIN file_observations o ON f.file_observation_id=o.id WHERE f.scan_id=? LIMIT 1000");
        query.addBindValue(id); QVariantList rows;
        if (query.exec()) while (query.next()) rows.append(QVariantMap{{"id", query.value(0)}, {"location", query.value(1)}, {"indicator", query.value(2)}, {"tier", query.value(3)},
            {"evidence", query.value(4)}, {"verdict", query.value(5)}, {"explanation", query.value(6)}, {"source", query.value(7)}, {"sha256", query.value(8)}});
        report_.insert("findings", rows);
        query.prepare("SELECT check_id,state,reason FROM coverage WHERE scan_id=?"); query.addBindValue(id); rows.clear();
        if (query.exec()) while (query.next()) rows.append(QVariantMap{{"check", query.value(0)}, {"state", query.value(1)}, {"reason", query.value(2)}});
        report_.insert("coverage", rows);
        query.prepare("SELECT count(*) FROM file_observations WHERE scan_id=?"); query.addBindValue(id);
        if (query.exec() && query.next()) report_.insert("checked", query.value(0));
        query.prepare("SELECT extension,discovered,completed,skipped,failed,hashed,bytes_read FROM extension_statistics WHERE scan_id=? ORDER BY discovered DESC");
        query.addBindValue(id); rows.clear();
        if (query.exec()) while (query.next()) rows.append(QVariantMap{{"extension", query.value(0)}, {"discovered", query.value(1)},
            {"completed", query.value(2)}, {"skipped", query.value(3)}, {"failed", query.value(4)}, {"hashed", query.value(5)}, {"bytesRead", query.value(6)}});
        report_.insert("extensions", rows);
        query.prepare("SELECT count(*) FROM findings WHERE scan_id=?"); query.addBindValue(id);
        if (query.exec() && query.next()) {
            report_.insert("totalFindings", query.value(0));
            report_.insert("findingsLimited", query.value(0).toInt() > 1000);
        }
        report_.insert("inventoryNote", "Summary report includes extension totals and up to 1000 findings; full file observations remain in the local database.");
    }
    for (auto at = metadata.cbegin(); at != metadata.cend(); ++at) report_.insert(at.key(), at.value());
    auto rows = report_.value("findings").toList();
    for (auto& rowValue : rows) {
        auto row = rowValue.toMap();
        query.prepare("SELECT count(*) FROM ignore_rules WHERE finding_id=? AND revoked_utc IS NULL AND (expires_utc IS NULL OR expires_utc>?)");
        query.addBindValue(row.value("id")); query.addBindValue(now());
        row["ignored"] = query.exec() && query.next() && query.value(0).toInt() > 0; rowValue = row;
    }
    report_.insert("findings", rows); status_ = "Loaded saved scan " + id; emit reportChanged(); emit changed();
}
void InvestigationController::exportReport(const QUrl& destination) {
    if (report_.isEmpty()) { status_ = "Select a saved scan first"; emit changed(); return; }
    const auto path = destination.toLocalFile();
    const auto problem = localPathProblem(QFileInfo(path).absolutePath());
    if (!destination.isLocalFile() || path.isEmpty() || QFileInfo(path).fileName().contains(':') || !problem.isEmpty() || (!localPathProblem(path).isEmpty() && QFileInfo::exists(path))) {
        status_ = "Export requires a local non-reparse destination"; emit changed(); return;
    }
    QSaveFile file(path);
    const auto bytes = QJsonDocument::fromVariant(report_).toJson(QJsonDocument::Indented);
    if (!file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size() || !file.commit()) status_ = "Export failed: " + file.errorString();
    else status_ = "Report exported to " + path;
    emit changed();
}
bool InvestigationController::setIgnored(const QString& finding, bool ignored) {
    if (!ready_ || busy_) return false;
    Db db(database_); QString error;
    const bool ok = ignored ? sql(db.connection, "INSERT INTO ignore_rules(id,scope,finding_id,created_utc,reason) VALUES(?,'finding',?,?,?)", {uid(), finding, now(), "User review decision"}, &error)
        : sql(db.connection, "UPDATE ignore_rules SET revoked_utc=? WHERE finding_id=? AND revoked_utc IS NULL", {now(), finding}, &error);
    if (ok) {
        emit dispositionChanged(finding, ignored);
        auto rows = report_.value("findings").toList();
        for (auto& item : rows) { auto row = item.toMap(); if (row.value("id") == finding) { row["ignored"] = ignored; item = row; } }
        report_["findings"] = rows; emit reportChanged();
        status_ = ignored ? "Finding ignored; evidence retained" : "Finding returned to review";
    } else status_ = "Cannot update ignore decision: " + error;
    emit changed();
    return ok;
}
void InvestigationController::lookupHash(const QString& input) {
    const auto hash = input.trimmed().toLower();
    if (!ready_ || !QRegularExpression("^[a-f0-9]{64}$").match(hash).hasMatch()) return;
    Db db(database_); QSqlQuery q(db.connection);
    q.prepare("SELECT size_bytes,first_seen_utc,last_seen_utc,(SELECT count(*) FROM file_observations WHERE sha256=?) FROM file_contents WHERE sha256=?");
    q.addBindValue(hash); q.addBindValue(hash);
    if (!q.exec() || !q.next()) { content_history_.clear(); status_ = "Content hash is not in local history"; emit changed(); return; }
    content_history_ = {{"sha256", hash}, {"size", q.value(0)}, {"firstSeen", q.value(1)}, {"lastSeen", q.value(2)}, {"observations", q.value(3)}};
    q.prepare("SELECT o.observed_path,o.observed_utc,o.scan_id,f.rule_id,f.verdict,f.explanation,EXISTS(SELECT 1 FROM ignore_rules i WHERE i.finding_id=f.id AND i.revoked_utc IS NULL AND (i.expires_utc IS NULL OR i.expires_utc>?)) FROM file_observations o LEFT JOIN findings f ON f.file_observation_id=o.id WHERE o.sha256=? ORDER BY o.observed_utc DESC LIMIT 100");
    q.addBindValue(now()); q.addBindValue(hash); QVariantList rows;
    if (q.exec()) while (q.next()) rows.append(QVariantMap{{"path", q.value(0)}, {"observed", q.value(1)}, {"scanId", q.value(2)}, {"rule", q.value(3)},
        {"verdict", q.value(4)}, {"explanation", q.value(5)}, {"ignored", q.value(6).toBool()}});
    content_history_.insert("recent", rows);
    status_ = "Loaded hash recurrence and prior decisions; history alone is not a malware verdict."; emit changed();
}
void InvestigationController::importGeo(const QUrl& source) {
    if (!ready_ || busy_) return;
    if (!source.isLocalFile() || !localPathProblem(source.toLocalFile()).isEmpty()) { geo_status_ = "Select a local non-reparse JSON dataset"; emit changed(); return; }
    busy_ = true; geo_status_ = "Validating offline location data…"; emit changed();
    auto* worker = QThread::create([this, source] {
        QFile input(source.toLocalFile()); QString status; GeoStore store;
        if (!input.open(QIODevice::ReadOnly) || input.size() > 16 * 1024 * 1024) status = "Geo import unavailable or exceeds 16 MiB";
        else {
            const auto bytes = input.readAll();
            if (!store.parse(bytes)) status = store.error();
            else {
                const auto path = QFileInfo(database_).absolutePath() + "/geo.json";
                QSaveFile file(path);
                if (!localPathProblem(QFileInfo(path).absolutePath()).isEmpty() || (QFileInfo::exists(path) && !localPathProblem(path).isEmpty()) ||
                    !file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size() || !file.commit()) status = "Could not save offline dataset";
                else status = QString("%1 prefixes · %2. Refresh network snapshot to apply.").arg(store.size()).arg(store.source());
            }
        }
        QMetaObject::invokeMethod(this, [this, status] { geo_status_ = status; emit changed(); }, Qt::QueuedConnection);
    });
    thread_ = worker;
    connect(worker, &QThread::finished, this, [this, worker] { thread_ = nullptr; busy_ = false; worker->deleteLater(); emit changed(); });
    worker->start();
}
void InvestigationController::forgetScan(const QString& id) {
    if (!ready_ || busy_ || id.isEmpty()) return;
    busy_ = true; status_ = "Removing selected scan metadata…"; emit changed();
    auto* worker = QThread::create([this, id] {
        QString error;
        {
            Db db(database_); QSqlQuery q(db.connection);
            q.prepare("SELECT count(*) FROM action_journal a JOIN findings f ON a.finding_id=f.id WHERE f.scan_id=?"); q.addBindValue(id);
            if (!q.exec() || !q.next()) error = q.lastError().text();
            else if (q.value(0).toInt()) error = "Scan has response/recovery records and must be retained to protect quarantine recovery.";
            q.finish();
            if (error.isEmpty()) {
                if (!db.connection.transaction()) error = db.connection.lastError().text();
                const QStringList statements{
                    "DELETE FROM network_finding_links WHERE finding_id IN (SELECT id FROM findings WHERE scan_id=?)",
                    "DELETE FROM ignore_rules WHERE finding_id IN (SELECT id FROM findings WHERE scan_id=?)",
                    "DELETE FROM findings WHERE scan_id=?", "DELETE FROM coverage WHERE scan_id=?",
                    "DELETE FROM extension_statistics WHERE scan_id=?", "DELETE FROM investigation_reports WHERE scan_id=?",
                    "DELETE FROM file_observations WHERE scan_id=?", "DELETE FROM network_observations WHERE session_id=?",
                    "DELETE FROM network_sessions WHERE id=?", "DELETE FROM scans WHERE id=?"};
                for (const auto& statement : statements) if (error.isEmpty()) sql(db.connection, statement, {id}, &error);
                if (error.isEmpty()) sql(db.connection, "DELETE FROM file_contents WHERE NOT EXISTS(SELECT 1 FROM file_observations WHERE sha256=file_contents.sha256) AND NOT EXISTS(SELECT 1 FROM ignore_rules WHERE sha256=file_contents.sha256) AND NOT EXISTS(SELECT 1 FROM action_journal WHERE expected_sha256=file_contents.sha256) AND NOT EXISTS(SELECT 1 FROM quarantine_entries WHERE sha256=file_contents.sha256)", {}, &error);
                if (!error.isEmpty()) db.connection.rollback();
                else if (!db.connection.commit()) error = db.connection.lastError().text();
            }
        }
        QMetaObject::invokeMethod(this, [this, error, id] {
            if (error.isEmpty()) { if (report_.value("id") == id) { report_.clear(); emit reportChanged(); } content_history_.clear(); }
            status_ = error.isEmpty() ? "Selected scan metadata removed; no scanned file was changed." : error;
            reloadHistory(); emit changed();
        }, Qt::QueuedConnection);
    });
    thread_ = worker;
    connect(worker, &QThread::finished, this, [this, worker] { thread_ = nullptr; busy_ = false; worker->deleteLater(); emit changed(); });
    worker->start();
}
}
