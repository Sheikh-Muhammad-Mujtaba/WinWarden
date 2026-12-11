#include "app/leftover_scan.hpp"
#include "platform/dir_listing.hpp"

#include <QDateTime>
#include <QDir>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QProcessEnvironment>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QUuid>
#include <set>
#include <algorithm>

namespace zeroday {
namespace {

using namespace leftovers;

constexpr int kMaxDepth = 64;

QString fromUtf8(const std::string& text) { return QString::fromUtf8(text.data(), static_cast<qsizetype>(text.size())); }

QStringList reasonList(const std::vector<std::string>& reasons) {
    QStringList out;
    for (const auto& reason : reasons) out << QString::fromStdString(reason);
    return out;
}

struct Totals { quint64 files = 0, bytes = 0, onDisk = 0, unreadable = 0, links = 0; };

// Link-safe size of one folder from directory metadata only.
Totals measure(const QString& root, const std::atomic_bool& cancel, bool& partial) {
    Totals totals;
    struct Pending { QString path; int depth; };
    std::vector<Pending> stack{{root, 0}};
    std::vector<DirItem> items;
    while (!stack.empty()) {
        if (cancel) { partial = true; break; }
        const auto current = std::move(stack.back());
        stack.pop_back();
        std::string reason;
        const auto listed = listDirectory(current.path, items, false, &reason);
        if (listed != ListResult::ok) { ++totals.unreadable; partial = true; }
        if (listed == ListResult::unreadable) continue;
        for (const auto& item : items) {
            if (item.directory) {
                if (item.link || (item.cloud && item.recallOnOpen) || current.depth >= kMaxDepth) { ++totals.links; continue; }
                stack.push_back({joinPath(current.path, item.name), current.depth + 1});
                continue;
            }
            ++totals.files;
            totals.bytes += item.size;
            totals.onDisk += item.allocation ? item.allocation : item.size;
        }
    }
    return totals;
}

} // namespace

LeftoverEnvironment systemLeftoverEnvironment() {
    LeftoverEnvironment env;
    // Classic installers register in the Uninstall keys; Microsoft Store / MSIX apps (for
    // example Claude, ChatGPT/Codex, Python Install Manager) only in the AppModel repository.
    env.installedApps = [] {
        auto apps = readUninstallEntries();
        for (auto& app : readStorePackages()) apps.push_back(std::move(app));
        // Per-user programs and SDK folders with an uninstaller but no install record
        // (for example Antigravity in AppData\Local\Programs, or C:\xampp).
        for (auto& app : readProgramFolders()) apps.push_back(std::move(app));
        return apps;
    };
    env.vendorKeys = [] { return readVendorKeys(); };
    env.runEntries = [] { return readRunEntries(); };
    env.serviceTargets = [] { return readServiceTargets(); };
    env.processPaths = [] { return runningProcessPaths(); };
    env.pathDirectories = [] { return pathDirectories(); };
    // Only absolute local drive paths can be shown missing; anything else counts as present (unknown).
    env.pathExists = [](const QString& path) {
        const auto native = QDir::fromNativeSeparators(path.trimmed());
        const bool drivePath = native.size() > 2 && native[1] == u':' && native[2] == u'/';
        return !drivePath || QFileInfo::exists(native);
    };
    const auto vars = QProcessEnvironment::systemEnvironment();
    const auto add = [&env](const QString& label, const QString& path) {
        if (!path.isEmpty()) env.folderRoots.push_back({label, QDir::fromNativeSeparators(path)});
    };
    add(QStringLiteral("Program Files"), vars.value(QStringLiteral("ProgramFiles")));
    add(QStringLiteral("Program Files (x86)"), vars.value(QStringLiteral("ProgramFiles(x86)")));
    add(QStringLiteral("ProgramData"), vars.value(QStringLiteral("ProgramData")));
    add(QStringLiteral("AppData Roaming"), vars.value(QStringLiteral("APPDATA")));
    add(QStringLiteral("AppData Local"), vars.value(QStringLiteral("LOCALAPPDATA")));
    const auto local = vars.value(QStringLiteral("LOCALAPPDATA"));
    if (!local.isEmpty()) add(QStringLiteral("AppData LocalLow"), QDir::cleanPath(local + QStringLiteral("/../LocalLow")));
    return env;
}

LeftoverScanResult runLeftoverScan(const LeftoverEnvironment& env, const std::atomic_bool& cancel,
                                   const std::function<void(const QString&)>& progress) {
    QElapsedTimer timer;
    timer.start();
    LeftoverScanResult result;
    result.nowSecs = env.nowSecs ? env.nowSecs : QDateTime::currentSecsSinceEpoch();
    const auto say = [&progress](const QString& text) { if (progress) progress(text); };
    const auto finish = [&] { result.elapsedMs = timer.elapsed(); return result; };
    const auto exists = [&env](const std::string& path) { return !env.pathExists || env.pathExists(fromUtf8(path)); };

    say(QObject::tr("Reading installed apps"));
    Inventory inventory;
    if (env.installedApps) inventory.apps = env.installedApps();
    inventory.apps.erase(std::remove_if(inventory.apps.begin(), inventory.apps.end(), [](const InstalledApp& a) { return a.name.empty(); }),
                         inventory.apps.end());
    result.installedApps = inventory.apps.size();
    for (const auto& name : env.knownUninstalled) inventory.known_uninstalled.push_back(name.toStdString());
    const auto runEntries = env.runEntries ? env.runEntries() : std::vector<RunEntryInfo>{};
    if (env.serviceTargets) for (const auto& path : env.serviceTargets()) inventory.referenced_paths.push_back(path.toStdString());
    for (const auto& entry : runEntries) inventory.referenced_paths.push_back(command_target(entry.command.toStdString()));
    if (env.processPaths) for (const auto& path : env.processPaths()) inventory.running_paths.push_back(path.toStdString());
    if (env.pathDirectories) for (const auto& path : env.pathDirectories()) inventory.path_dirs.push_back(path.toStdString());

    const auto note = [&result](const Assessment& a) {
        if (a.excluded == ExcludeReason::system_name) ++result.excludedSystem;
        else if (a.excluded == ExcludeReason::installed_app) ++result.excludedInstalled;
        else if (a.excluded == ExcludeReason::referenced || a.excluded == ExcludeReason::in_use) ++result.excludedReferenced;
    };
    const auto room = [&] { return result.items.size() < env.maxItems; };
    const auto fill = [](LeftoverItem& item, const Assessment& a) {
        item.verdict = a.verdict;
        item.confidence = a.confidence;
        item.matched = QString::fromStdString(a.matched);
        item.reasons = reasonList(a.reasons);
    };

    // Orphan uninstall entries: both the install folder and the uninstall target are gone.
    say(QObject::tr("Checking uninstall entries"));
    for (const auto* app : orphaned_apps(inventory, exists)) {
        ++result.orphanEntries;
        if (!room()) { ++result.notListed; continue; }
        const Candidate candidate{Kind::uninstall_entry, app->name, app->key};
        const auto a = assess_missing_target(candidate, inventory, exists, app->uninstall_target);
        note(a);
        if (a.verdict == Verdict::excluded) continue;
        LeftoverItem item;
        item.kind = Kind::uninstall_entry;
        item.location = QObject::tr("Uninstall list");
        item.name = fromUtf8(app->name);
        item.path = fromUtf8(app->registry_path.empty() ? app->key : app->registry_path);
        fill(item, a);
        if (!app->install_location.empty()) item.reasons << QObject::tr("Its install location %1 does not exist").arg(fromUtf8(app->install_location));
        item.needsBackup = true;
        result.items.append(item);
    }
    if (cancel) { result.cancelled = true; return finish(); }

    say(QObject::tr("Checking startup entries"));
    for (const auto& entry : runEntries) {
        ++result.runEntriesExamined;
        if (!room()) { ++result.notListed; continue; }
        const auto target = command_target(entry.command.toStdString());
        const Candidate candidate{Kind::run_entry, entry.name.toStdString(), entry.location.toStdString()};
        const auto a = assess_missing_target(candidate, inventory, exists, target);
        note(a);
        if (a.verdict == Verdict::excluded) continue;
        LeftoverItem item;
        item.kind = Kind::run_entry;
        item.location = entry.location;
        item.name = entry.name;
        item.path = entry.location + QStringLiteral(" \\ ") + entry.name;
        fill(item, a);
        item.needsBackup = true;
        result.items.append(item);
    }

    say(QObject::tr("Checking registry keys"));
    if (env.vendorKeys) {
        for (const auto& key : env.vendorKeys()) {
            if (cancel) { result.cancelled = true; return finish(); }
            ++result.keysExamined;
            const Candidate candidate{Kind::registry_key, key.name.toStdString(), registryDisplayPath(key).toStdString()};
            const auto a = assess(candidate, inventory, exists);
            note(a);
            if (a.verdict == Verdict::excluded) continue;
            if (!room()) { ++result.notListed; continue; }
            LeftoverItem item;
            item.kind = Kind::registry_key;
            item.location = key.location;
            item.name = key.name;
            item.path = registryDisplayPath(key);
            item.modifiedMs = key.lastWriteMs;
            fill(item, a);
            item.needsBackup = true;
            result.items.append(item);
        }
    }

    for (const auto& root : env.folderRoots) {
        say(QObject::tr("Checking folders in %1").arg(root.location));
        std::vector<DirItem> entries;
        std::string reason;
        const auto listed = listDirectory(root.path, entries, false, &reason);
        if (listed == ListResult::unreadable) {
            ++result.unreadableFolders;
            result.gaps << QObject::tr("%1 could not be listed (%2), so its folders were not checked.").arg(root.location, QString::fromStdString(reason));
            continue;
        }
        if (listed == ListResult::partial) result.gaps << QObject::tr("%1 was only partly listed.").arg(root.location);
        for (const auto& entry : entries) {
            if (cancel) { result.cancelled = true; return finish(); }
            if (!entry.directory) continue;
            if (entry.link || entry.cloud) { ++result.linksSkipped; continue; }
            ++result.foldersExamined;
            const auto path = joinPath(root.path, entry.name);
            const Candidate candidate{Kind::folder, entry.name.toStdString(), QDir::toNativeSeparators(path).toStdString()};
            const auto a = assess(candidate, inventory, exists);
            note(a);
            if (a.verdict == Verdict::excluded) continue;
            if (!room()) { ++result.notListed; continue; }
            LeftoverItem item;
            item.kind = Kind::folder;
            item.location = root.location;
            item.name = entry.name;
            item.path = QDir::toNativeSeparators(path);
            item.modifiedMs = entry.modifiedMs;
            fill(item, a);
            const auto totals = measure(path, cancel, item.partial);
            item.files = totals.files; item.bytes = totals.bytes; item.onDisk = totals.onDisk;
            result.unreadableFolders += totals.unreadable;
            result.linksSkipped += totals.links;
            result.items.append(item);
        }
    }
    if (cancel) result.cancelled = true;

    result.gaps << QObject::tr("Scheduled tasks were not checked,, so a folder a task still uses can appear here.")
                << QObject::tr("Store (AppX) packages, broken shortcuts, shell extensions and file associations are not checked in this version.")
                << QObject::tr("This app does not record which apps were installed earlier yet, so nothing is rated High from history.");
    if (result.notListed) result.gaps << QObject::tr("%1 more items were found but not listed (list limit).").arg(result.notListed);
    return finish();
}

LeftoverRecheck prepareLeftoverRecheck(const LeftoverEnvironment& env) {
    LeftoverRecheck recheck;
    auto& inventory = recheck.inventory;
    if (env.installedApps) inventory.apps = env.installedApps();
    inventory.apps.erase(std::remove_if(inventory.apps.begin(), inventory.apps.end(), [](const InstalledApp& a) { return a.name.empty(); }),
                         inventory.apps.end());
    for (const auto& name : env.knownUninstalled) inventory.known_uninstalled.push_back(name.toStdString());
    if (env.serviceTargets) for (const auto& path : env.serviceTargets()) inventory.referenced_paths.push_back(path.toStdString());
    if (env.runEntries) for (const auto& entry : env.runEntries()) inventory.referenced_paths.push_back(command_target(entry.command.toStdString()));
    if (env.processPaths) for (const auto& path : env.processPaths()) inventory.running_paths.push_back(path.toStdString());
    if (env.pathDirectories) for (const auto& path : env.pathDirectories()) inventory.path_dirs.push_back(path.toStdString());
    recheck.pathExists = env.pathExists;
    recheck.roots = env.folderRoots;
    return recheck;
}

QString leftoverRecheckProblem(const LeftoverRecheck& recheck, Kind kind, const QString& name, const QString& path) {
    const auto exists = [&recheck](const std::string& p) { return !recheck.pathExists || recheck.pathExists(fromUtf8(p)); };
    Assessment a;
    switch (kind) {
    case Kind::run_entry:
        return QObject::tr("Startup entries are registry values; this version does not remove them");
    case Kind::folder: {
        const auto parent = normalize_path(QFileInfo(QDir::fromNativeSeparators(path)).absolutePath().toStdString());
        const bool underRoot = std::any_of(recheck.roots.begin(), recheck.roots.end(),
                                           [&parent](const LeftoverRoot& root) { return normalize_path(root.path.toStdString()) == parent; });
        if (!underRoot) return QObject::tr("Not a direct child of a leftover location; refused");
        a = assess(Candidate{Kind::folder, name.toStdString(), QDir::toNativeSeparators(path).toStdString()}, recheck.inventory, exists);
        break;
    }
    case Kind::registry_key:
        a = assess(Candidate{Kind::registry_key, name.toStdString(), path.toStdString()}, recheck.inventory, exists);
        break;
    case Kind::uninstall_entry: {
        const auto wanted = normalize_path(path.toStdString());
        const auto& apps = recheck.inventory.apps;
        const auto app = std::find_if(apps.begin(), apps.end(), [&wanted](const InstalledApp& entry) {
            return !entry.registry_path.empty() && normalize_path(entry.registry_path) == wanted;
        });
        if (app == apps.end()) return QObject::tr("The uninstall entry is no longer present");
        const auto orphans = orphaned_apps(recheck.inventory, exists);
        if (std::find(orphans.begin(), orphans.end(), &*app) == orphans.end())
            return QObject::tr("Its install folder or uninstaller exists again, so it is no longer an orphan");
        a = assess_missing_target(Candidate{Kind::uninstall_entry, app->name, app->key}, recheck.inventory, exists, app->uninstall_target);
        break;
    }
    }
    const auto why = reasonList(a.reasons).join(QStringLiteral("; "));
    if (a.verdict == Verdict::excluded) return QObject::tr("No longer offered for removal: %1").arg(why);
    if (a.verdict == Verdict::protected_item) return QObject::tr("Protected now: %1").arg(why);
    return {};
}

namespace {

// One short-lived connection owned by the calling (worker) thread.
class HistoryDb {
public:
    explicit HistoryDb(const QString& path) : name_(QStringLiteral("app-history-") + QUuid::createUuid().toString(QUuid::WithoutBraces)) {
        db_ = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), name_);
        db_.setDatabaseName(path);
        db_.setConnectOptions(QStringLiteral("QSQLITE_BUSY_TIMEOUT=5000"));
        open_ = db_.open();
    }
    ~HistoryDb() {
        db_.close();
        db_ = {};
        QSqlDatabase::removeDatabase(name_);
    }
    HistoryDb(const HistoryDb&) = delete;
    HistoryDb& operator=(const HistoryDb&) = delete;
    [[nodiscard]] bool open() const { return open_; }
    QSqlDatabase& db() { return db_; }
private:
    QString name_;
    QSqlDatabase db_;
    bool open_ = false;
};

} // namespace

