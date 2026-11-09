#include "app/html_export.hpp"
#include "platform/collectors.hpp"
#include "platform/system_profile.hpp"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QHash>
#include <QSaveFile>
#include <QSettings>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QStorageInfo>
#include <QSysInfo>
#include <QUuid>
#include <array>
#include <ostream>
#include <streambuf>

namespace zeroday {
namespace {

constexpr int kMaxNetworkRows = 5000;
constexpr int kMaxActionRows = 2000;
constexpr int kWindows11FirstBuild = 22000;
constexpr std::size_t kWriteBufferBytes = 64 * 1024;

std::string utf8(const QString& text) { return text.toStdString(); }
std::string utf8(const QVariant& value) { return value.toString().toStdString(); }

struct ReadOnlyDb {
    QString name = QUuid::createUuid().toString(QUuid::WithoutBraces);
    QSqlDatabase connection;
    explicit ReadOnlyDb(const QString& path) {
        if (path.isEmpty()) return;
        connection = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), name);
        connection.setDatabaseName(path);
        connection.setConnectOptions(QStringLiteral("QSQLITE_OPEN_READONLY;QSQLITE_BUSY_TIMEOUT=5000"));
        connection.open();
    }
    ~ReadOnlyDb() {
        if (!connection.isValid()) return;
        connection.close();
        connection = {};
        QSqlDatabase::removeDatabase(name);
    }
    bool open() const { return connection.isValid() && connection.isOpen(); }
};

QString moduleLabel(const QString& module) {
    static const QHash<QString, QString> labels{
        {"filesystem", "File system"}, {"registry", "Registry"}, {"browser", "Browser history and settings"},
        {"host", "Hosts file, DNS and drivers"}, {"network", "Network connections (snapshot)"},
        {"patterns", "Pattern rules (YARA-X)"}};
    return labels.value(module, module.isEmpty() ? QStringLiteral("Scan") : module);
}

QString decisionFor(const QVariantMap& row, const QString& lastAction) {
    QStringList parts;
    if (!lastAction.isEmpty()) parts << lastAction;
    if (row.value("ignored").toBool()) parts << QStringLiteral("Ignored (evidence kept)");
    if (row.value("trustConflict").toBool())
        parts << QStringLiteral("Marked as safe, but a published indicator match overrides that");
    else if (row.value("trusted").toBool()) {
        const auto when = row.value("trustedUtc").toString();
        parts << (when.isEmpty() ? QStringLiteral("Marked as safe") : QStringLiteral("Marked as safe on %1").arg(when));
    }
    const auto note = row.value("trustNote").toString();
    if (!note.isEmpty()) parts << QStringLiteral("note: %1").arg(note);
    return parts.join(QStringLiteral("; "));
}

QString actionLabel(const QString& action) {
    if (action == "quarantine") return QStringLiteral("Quarantine");
    if (action == "restore") return QStringLiteral("Restore");
    if (action == "permanent_delete") return QStringLiteral("Permanent delete");
    if (action == "ignore") return QStringLiteral("Ignore");
    if (action == "unignore") return QStringLiteral("Return to review");
    return action;
}

QString completedActionDecision(const QString& action) {
    if (action == "quarantine") return QStringLiteral("Quarantined");
    if (action == "restore") return QStringLiteral("Restored from quarantine");
    if (action == "permanent_delete") return QStringLiteral("Permanently deleted");
    return {};
}

class DeviceBuffer final : public std::streambuf {
public:
    explicit DeviceBuffer(QIODevice& device) : device_(device) { setp(buffer_.data(), buffer_.data() + buffer_.size()); }
    bool failed() const { return failed_; }

protected:
    int_type overflow(int_type ch) override {
        if (!flush()) return traits_type::eof();
        if (!traits_type::eq_int_type(ch, traits_type::eof())) { *pptr() = traits_type::to_char_type(ch); pbump(1); }
        return traits_type::not_eof(ch);
    }
    int sync() override { return flush() ? 0 : -1; }

private:
    bool flush() {
        const auto pending = pptr() - pbase();
        if (pending > 0 && device_.write(pbase(), pending) != pending) failed_ = true;
        setp(buffer_.data(), buffer_.data() + buffer_.size());
        return !failed_;
    }
    QIODevice& device_;
    std::array<char, kWriteBufferBytes> buffer_{};
    bool failed_ = false;
};

