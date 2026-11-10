#include "app/package_findings.hpp"
#include "core/domain.hpp"

#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QJsonDocument>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QUuid>
#include <QVariantMap>

namespace zeroday {
namespace {

QString nowUtc() { return QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs); }
QString newId() { return QUuid::createUuid().toString(QUuid::WithoutBraces); }
QString sha256Text(const QString& text) { return QString::fromLatin1(QCryptographicHash::hash(text.toUtf8(), QCryptographicHash::Sha256).toHex()); }
QString fromStd(std::string_view text) { return QString::fromUtf8(text.data(), static_cast<qsizetype>(text.size())); }

bool run(QSqlQuery& query, const QString& sql, const QVariantList& values, QString* error) {
    if (!query.prepare(sql)) { *error = query.lastError().text(); return false; }
    for (int i = 0; i < values.size(); ++i) query.bindValue(i, values.at(i));
    if (!query.exec()) { *error = query.lastError().text(); return false; }
    return true;
}

int rank(const QString& strength) { return strength == QStringLiteral("strong") ? 2 : strength == QStringLiteral("medium") ? 1 : 0; }

QString ecosystemLabel(pkg::Ecosystem ecosystem) { return fromStd(pkg::ecosystem_name(ecosystem)); }

// The rule of a file's strongest signal.
QString fileRule(const PackageInfo& package, const PackageFileHit& hit) {
    if (package.iocMatch) return fromStd(pkg::rule::ioc);
    QString best;
    int bestRank = -1;
    for (const int index : hit.signalIndexes) {
        const auto& signal = package.signalList.at(index);
        if (rank(signal.strength) > bestRank) { best = signal.rule; bestRank = rank(signal.strength); }
    }
    return best.isEmpty() ? package.rule : best;
}

QString explanationFor(const PackageInfo& package, const PackageFileHit& hit, const QString& rule, const PackageScanResult& result) {
    QString text = QStringLiteral("%1 package %2%3, file %4. ")
                       .arg(ecosystemLabel(package.ecosystem), package.name, package.version.isEmpty() ? QString() : QStringLiteral(" ") + package.version, hit.relative);
    if (package.iocMatch) {
        text += QStringLiteral("The exact name and version match the offline package list (reference %1%2). ").arg(package.iocReference, package.iocNote.isEmpty() ? QString() : QStringLiteral(": ") + package.iocNote);
        if (result.iocSynthetic) text += QStringLiteral("That list is marked synthetic test data. ");
        text += QStringLiteral("The match identifies a package, not whether it ran on this PC. ");
    } else {
        text += fromStd(pkg::rule_description(rule.toStdString())) + QLatin1Char(' ');
    }
    for (const int index : hit.signalIndexes) {
        const auto& signal = package.signalList.at(index);
        text += QStringLiteral("[%1] %2 at byte %3: %4").arg(signal.strength, signal.rule).arg(signal.offset).arg(signal.detail);
        if (!signal.excerpt.isEmpty()) text += QStringLiteral(" (excerpt: %1)").arg(signal.excerpt);
        text += QLatin1Char(' ');
    }
    text += package.summary;
    text += QStringLiteral(" Static evidence only: nothing was run. Remove the package with your package manager and rotate any credentials it could read if you did not expect this.");
    return text.simplified();
}

} // namespace