AppHistory updateInstalledAppHistory(const QString& database, const std::vector<InstalledApp>& apps, const QString& nowUtc) {
    AppHistory history;
    if (database.isEmpty()) return history;
    HistoryDb connection(database);
    if (!connection.open()) { history.error = connection.db().lastError().text(); return history; }
    auto& db = connection.db();
    if (!db.transaction()) { history.error = db.lastError().text(); return history; }
    QSqlQuery upsert(db), mark(db), gone(db), count(db);
    const bool prepared =
        upsert.prepare(QStringLiteral(
            "INSERT INTO installed_apps_seen(name_key,name,publisher,first_seen_utc,last_seen_utc,installed,gone_since_utc) "
            "VALUES(?,?,?,?,?,1,NULL) ON CONFLICT(name_key) DO UPDATE SET name=excluded.name, publisher=excluded.publisher, "
            "last_seen_utc=excluded.last_seen_utc, installed=1, gone_since_utc=NULL")) &&
        mark.prepare(QStringLiteral("UPDATE installed_apps_seen SET installed=0, gone_since_utc=? WHERE installed=1 AND last_seen_utc<>?"));
    if (!prepared) { history.error = upsert.lastError().text(); db.rollback(); return history; }
    std::set<std::string> seen;
    constexpr int kMaxText = 500;
    for (const auto& app : apps) {
        const auto key = normalize_name(app.name);
        if (key.empty() || key.size() > 256 || app.system_component || !seen.insert(key).second) continue;
        upsert.bindValue(0, fromUtf8(key));
        upsert.bindValue(1, fromUtf8(app.name).left(kMaxText));
        upsert.bindValue(2, fromUtf8(app.publisher).left(kMaxText));
        upsert.bindValue(3, nowUtc);
        upsert.bindValue(4, nowUtc);
        if (!upsert.exec()) { history.error = upsert.lastError().text(); db.rollback(); return history; }
    }
    // Only when the uninstall list was read at all: an empty read must not mark everything gone.
    if (!seen.empty()) {
        mark.bindValue(0, nowUtc);
        mark.bindValue(1, nowUtc);
        if (!mark.exec()) { history.error = mark.lastError().text(); db.rollback(); return history; }
    }
    if (!db.commit()) { history.error = db.lastError().text(); return history; }
    if (gone.exec(QStringLiteral("SELECT name FROM installed_apps_seen WHERE installed=0 ORDER BY name")))
        while (gone.next()) history.gone << gone.value(0).toString();
    if (count.exec(QStringLiteral("SELECT count(*), min(first_seen_utc) FROM installed_apps_seen")) && count.next()) {
        history.recorded = count.value(0).toInt();
        history.firstSeen = count.value(1).toString();
    }
    return history;
}

QString clearInstalledAppHistory(const QString& database) {
    if (database.isEmpty()) return QObject::tr("Local storage is unavailable");
    HistoryDb connection(database);
    if (!connection.open()) return connection.db().lastError().text();
    QSqlQuery query(connection.db());
    if (!query.exec(QStringLiteral("DELETE FROM installed_apps_seen"))) return query.lastError().text();
    return {};
}

} // namespace zeroday