QString registryText(const QString& key, const QString& value) {
    QSettings settings(key, QSettings::NativeFormat);
    return settings.value(value).toString().trimmed();
}

} // namespace

report::SystemInfo collectSystemInfo() {
    report::SystemInfo info;
    const auto profile = detectSystemProfile({});
    info.physical_cores = profile.physical_cores;
    info.logical_cores = profile.logical_cores;
    info.total_ram_bytes = profile.total_ram_bytes;
    info.architecture = utf8(QSysInfo::currentCpuArchitecture());
    info.computer = utf8(QSysInfo::machineHostName());
#ifdef Q_OS_WIN
    const QString current = QStringLiteral("HKEY_LOCAL_MACHINE\\SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion");
    auto product = registryText(current, QStringLiteral("ProductName"));
    const auto build = registryText(current, QStringLiteral("CurrentBuild"));
    // Windows 11 still reports "Windows 10" in ProductName; the build number decides.
    if (build.toInt() >= kWindows11FirstBuild) product.replace(QStringLiteral("Windows 10"), QStringLiteral("Windows 11"));
    info.os_name = utf8(product.isEmpty() ? QSysInfo::prettyProductName() : product);
    const auto display = registryText(current, QStringLiteral("DisplayVersion"));
    const auto patch = registryText(current, QStringLiteral("UBR"));
    QString version = QSysInfo::kernelVersion();
    if (!build.isEmpty()) version = QStringLiteral("build %1%2").arg(build, patch.isEmpty() ? QString() : "." + patch);
    if (!display.isEmpty()) version = display + QStringLiteral(" (") + version + QStringLiteral(")");
    info.os_version = utf8(version);
    info.cpu = utf8(registryText(QStringLiteral("HKEY_LOCAL_MACHINE\\HARDWARE\\DESCRIPTION\\System\\CentralProcessor\\0"),
                                 QStringLiteral("ProcessorNameString")));
    info.user = utf8(qEnvironmentVariable("USERNAME"));
#else
    info.os_name = utf8(QSysInfo::prettyProductName());
    info.os_version = utf8(QSysInfo::kernelVersion());
    info.user = utf8(qEnvironmentVariable("USER"));
#endif
    for (const auto& value : discoverDrives()) {
        const auto row = value.toMap();
        report::Drive drive;
        const auto root = row.value("root").toString();
        drive.root = utf8(QDir::toNativeSeparators(root));
        drive.label = utf8(row.value("name"));
        drive.kind = utf8(row.value("kind"));
        drive.ready = row.value("ready").toBool();
        drive.total_bytes = row.value("bytesTotal").toULongLong();
        drive.free_bytes = row.value("bytesAvailable").toULongLong();
        if (drive.ready) {
            drive.file_system = QStorageInfo(root).fileSystemType().toStdString();
            drive.disk = utf8(diskKindLabel(detectSystemProfile(root).target_disk));
        }
        info.drives.push_back(std::move(drive));
    }
    for (const auto& value : detectGraphicsAdapters()) {
        const auto row = value.toMap();
        if (!row.value("software").toBool()) info.graphics.push_back(utf8(row.value("name")));
    }
    return info;
}

std::vector<std::string> extraRedactions() {
    std::vector<std::string> names;
    const auto home = QDir::home().dirName();
    if (!home.isEmpty()) names.push_back(utf8(home));
    return names;
}