PackageFindingsOutcome persistPackageFindings(const QString& databasePath, PackageScanResult& result) {
    PackageFindingsOutcome outcome;
    bool any = false;
    for (const auto& package : result.packages) any = any || (package.severity >= pkg::Severity::medium && !package.files.isEmpty());
    if (!any || databasePath.isEmpty()) return outcome;

    const auto connection = QStringLiteral("package-findings-%1").arg(newId());
    {
        auto db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), connection);
        db.setDatabaseName(databasePath);
        db.setConnectOptions(QStringLiteral("QSQLITE_BUSY_TIMEOUT=5000"));
        QString error;
        const auto fail = [&](const QString& message) { outcome.rows.clear(); outcome.findings = 0; outcome.error = message; db.rollback(); };
        if (!db.open()) { outcome.error = db.lastError().text(); }
        else {
            QSqlQuery query(db);
            query.exec(QStringLiteral("PRAGMA foreign_keys=ON"));
            outcome.scanId = newId();
            const auto started = nowUtc();
            const auto state = result.cancelled ? QStringLiteral("cancelled") : result.partialPackages || result.unreadableFolders || result.totalLimitHit ? QStringLiteral("partial") : QStringLiteral("completed");
            if (!db.transaction()) { fail(db.lastError().text()); }
            else if (!run(query, QStringLiteral("INSERT INTO scans(id,started_utc,finished_utc,platform,mode,state,configuration_json) VALUES(?,?,?,?,?,?,?)"),
                          {outcome.scanId, started, nowUtc(), QStringLiteral("windows"), QStringLiteral("custom"), state,
                           QString::fromUtf8(QJsonDocument::fromVariant(QVariantMap{{"collector", "package_scanner_v1"}, {"ruleSet", fromStd(pkg::kRuleSetVersion)},
                                                                                    {"iocAsOf", result.iocAsOf}, {"iocSynthetic", result.iocSynthetic}}).toJson(QJsonDocument::Compact))}, &error)) {
                fail(error);
            } else {
                bool ok = true;
                for (auto& package : result.packages) {
                    if (!ok) break;
                    if (package.severity < pkg::Severity::medium) continue;
                    for (auto& hit : package.files) {
                        const auto rule = fileRule(package, hit);
                        const bool ioc = package.iocMatch;
                        const auto observed = nowUtc();
                        const auto observation = newId();
                        const auto extension = QFileInfo(hit.path).suffix().toLower();
                        if (!run(query, QStringLiteral("INSERT OR IGNORE INTO file_contents(sha256,size_bytes,first_seen_utc,last_seen_utc) VALUES(?,?,?,?)"),
                                 {hit.sha256, QVariant::fromValue<qlonglong>(static_cast<qlonglong>(hit.size)), observed, observed}, &error) ||
                            !run(query, QStringLiteral("UPDATE file_contents SET last_seen_utc=? WHERE sha256=?"), {observed, hit.sha256}, &error) ||
                            !run(query, QStringLiteral("INSERT INTO file_observations(id,scan_id,platform_identity,observed_path,extension,sha256,hash_state,outcome,observed_utc,reason) VALUES(?,?,?,?,?,?,?,?,?,?)"),
                                 {observation, outcome.scanId, QDir::cleanPath(hit.path).toCaseFolded(), hit.path, extension.isEmpty() ? QStringLiteral("none") : extension,
                                  hit.sha256, QStringLiteral("complete"), QStringLiteral("completed"), observed, QVariant()}, &error)) { ok = false; break; }
                        // The user's trust applies to exact content and never hides an IOC match.
                        QString trustedUtc, trustNote;
                        if (!run(query, QStringLiteral("SELECT created_utc, note FROM trusted_content WHERE sha256=? AND revoked_utc IS NULL"), {hit.sha256}, &error)) { ok = false; break; }
                        if (query.next()) { trustedUtc = query.value(0).toString(); trustNote = query.value(1).toString(); }
                        query.finish();
                        const bool conflict = ioc && !trustedUtc.isEmpty();
                        auto explanation = explanationFor(package, hit, rule, result);
                        if (conflict) explanation += QStringLiteral(" You marked this content safe on %1, but the package now matches the offline list.").arg(trustedUtc);
                        const auto id = newId();
                        const auto verdict = ioc ? QStringLiteral("known_malicious") : QStringLiteral("needs_review");
                        const auto evidence = ioc ? QStringLiteral("on-disk") : QStringLiteral("file-pattern");
                        const auto tier = ioc ? QStringLiteral("package-ioc") : QStringLiteral("package-heuristic");
                        const auto source = ioc ? (result.iocSource.isEmpty() ? QStringLiteral("offline-package-list") : result.iocSource) : QStringLiteral("zeroday-scanner-package-rules");
                        const auto version = ioc ? (result.iocAsOf.isEmpty() ? fromStd(pkg::kRuleSetVersion) : result.iocAsOf) : fromStd(pkg::kRuleSetVersion);
                        const auto indicator = package.version.isEmpty() ? package.name : package.name + QLatin1Char('@') + package.version;
                        if (!run(query, QStringLiteral("INSERT INTO findings(id,scan_id,file_observation_id,artifact_kind,evidence_digest,evidence_grade,verdict,indicator,indicator_tier,source,rule_id,rule_version,observed_utc,explanation) VALUES(?,?,?,?,?,?,?,?,?,?,?,?,?,?)"),
                                 {id, outcome.scanId, observation, QStringLiteral("local_file"), sha256Text(hit.sha256 + QLatin1Char('|') + rule + QLatin1Char('|') + hit.path),
                                  evidence, verdict, indicator, tier, source, rule, version, observed, explanation}, &error)) { ok = false; break; }
                        hit.findingId = id;
                        package.findingIds << id;
                        outcome.rows.append(QVariantMap{
                            {QStringLiteral("id"), id}, {QStringLiteral("path"), hit.path}, {QStringLiteral("rule"), rule}, {QStringLiteral("evidence"), evidence},
                            {QStringLiteral("verdict"), verdict}, {QStringLiteral("explanation"), explanation}, {QStringLiteral("sha256"), hit.sha256},
                            {QStringLiteral("tier"), tier}, {QStringLiteral("artifactKind"), QStringLiteral("local_file")}, {QStringLiteral("ignored"), false},
                            {QStringLiteral("trusted"), !trustedUtc.isEmpty() && !ioc}, {QStringLiteral("trustedUtc"), trustedUtc},
                            {QStringLiteral("trustNote"), trustNote}, {QStringLiteral("trustConflict"), conflict}});
                        ++outcome.findings;
                    }
                }
                if (!ok) fail(error);
                else {
                    // Gaps are recorded, not hidden: a scan that skipped or capped files is not a clean scan.
                    const auto gap = QStringLiteral("%1 file(s) over the size limit, %2 unreadable or changed, %3 cloud-only, %4 beyond the per-package or total limits, %5 folders not searched")
                                         .arg(result.skippedOversized).arg(result.skippedUnreadable).arg(result.skippedCloud).arg(result.skippedLimit).arg(result.unreadableFolders);
                    if (!run(query, QStringLiteral("INSERT OR REPLACE INTO coverage(scan_id,check_id,state,reason) VALUES(?,?,?,?)"),
                             {outcome.scanId, QStringLiteral("package-scanner"), state == QStringLiteral("completed") ? QStringLiteral("completed") : state == QStringLiteral("cancelled") ? QStringLiteral("cancelled") : QStringLiteral("partial"), gap}, &error)) fail(error);
                    else if (!db.commit()) fail(db.lastError().text());
                }
            }
            query.finish();
        }
        db.close();
    }
    QSqlDatabase::removeDatabase(connection);
    return outcome;
}

} // namespace zeroday
