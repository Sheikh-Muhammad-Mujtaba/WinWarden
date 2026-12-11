// Artifact categories and evidence grades follow Zero Breach v0.1.8.
#include "platform/collectors.hpp"
#include "platform/local_paths.hpp"
#include <QDateTime>
#include <QCryptographicHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QSet>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QUrl>
#include <QUuid>
#include <filesystem>

namespace zeroday {
namespace {
// Upstream's _MAX_SNAPSHOT_BYTES: a larger locked database is not copied.
constexpr qint64 kMaxSnapshotBytes = 1024LL * 1024 * 1024;
QVariantList profiles() {
    QVariantList rows;
    auto add = [&](const QString& base, const QString& name, bool firefox, const QString& cacheBase = QString{}) {
        if (!QFileInfo::exists(base)) return;
        const auto problem = localPathProblem(base);
        if (!problem.isEmpty()) { rows.append(QVariantMap{{"path", base}, {"name", name}, {"problem", problem}}); return; }
        std::error_code error;
        std::filesystem::directory_iterator entry(std::filesystem::path(base.toStdWString()), error), end;
        int count = 0;
        while (entry != end && !error && count++ < 4096) {
            const QFileInfo dir(QString::fromStdWString(entry->path().wstring()));
            entry.increment(error);
            if (!dir.isDir()) continue;
            const auto leaf = dir.fileName();
            if (firefox || leaf == "Default" || leaf.startsWith("Profile ") || leaf == "Guest Profile")
                rows.append(QVariantMap{{"path", dir.absoluteFilePath()}, {"name", name + " / " + leaf}, {"firefox", firefox},
                    {"cachePath", cacheBase.isEmpty() ? dir.absoluteFilePath() : QDir(cacheBase).filePath(leaf)}});
        }
        if (error || count >= 4096) rows.append(QVariantMap{{"path", base}, {"name", name}, {"problem", "Profile discovery read/entry limit; discovery incomplete"}});
    };
#ifdef Q_OS_WIN
    const auto local = qEnvironmentVariable("LOCALAPPDATA");
    const auto roaming = qEnvironmentVariable("APPDATA");
    if (!local.isEmpty()) {
        add(local + "/Google/Chrome/User Data", "Chrome", false);
        add(local + "/Microsoft/Edge/User Data", "Edge", false);
        add(local + "/BraveSoftware/Brave-Browser/User Data", "Brave", false);
        add(local + "/Chromium/User Data", "Chromium", false);
        add(local + "/Vivaldi/User Data", "Vivaldi", false);
    }
    if (!roaming.isEmpty()) add(roaming + "/Mozilla/Firefox/Profiles", "Firefox", true, local.isEmpty() ? QString{} : local + "/Mozilla/Firefox/Profiles");
#elif defined(Q_OS_LINUX)
    const auto home = QDir::homePath();
    add(home + "/.config/google-chrome", "Chrome", false);
    add(home + "/.config/chromium", "Chromium", false);
    add(home + "/.config/BraveSoftware/Brave-Browser", "Brave", false);
    add(home + "/.config/microsoft-edge", "Edge", false);
    add(home + "/.config/vivaldi", "Vivaldi", false);
    add(home + "/.mozilla/firefox", "Firefox", true, home + "/.cache/mozilla/firefox");
#endif
    return rows;
}
}
QVariantMap collectBrowsers(const IndicatorStore& indicators, std::atomic_bool& cancel,
                           const Progress& progress, const QVariantList& fixtureProfiles) {
    QVariantList findings, coverage; QSet<QString> seen;
    quint64 checked = 0;
    quint64 storageBytes = 0, storageEntries = 0, storageDirectories = 0;
    QElapsedTimer session; session.start();
    auto cover = [&](const QString& check, const QString& state, const QString& reason) {
        coverage.append(QVariantMap{{"check", check}, {"state", state}, {"reason", reason}});
    };
    auto hit = [&](const QString& text, const QString& location, const QString& grade, const QString& explanation,
                   const QString& observed = QString{}, bool url = false) {
        const auto host = QUrl(text).host();
        for (const auto& match : indicators.matchText(text)) {
            QString evidence = grade;
            if (url && evidence == "contacted") {
                bool hostMatch = false;
                for (const auto& hostIndicator : indicators.matchText(host)) if (hostIndicator.value == match.value) hostMatch = true;
                if (!hostMatch) evidence = "referenced";
            }
            const auto key = location + "|" + match.value + "|" + evidence;
            if (seen.contains(key) || findings.size() >= 10000) continue;
            seen.insert(key);
            findings.append(QVariantMap{{"location", location}, {"indicator", match.value}, {"tier", match.tier},
                {"confidence", match.confidence}, {"source", match.source}, {"evidence", evidence},
                {"verdict", "needs_review"}, {"artifactTime", observed}, {"explanation", explanation}});
        }
    };
    const auto selected = fixtureProfiles.isEmpty() ? profiles() : fixtureProfiles;
    if (selected.isEmpty()) cover("browser-discovery", "skipped", "No default browser profiles found. Portable/custom/sandboxed profiles are outside this discovery scope.");
    for (const auto& item : selected) {
        if (cancel) break;
        if (session.elapsed() > 300000) { cover("browser-time-limit", "partial", "Five-minute session limit reached; remaining profiles not checked"); break; }
        const auto profile = item.toMap();
        const auto root = profile.value("path").toString(), label = profile.value("name").toString();
        const bool firefox = profile.value("firefox").toBool();
        auto problem = profile.value("problem").toString();
        if (problem.isEmpty()) problem = localPathProblem(root);
        if (!problem.isEmpty()) { cover(label, "skipped", problem); continue; }
        struct Table { QString file, query, type; bool url = false; };
        const QList<Table> tables = firefox ? QList<Table>{
            {"places.sqlite", "SELECT url,visit_count,last_visit_date FROM moz_places", "history", true},
            {"cookies.sqlite", "SELECT host,lastAccessed,creationTime FROM moz_cookies", "cookie metadata"},
            {"favicons.sqlite", "SELECT icon_url FROM moz_icons", "favicon", true}
        } : QList<Table>{
            {"History", "SELECT url,visit_count,last_visit_time FROM urls", "history", true},
            {"Network/Cookies", "SELECT host_key,last_access_utc,creation_utc FROM cookies", "cookie metadata"},
            {"Cookies", "SELECT host_key,last_access_utc,creation_utc FROM cookies", "cookie metadata"},
            {"Favicons", "SELECT f.url,EXISTS(SELECT 1 FROM favicon_bitmaps b WHERE b.icon_id=f.id AND length(b.image_data)>0) FROM favicons f", "favicon", true}
        };
        for (const auto& spec : tables) {
            if (cancel) break;
            const auto file = QDir(root).filePath(spec.file), check = label + "/" + spec.file;
            if (!QFileInfo::exists(file)) { cover(check, "skipped", "Artifact absent"); continue; }
            problem = localPathProblem(file);
            if (!problem.isEmpty()) { cover(check, "skipped", problem); continue; }
            progress("Reading " + check);
            QString error; int count = 0;
            QString snapshotNote;  // set when the live file was locked and a temporary copy was read
            QStringList snapshotMissing;
            // Reads `path` (the live file, or a private snapshot of it). Returns the error text.
            const auto readDatabase = [&](const QString& path, bool readOnly) -> QString {
                count = 0;
                QString readError;
                const auto connection = "browser-" + QUuid::createUuid().toString();
                {
                    auto db = QSqlDatabase::addDatabase("QSQLITE", connection);
                    db.setDatabaseName(path);
                    db.setConnectOptions(readOnly ? QStringLiteral("QSQLITE_OPEN_READONLY;QSQLITE_BUSY_TIMEOUT=500")
                                                  : QStringLiteral("QSQLITE_BUSY_TIMEOUT=500"));
                    if (!db.open()) readError = db.lastError().text();
                    else {
                    QSqlQuery query(db);
                    if (!query.exec(spec.query)) readError = query.lastError().text();
                    else while (!cancel && count < 500000 && session.elapsed() <= 300000 && query.next()) {
                        ++count; ++checked;
                        QString grade = "referenced", time;
                        if (spec.type == "cookie metadata" || (spec.type == "history" && query.value(1).toLongLong() > 0)
                            || (!firefox && spec.type == "favicon" && query.value(1).toBool())) grade = "contacted";
                        if (spec.type != "favicon") {
                            const auto raw = query.value(spec.type == "history" ? 2 : 1).toLongLong();
                            if (raw > 0) time = QDateTime::fromMSecsSinceEpoch(raw / 1000 - (firefox ? 0LL : 11644473600000LL), QTimeZone::UTC).toString(Qt::ISODateWithMs);
                        }
                        hit(query.value(0).toString(), file, grade, label + ": " + spec.type +
                            ". Metadata is an artifact observation; it does not establish infection. URL path/query-only matches are references.", time, spec.url);
                        if (count % 4096 == 0) progress(QString("Browser metadata: %1 records checked").arg(checked));
                    }
                    if (query.lastError().isValid()) readError = query.lastError().text();
                    }
                    db.close();
                }
                QSqlDatabase::removeDatabase(connection);
                return readError;
            };
            error = readDatabase(file, true);
            // A running browser locks its databases. Like upstream's copy_locked(), read a private
            // snapshot (the file and its -wal/-shm/-journal), then delete it and verify that it is
            // gone: the copy holds cookie data even though only metadata is queried.
            if (!error.isEmpty() && !cancel) {
                const auto lowered = error.toLower();
                if (lowered.contains("locked") || lowered.contains("busy") || lowered.contains("unable to open")) {
                    qint64 total = 0;
                    for (const auto* suffix : {"", "-wal", "-shm", "-journal"}) total += QFileInfo(file + suffix).size();
                    if (total > kMaxSnapshotBytes) {
                        error += QStringLiteral("; the snapshot was not made because the database is over 1 GiB");
                    } else {
                        const auto folder = QDir(QDir::tempPath()).filePath("winwarden-snapshot-" + QUuid::createUuid().toString(QUuid::WithoutBraces));
                        const auto copy = QDir(folder).filePath(QFileInfo(file).fileName());
                        bool copied = QDir().mkpath(folder) && QFile::copy(file, copy);
                        if (copied) {
                            for (const auto* suffix : {"-wal", "-shm", "-journal"}) {
                                if (!QFileInfo::exists(file + suffix)) continue;
                                if (!QFile::copy(file + suffix, copy + suffix)) snapshotMissing << QString::fromLatin1(suffix);
                            }
                            const auto snapshotError = readDatabase(copy, false);
                            if (snapshotError.isEmpty()) {
                                error.clear();
                                snapshotNote = QStringLiteral("The browser was open, so a temporary copy was read");
                            } else {
                                error += QStringLiteral("; the temporary copy could not be read either: ") + snapshotError;
                            }
                        } else {
                            error += QStringLiteral("; the browser holds the file exclusively, so no copy could be made");
                        }
                        QDir(folder).removeRecursively();
                        if (QFileInfo::exists(folder)) QDir(folder).removeRecursively();
                        if (QFileInfo::exists(folder))
                            snapshotNote += QStringLiteral(". A temporary copy with browser data could not be deleted: %1").arg(QDir::toNativeSeparators(folder));
                        else if (copied) snapshotNote += snapshotNote.isEmpty() ? QString() : QStringLiteral(" and deleted");
                    }
                }
            }
            const bool limited = count == 500000 || session.elapsed() > 300000;
            const bool incomplete = !snapshotMissing.isEmpty();
            QString detail = !error.isEmpty() ? "Read-only artifact unavailable/locked/schema unsupported: " + error
                : limited ? QStringLiteral("500,000-row or five-minute session limit reached")
                : QString("%1 metadata rows checked; cookie values and credentials were not read").arg(count);
            if (!snapshotNote.isEmpty()) detail += ". " + snapshotNote + ".";
            if (incomplete) detail += QStringLiteral(" Could not copy %1, so the newest rows may be missing.").arg(snapshotMissing.join(", "));
            cover(check, cancel ? "cancelled" : !error.isEmpty() ? "failed" : limited || incomplete ? "partial" : "completed", detail);
        }
        // Raw storage references never become proof of a completed network request.
        const QStringList caches = firefox ? QStringList{"cache2", "storage", "sessionstore-backups"} :
            QStringList{"Cache", "Code Cache", "Local Storage", "Session Storage", "Service Worker", "Bookmarks"};
        for (const auto& relative : caches) {
            if (cancel) break;
            const auto cacheRoot = firefox && relative == "cache2" ? profile.value("cachePath", root).toString() : root;
            const auto path = QDir(cacheRoot).filePath(relative), check = label + "/" + relative;
            if (!QFileInfo::exists(path)) { cover(check, "skipped", "Artifact absent"); continue; }
            QStringList pending{path}; int files = 0; bool partial = false;
            while (!pending.isEmpty() && !cancel && files < 50000) {
                if (storageBytes >= 256 * 1024 * 1024 || storageEntries >= 100000 || storageDirectories >= 20000 || session.elapsed() > 300000) { partial = true; break; }
                const auto candidate = pending.takeLast();
                if (!localPathProblem(candidate).isEmpty()) { partial = true; continue; }
                const QFileInfo info(candidate);
                if (info.isDir()) {
                    if (!info.isReadable()) { partial = true; continue; }
                    ++storageDirectories;
                    std::error_code error;
                    std::filesystem::directory_iterator entry(std::filesystem::path(candidate.toStdWString()), error), end;
                    if (error) { partial = true; continue; }
                    while (entry != end && !cancel) {
                        if (pending.size() >= 50000 || storageEntries >= 100000) { partial = true; break; }
                        ++storageEntries;
                        pending.append(QDir::fromNativeSeparators(QString::fromStdWString(entry->path().wstring())));
                        entry.increment(error);
                        if (error) { partial = true; break; }
                    }
                    continue;
                }
                if (!info.isFile()) { partial = true; continue; }
                ++files; ++checked;
                QFile file(candidate);
                if (!file.open(QIODevice::ReadOnly)) { partial = true; continue; }
                const auto bytes = file.read(static_cast<qint64>(qMin<quint64>(16 * 1024 * 1024, 256 * 1024 * 1024 - storageBytes)));
                storageBytes += bytes.size();
                if (file.error() != QFileDevice::NoError || !file.atEnd()) partial = true;
                hit(QString::fromUtf8(bytes), candidate, "referenced", label + ": bounded raw storage/cache reference; no contact inferred.");
                QString utf16; utf16.reserve(bytes.size() / 2);
                for (qsizetype i = 0; i + 1 < bytes.size(); i += 2)
                    utf16.append(QChar(static_cast<ushort>(static_cast<unsigned char>(bytes[i]) | (static_cast<unsigned char>(bytes[i + 1]) << 8))));
                hit(utf16, candidate, "referenced", label + ": UTF-16 storage reference; no contact inferred.");
                if (files % 128 == 0) progress(QString("Browser storage: %1 artifacts checked").arg(checked));
            }
            cover(check, cancel ? "cancelled" : partial || files == 50000 ? "partial" : "completed",
                QString("%1 files read; 16 MiB/file, 256 MiB session storage, 100,000 entries, 20,000 directories, five-minute session. Unreadable/reparse/over-limit artifacts are gaps.").arg(files));
        }
        if (!firefox) for (const auto& relative : {"Network/Network Persistent State", "Network Persistent State"}) {
            const auto path = QDir(root).filePath(relative), check = label + "/" + relative;
            if (!QFileInfo::exists(path)) { cover(check, "skipped", "Connection state artifact absent"); continue; }
            QFile file(path);
            if (!localPathProblem(path).isEmpty() || !file.open(QIODevice::ReadOnly) || file.size() > 16 * 1024 * 1024) {
                cover(check, "failed", "Connection state unavailable or exceeds 16 MiB"); continue;
            }
            QJsonParseError parse;
            const auto doc = QJsonDocument::fromJson(file.read(16 * 1024 * 1024), &parse);
            auto net = doc.object().value("net"), properties = net.toObject().value("http_server_properties");
            bool valid = parse.error == QJsonParseError::NoError && doc.isObject() && file.atEnd() &&
                (net.isUndefined() || net.isObject()) && (properties.isUndefined() || properties.isObject());
            const auto servers = properties.toObject().value("servers"), broken = properties.toObject().value("broken_alternative_services");
            valid = valid && (servers.isUndefined() || servers.isArray()) && (broken.isUndefined() || broken.isArray());
            for (const auto& row : servers.toArray()) valid = valid && row.isObject() && row.toObject().value("server").isString();
            for (const auto& row : broken.toArray()) valid = valid && row.isObject() && row.toObject().value("host").isString();
            if (!valid) { cover(check, "failed", "Malformed connection state; no successful contacts inferred"); continue; }
            auto origins = [&](const QJsonArray& rows, const QString& key, const QString& grade) {
                for (const auto& row : rows) {
                    if (cancel) break;
                    const auto origin = row.toObject().value(key).toString();
                    const auto host = QUrl(origin.contains("://") ? origin : "https://" + origin).host();
                    ++checked;
                    if (!host.isEmpty()) hit(host, path, grade, label + ": persisted browser connection state; broken alternative services indicate attempted contact only.");
                }
            };
            origins(servers.toArray(), "server", "contacted"); origins(broken.toArray(), "host", "attempted");
            cover(check, cancel ? "cancelled" : "completed", "Only parsed server host fields matched; unrelated strings and URL paths are not contact evidence");
        }
        if (firefox) {
            const auto path = QDir(root).filePath("SiteSecurityServiceState.txt");
            QFile file(path);
            if (!QFileInfo::exists(path)) cover(label + "/HSTS", "skipped", "HSTS artifact absent");
            else if (!localPathProblem(path).isEmpty() || !file.open(QIODevice::ReadOnly)) cover(label + "/HSTS", "failed", "HSTS artifact unavailable");
            else {
                const auto bytes = file.read(16 * 1024 * 1024);
                for (const auto& line : QString::fromUtf8(bytes).split('\n')) {
                    if (cancel) break;
                    const auto end = line.indexOf(":HSTS");
                    if (end > 0) { ++checked; hit(line.left(end), path, "contacted", label + ": persisted HSTS host state."); }
                }
                cover(label + "/HSTS", cancel ? "cancelled" : file.atEnd() ? "completed" : "partial", "Bounded HSTS state read");
            }
        } else for (const auto& relative : {"TransportSecurity", "Network/TransportSecurity"}) {
            const auto path = QDir(root).filePath(relative), check = label + "/" + relative;
            if (!QFileInfo::exists(path)) { cover(check, "skipped", "HSTS artifact absent"); continue; }
            QFile file(path);
            if (!localPathProblem(path).isEmpty() || !file.open(QIODevice::ReadOnly) || file.size() > 16 * 1024 * 1024) {
                cover(check, "failed", "HSTS artifact unavailable or exceeds 16 MiB"); continue;
            }
            QJsonParseError error;
            const auto data = QJsonDocument::fromJson(file.readAll(), &error);
            if (error.error != QJsonParseError::NoError || !data.isObject() ||
                (data.object().contains("sts") && !data.object().value("sts").isArray())) {
                cover(check, "failed", "Malformed HSTS JSON or unsupported shape"); continue;
            }
            QHash<QString, QJsonObject> held; bool valid = true;
            for (const auto& entry : data.object().value("sts").toArray()) {
                if (!entry.isObject() || !entry.toObject().value("host").isString()) { valid = false; break; }
                held.insert(entry.toObject().value("host").toString(), entry.toObject()); ++checked;
            }
            if (!valid) { cover(check, "failed", "HSTS entry missing a host string"); continue; }
            for (const auto& indicator : indicators.entries()) {
                if (cancel) break;
                if (indicator.type != "domain") continue;
                QByteArray wire;
                for (const auto& part : indicator.value.split('.')) { const auto bytes = part.toLatin1(); wire.append(static_cast<char>(bytes.size())); wire.append(bytes); }
                wire.append('\0');
                const auto fingerprint = QString::fromLatin1(QCryptographicHash::hash(wire, QCryptographicHash::Sha256).toBase64());
                if (!held.contains(fingerprint)) continue;
                const auto seconds = held[fingerprint].value("sts_observed").toDouble(0);
                const auto observed = seconds > 0 && seconds < 253402300799.0 ? QDateTime::fromSecsSinceEpoch(static_cast<qint64>(seconds), QTimeZone::UTC).toString(Qt::ISODate) : QString{};
                hit(indicator.value, path, "contacted", label + ": exact DNS-wire SHA-256 HSTS match; browser persisted HTTPS host state.", observed);
            }
            cover(check, cancel ? "cancelled" : "completed", "Exact published-host fingerprints only; other visited hosts are not decoded");
        }
    }
    if (cancel) cover("browser-cancel", "cancelled", "User cancelled; remaining artifacts not checked");
    if (findings.size() >= 10000) cover("browser-findings", "partial", "10,000-finding retention limit reached");
    return {{"module", "browser"}, {"checked", QVariant::fromValue(checked)}, {"findings", findings}, {"coverage", coverage}};
}
}