report::ReportData buildHtmlReportData(const QVariantMap& scan, const HtmlExportContext& context) {
    report::ReportData data;
    const auto module = scan.value("module").toString();
    const auto scanId = scan.value("id").toString();
    auto& header = data.header;
    header.app_version = utf8(context.appVersion);
    header.generated_utc = utf8(context.generatedUtc.isEmpty()
        ? QDateTime::currentDateTimeUtc().toString(Qt::ISODate) : context.generatedUtc);
    header.scan_id = utf8(scanId);
    header.scan_types = utf8(moduleLabel(module));
    header.state = utf8(scan.value("state"));
    header.started_utc = utf8(scan.value("started"));
    header.finished_utc = utf8(scan.value("finished"));
    const auto started = QDateTime::fromString(scan.value("started").toString(), Qt::ISODateWithMs);
    const auto finished = QDateTime::fromString(scan.value("finished").toString(), Qt::ISODateWithMs);
    if (started.isValid() && finished.isValid() && finished >= started) header.duration_seconds = started.secsTo(finished);
    header.administrator = context.administrator;
    auto feed = context.indicatorInfo;
    const auto feedDate = scan.value("indicatorDate").toString();
    if (!feedDate.isEmpty()) feed += QStringLiteral(" (feed dated %1 when this scan ran)").arg(feedDate);
    header.indicator_feed = utf8(feed);
    header.rule_versions = module == "patterns"
        ? "Candiru YARA rules 1.21.0/1c7e9b6 matched with YARA-X 1.21.0"
        : utf8(QStringLiteral("Built-in rules shipped with ZeroDay Scanner %1").arg(context.appVersion));

    if (context.collectSystem) data.system = collectSystemInfo();

    // Facts that live only in the database: sizes, first/last seen and the action journal.
    struct Extra { QString ruleVersion; QVariant size; QString first, last, decision, ruleId; };
    QHash<QString, Extra> extras;
    ReadOnlyDb db(context.database);
    if (db.open() && !scanId.isEmpty()) {
        QSqlQuery query(db.connection);
        query.prepare(QStringLiteral(
            "SELECT f.id, f.rule_version, c.size_bytes, c.first_seen_utc, c.last_seen_utc, f.rule_id FROM findings f "
            "LEFT JOIN file_observations o ON o.id=f.file_observation_id LEFT JOIN file_contents c ON c.sha256=o.sha256 "
            "WHERE f.scan_id=?"));
        query.addBindValue(scanId);
        if (query.exec())
            while (query.next())
                extras.insert(query.value(0).toString(), {query.value(1).toString(), query.value(2),
                                                          query.value(3).toString(), query.value(4).toString(), {},
                                                          query.value(5).toString()});
        query.prepare(QStringLiteral(
            "SELECT a.updated_utc, a.action, COALESCE(q.original_path, o.observed_path, f.indicator, ''), a.state, a.detail, a.finding_id "
            "FROM action_journal a JOIN findings f ON f.id=a.finding_id "
            "LEFT JOIN file_observations o ON o.id=f.file_observation_id LEFT JOIN quarantine_entries q ON q.action_id=a.id "
            "WHERE f.scan_id=? ORDER BY a.requested_utc LIMIT ?"));
        query.addBindValue(scanId);
        query.addBindValue(kMaxActionRows);
        if (query.exec()) {
            while (query.next()) {
                const auto action = query.value(1).toString(), state = query.value(3).toString();
                data.actions.push_back({utf8(query.value(0)), utf8(actionLabel(action)),
                                        utf8(QDir::toNativeSeparators(query.value(2).toString())), utf8(query.value(3)),
                                        utf8(query.value(4))});
                if (state == "completed") {
                    const auto decision = completedActionDecision(action);
                    if (!decision.isEmpty()) extras[query.value(5).toString()].decision = decision;
                }
            }
        }
    }

    for (const auto& value : scan.value("findings").toList()) {
        const auto row = value.toMap();
        const auto extra = extras.value(row.value("id").toString());
        report::Finding finding;
        const auto kind = row.value("artifactKind").toString();
        auto location = row.value("filePath", row.value("location", row.value("path"))).toString();
        if (kind == "local_file") location = QDir::toNativeSeparators(location);
        finding.location = utf8(location);
        finding.artifact_kind = utf8(kind);
        finding.sha256 = utf8(row.value("sha256", row.value("fileSha256")));
        if (finding.sha256.empty()) finding.sha256 = utf8(row.value("fileSha256"));
        const auto size = row.contains("fileSize") ? row.value("fileSize") : extra.size;
        if (size.isValid() && !size.isNull()) finding.size_bytes = size.toULongLong();
        finding.evidence = utf8(row.value("evidence"));
        finding.verdict = utf8(row.value("verdict"));
        finding.rule_id = utf8(row.value("rule", row.value("ruleId", extra.ruleId)));
        finding.rule_version = utf8(row.value("ruleVersion", extra.ruleVersion));
        finding.indicator = utf8(row.value("indicator"));
        finding.tier = utf8(row.value("tier"));
        finding.source = utf8(row.value("source"));
        finding.explanation = utf8(row.value("explanation"));
        finding.first_seen_utc = utf8(extra.first);
        finding.last_seen_utc = utf8(extra.last);
        finding.decision = utf8(decisionFor(row, extra.decision));
        finding.severity = report::classify_severity(finding.verdict, finding.evidence, finding.tier,
                                                     row.value("trusted").toBool(), row.value("trustConflict").toBool());
        data.findings.push_back(std::move(finding));
    }
    if (scan.contains("totalFindings")) data.total_findings = scan.value("totalFindings").toULongLong();

    for (const auto& value : scan.value("coverage").toList()) {
        const auto row = value.toMap();
        data.coverage.push_back({utf8(row.value("check")), utf8(row.value("state")), utf8(row.value("reason"))});
    }

    const auto extensions = scan.value("extensions").toList();
    if (!extensions.isEmpty()) {
        report::Counts counts;
        counts.discovered = counts.completed = counts.hashed = counts.skipped = counts.failed = counts.bytes_read = 0;
        report::Table table{"File types", "Totals per extension for this scan. Unreadable and skipped files are not clean.",
                            {"Extension", "Discovered", "Completed", "Hashed", "Skipped", "Failed", "Bytes read"}, {},
                            {false, true, true, true, true, true, true}, true};
        for (const auto& item : extensions) {
            const auto row = item.toMap();
            *counts.discovered += row.value("discovered").toULongLong();
            *counts.completed += row.value("completed").toULongLong();
            *counts.hashed += row.value("hashed").toULongLong();
            *counts.skipped += row.value("skipped").toULongLong();
            *counts.failed += row.value("failed").toULongLong();
            *counts.bytes_read += row.value("bytesRead").toULongLong();
            table.rows.push_back({utf8(row.value("extension")), utf8(row.value("discovered")), utf8(row.value("completed")),
                                  utf8(row.value("hashed")), utf8(row.value("skipped")), utf8(row.value("failed")),
                                  report::format_bytes(row.value("bytesRead").toULongLong())});
        }
        data.counts = counts;
        data.details.push_back(std::move(table));
    } else if (scan.contains("checked")) {
        data.counts.checked = scan.value("checked").toULongLong();
    }

    if (module == "network") {
        const auto rows = scan.value("observations").toList();
        report::Table table{"Network observations",
                            "Passive snapshot of the local connection table. An open port or foreign address alone is not "
                            "a finding; no URLs, request bodies or traffic were captured.",
                            {"Protocol", "Kind", "PID", "Process", "Local", "Remote", "State"}, {},
                            {false, false, true}, false};
        for (const auto& item : rows) {
            if (static_cast<int>(table.rows.size()) >= kMaxNetworkRows) break;
            const auto row = item.toMap();
            table.rows.push_back({utf8(row.value("protocol")), utf8(row.value("kind")), utf8(row.value("pid")),
                                  utf8(QDir::toNativeSeparators(row.value("process").toString())), utf8(row.value("local")),
                                  utf8(row.value("remote")), utf8(row.value("state"))});
        }
        if (rows.size() > kMaxNetworkRows)
            table.note += " Only the first " + std::to_string(kMaxNetworkRows) + " of " + std::to_string(rows.size()) + " rows are listed.";
        data.details.push_back(std::move(table));
    }

    data.note = utf8(scan.value("inventoryNote"));
    QFile logo(QStringLiteral(":/brand/zeroday-mark.svg"));
    if (logo.open(QIODevice::ReadOnly)) data.logo_data_uri = "data:image/svg+xml;base64," + logo.readAll().toBase64().toStdString();
    return data;
}

QString writeHtmlReport(const QString& path, const report::ReportData& data, const report::Options& options) {
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly)) return file.errorString();
    DeviceBuffer buffer(file);
    std::ostream out(&buffer);
    report::write_html(out, data, options);
    out.flush();
    if (buffer.failed() || !out) { file.cancelWriting(); return file.errorString().isEmpty() ? QStringLiteral("write failed") : file.errorString(); }
    if (!file.commit()) return file.errorString();
    return {};
}

} // namespace zeroday
