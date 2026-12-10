#include "app/investigation_controller.hpp"
#include "app/geo_store.hpp"
#include "app/elevation.hpp"
#include "app/html_export.hpp"
#include <QCoreApplication>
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
        reloadTrust();
        QTimer::singleShot(0, this, &InvestigationController::refreshDrives);
        auto* timer = new QTimer(this);
        timer->setInterval(15000);
        connect(timer, &QTimer::timeout, this, &InvestigationController::refreshDrives); timer->start();
    }
}
InvestigationController::~InvestigationController() {
    cancelled_ = true;
    if (thread_) thread_->wait();
    if (export_thread_) export_thread_->wait();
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
bool InvestigationController::startModule(const QString& module, const QString& root) {
    static const QStringList kModules{"registry", "browser", "host", "network", "patterns"};
    return kModules.contains(module) && start(module, root);
}
bool InvestigationController::start(const QString& module, const QString& root) {
    if (busy_) return false;
    if (!ready_) { status_ = "Database unavailable"; emit changed(); return false; }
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
    connect(worker, &QThread::finished, this, [this, worker, module] {
        thread_ = nullptr; busy_ = false; worker->deleteLater(); emit changed();
        const auto state = status_.startsWith("Scan/report error") ? QStringLiteral("failed")
                         : report_.value("state").toString().isEmpty() ? QStringLiteral("failed") : report_.value("state").toString();
        emit operationFinished(module, state, status_);
    });
    worker->start();
    return true;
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
        query.prepare("SELECT f.id, o.observed_path, f.indicator, f.indicator_tier, f.evidence_grade, f.verdict, f.explanation, f.source, o.sha256, f.rule_id FROM findings f LEFT JOIN file_observations o ON f.file_observation_id=o.id WHERE f.scan_id=? LIMIT 1000");
        query.addBindValue(id); QVariantList rows;
        if (query.exec()) while (query.next()) rows.append(QVariantMap{{"id", query.value(0)}, {"scanId", id}, {"location", query.value(1)}, {"indicator", query.value(2)}, {"tier", query.value(3)},
            {"evidence", query.value(4)}, {"verdict", query.value(5)}, {"explanation", query.value(6)}, {"source", query.value(7)}, {"sha256", query.value(8)},
            {"rule", query.value(9)}, {"artifactKind", "local_file"}});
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
    report_.insert("findings", rows); annotateTrust(&report_);
    status_ = "Loaded saved scan " + id; emit reportChanged(); emit changed();
}
QString InvestigationController::exportDestinationProblem(const QUrl& destination) const {
    const auto path = destination.toLocalFile();
    if (!destination.isLocalFile() || path.isEmpty() || QFileInfo(path).fileName().contains(':') ||
        !localPathProblem(QFileInfo(path).absolutePath()).isEmpty() || (QFileInfo::exists(path) && !localPathProblem(path).isEmpty()))
        return QStringLiteral("Export requires a local non-reparse destination");
    return {};
}
void InvestigationController::exportReport(const QUrl& destination) {
    if (report_.isEmpty()) { status_ = "Select a saved scan first"; emit changed(); return; }
    const auto path = destination.toLocalFile();
    if (const auto problem = exportDestinationProblem(destination); !problem.isEmpty()) { status_ = problem; emit changed(); return; }
    QSaveFile file(path);
    const auto bytes = QJsonDocument::fromVariant(report_).toJson(QJsonDocument::Indented);
    if (!file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size() || !file.commit()) status_ = "Export failed: " + file.errorString();
    else status_ = "Report exported to " + path;
    emit changed();
}
void InvestigationController::exportHtmlReport(const QUrl& destination, bool redact) {
    if (report_.isEmpty()) { status_ = "Select a saved scan first"; emit changed(); return; }
    if (export_thread_) { status_ = "A report is already being saved"; emit changed(); return; }
    if (const auto problem = exportDestinationProblem(destination); !problem.isEmpty()) {
        status_ = problem; emit changed(); emit exportFinished(false, {}); return;
    }
    const auto path = destination.toLocalFile();
    HtmlExportContext context{database_, QCoreApplication::applicationVersion(), indicator_info_, isProcessElevated(), redact};
    const auto snapshot = report_;
    auto* worker = QThread::create([this, path, context, snapshot] {
        const auto data = buildHtmlReportData(snapshot, context);
        report::Options options;
        options.redact = context.redact;
        if (options.redact) options.also_redact = extraRedactions();
        const auto error = writeHtmlReport(path, data, options);
        QMetaObject::invokeMethod(this, [this, path, error] {
            status_ = error.isEmpty() ? "HTML report saved to " + QDir::toNativeSeparators(path) : "Could not save the HTML report: " + error;
            emit changed();
            emit exportFinished(error.isEmpty(), path);
        }, Qt::QueuedConnection);
    });
    export_thread_ = worker;
    connect(worker, &QThread::finished, this, [this, worker] { export_thread_ = nullptr; worker->deleteLater(); emit changed(); });
    status_ = "Saving the HTML report"; emit changed();
    worker->start();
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
namespace {
constexpr int kMaxTrustNote = 500;
constexpr qint64 kMaxTrustImportBytes = 4 * 1024 * 1024;
constexpr int kMaxTrustImportEntries = 100000;
const QRegularExpression& sha256Pattern() {
    static const QRegularExpression pattern("^[a-f0-9]{64}$");
    return pattern;
}
bool isPublishedMatch(const QString& verdict, const QString& tier, const QString& rule) {
    return verdict == "known_malicious" || tier == "vuln-driver" || rule.startsWith("published-");
}
} // namespace

void InvestigationController::annotateTrust(QVariantMap* report) {
    QHash<QString, QVariantMap> active;
    for (const auto& value : trusted_) { const auto row = value.toMap(); active.insert(row.value("sha256").toString(), row); }
    auto rows = report->value("findings").toList();
    for (auto& value : rows) {
        auto row = value.toMap();
        const auto trust = active.value(row.value("sha256").toString());
        const bool published = isPublishedMatch(row.value("verdict").toString(), row.value("tier").toString(),
                                                row.value("rule", row.value("ruleId")).toString());
        row["trusted"] = !trust.isEmpty() && !published;
        row["trustConflict"] = !trust.isEmpty() && published;
        row["trustedUtc"] = trust.value("createdUtc");
        row["trustNote"] = trust.value("note");
        value = row;
    }
    report->insert("findings", rows);
}

void InvestigationController::reloadTrust() {
    if (!ready_) return;
    Db db(database_); QSqlQuery query(db.connection);
    if (!query.exec("SELECT sha256, created_utc, note, example_path FROM trusted_content WHERE revoked_utc IS NULL ORDER BY created_utc DESC")) return;
    trusted_.clear();
    while (query.next()) trusted_.append(QVariantMap{{"sha256", query.value(0)}, {"createdUtc", query.value(1)},
        {"note", query.value(2)}, {"examplePath", query.value(3)}});
    emit trustChanged();
}

QVariantMap InvestigationController::trustFindings(const QStringList& findings, const QString& noteInput) {
    QVariantMap result{{"trusted", 0}, {"skipped", QVariantList{}}};
    const auto note = noteInput.trimmed();
    if (!ready_ || busy_) { result["message"] = "Wait for the current operation to finish"; return result; }
    if (note.size() > kMaxTrustNote) { result["message"] = "Note is longer than 500 characters"; return result; }
    Db db(database_); QString error; QVariantList skipped; QStringList added;
    if (!db.connection.transaction()) { result["message"] = db.connection.lastError().text(); return result; }
    const auto created = now();
    for (const auto& id : findings) {
        QSqlQuery q(db.connection);
        q.prepare("SELECT o.sha256, o.observed_path, f.verdict, f.indicator_tier, f.rule_id FROM findings f "
                  "JOIN file_observations o ON f.file_observation_id=o.id WHERE f.id=?");
        q.addBindValue(id);
        if (!q.exec()) { error = q.lastError().text(); break; }
        if (!q.next()) { skipped.append(QVariantMap{{"id", id}, {"reason", "Not a saved local-file finding"}}); continue; }
        const auto sha = q.value(0).toString(), path = q.value(1).toString();
        if (!sha256Pattern().match(sha).hasMatch()) { skipped.append(QVariantMap{{"id", id}, {"reason", "No complete SHA-256"}}); continue; }
        if (isPublishedMatch(q.value(2).toString(), q.value(3).toString(), q.value(4).toString())) {
            skipped.append(QVariantMap{{"id", id}, {"path", path}, {"reason", "Matches a published indicator; it cannot be marked safe"}});
            continue;
        }
        q.finish();
        q.prepare("SELECT 1 FROM trusted_content WHERE sha256=? AND revoked_utc IS NULL"); q.addBindValue(sha);
        if (!q.exec()) { error = q.lastError().text(); break; }
        if (q.next()) continue;
        q.finish();
        if (!sql(db.connection, "INSERT INTO trusted_content(id,sha256,created_utc,note,example_path) VALUES(?,?,?,?,?)",
                 {uid(), sha, created, note, path}, &error)) break;
        added.append(sha);
    }
    if (!error.isEmpty()) { db.connection.rollback(); result["message"] = "Could not mark as safe: " + error; return result; }
    if (!db.connection.commit()) { result["message"] = db.connection.lastError().text(); return result; }
    for (const auto& sha : added) emit trustStateChanged(sha, true, created, note);
    reloadTrust(); annotateTrust(&report_); emit reportChanged();
    result["trusted"] = static_cast<int>(added.size()); result["skipped"] = skipped;
    result["message"] = skipped.isEmpty() ? QString("Marked %1 content hash(es) safe; evidence retained").arg(added.size())
        : QString("Marked %1 safe; %2 skipped").arg(added.size()).arg(skipped.size());
    status_ = result.value("message").toString(); emit changed();
    return result;
}

bool InvestigationController::revokeTrust(const QString& input) {
    const auto sha = input.trimmed().toLower();
    if (!ready_ || busy_ || !sha256Pattern().match(sha).hasMatch()) return false;
    Db db(database_); QString error;
    if (!sql(db.connection, "UPDATE trusted_content SET revoked_utc=? WHERE sha256=? AND revoked_utc IS NULL", {now(), sha}, &error)) {
        status_ = "Could not revoke trust: " + error; emit changed(); return false;
    }
    emit trustStateChanged(sha, false, {}, {});
    reloadTrust(); annotateTrust(&report_); emit reportChanged();
    status_ = "Trust revoked; matching findings return to review"; emit changed();
    return true;
}

void InvestigationController::exportTrust(const QUrl& destination) {
    const auto path = destination.toLocalFile();
    if (!destination.isLocalFile() || path.isEmpty() || !localPathProblem(QFileInfo(path).absolutePath()).isEmpty() ||
        (QFileInfo::exists(path) && !localPathProblem(path).isEmpty())) {
        status_ = "Export requires a local non-reparse destination"; emit changed(); return;
    }
    QVariantList entries;
    for (const auto& value : trusted_) {
        const auto row = value.toMap();
        entries.append(QVariantMap{{"sha256", row.value("sha256")}, {"createdUtc", row.value("createdUtc")}, {"note", row.value("note")}});
    }
    const QVariantMap document{{"format", "zeroday-trusted-content"}, {"version", 1}, {"entries", entries}};
    QSaveFile file(path);
    const auto bytes = QJsonDocument::fromVariant(document).toJson(QJsonDocument::Indented);
    status_ = !file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size() || !file.commit()
        ? "Trusted list export failed: " + file.errorString() : QString("Exported %1 trusted hash(es)").arg(entries.size());
    emit changed();
}

void InvestigationController::importTrust(const QUrl& source) {
    if (!ready_ || busy_) return;
    const auto path = source.toLocalFile();
    QFile input(path);
    if (!source.isLocalFile() || !localPathProblem(path).isEmpty() || !input.open(QIODevice::ReadOnly) || input.size() > kMaxTrustImportBytes) {
        status_ = "Select a local trusted-list JSON file under 4 MiB"; emit changed(); return;
    }
    const auto document = QJsonDocument::fromJson(input.readAll()).toVariant().toMap();
    const auto entries = document.value("entries").toList();
    if (document.value("format") != "zeroday-trusted-content" || document.value("version").toInt() != 1 || entries.size() > kMaxTrustImportEntries) {
        status_ = "Not a ZeroDay Scanner trusted list (version 1)"; emit changed(); return;
    }
    Db db(database_); QString error; int added = 0, invalid = 0;
    if (!db.connection.transaction()) { status_ = db.connection.lastError().text(); emit changed(); return; }
    const auto created = now();
    for (const auto& value : entries) {
        const auto row = value.toMap();
        const auto sha = row.value("sha256").toString().trimmed().toLower();
        const auto note = row.value("note").toString().trimmed();
        if (!sha256Pattern().match(sha).hasMatch() || note.size() > kMaxTrustNote) { ++invalid; continue; }
        QSqlQuery q(db.connection);
        q.prepare("SELECT 1 FROM trusted_content WHERE sha256=? AND revoked_utc IS NULL"); q.addBindValue(sha);
        if (!q.exec()) { error = q.lastError().text(); break; }
        if (q.next()) continue;
        q.finish();
        if (!sql(db.connection, "INSERT INTO trusted_content(id,sha256,created_utc,note) VALUES(?,?,?,?)", {uid(), sha, created, note}, &error)) break;
        ++added;
    }
    if (!error.isEmpty()) { db.connection.rollback(); status_ = "Trusted list import failed: " + error; emit changed(); return; }
    if (!db.connection.commit()) { status_ = db.connection.lastError().text(); emit changed(); return; }
    reloadTrust();
    for (const auto& value : trusted_) {
        const auto row = value.toMap();
        emit trustStateChanged(row.value("sha256").toString(), true, row.value("createdUtc").toString(), row.value("note").toString());
    }
    annotateTrust(&report_); emit reportChanged();
    status_ = QString("Imported %1 trusted hash(es); %2 invalid entries skipped").arg(added).arg(invalid); emit changed();
}
}
