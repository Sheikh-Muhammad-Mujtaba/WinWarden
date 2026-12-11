#include "app/cleanup_scan.hpp"
#include "platform/dir_listing.hpp"
#include "platform/local_paths.hpp"

#include <QDateTime>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QObject>
#include <QSet>
#include <algorithm>
#include <vector>

namespace zeroday {
namespace {

constexpr qint64 kMsPerSecond = 1000;
const QSet<QString> kCatalogKeys{"schema", "version", "updated", "provenance", "rules"};
const QSet<QString> kRuleKeys{"id", "app", "view", "group", "tier", "source", "paths", "include", "exclude", "recursive", "measure",
                              "min_age_days", "processes", "verified", "provenance", "guidance"};

std::string utf8(const QString& text) { return text.toStdString(); }
QString fromUtf8(const std::string& text) { return QString::fromStdString(text); }

bool readStrings(const QJsonObject& object, const QString& key, std::vector<std::string>& out, QStringList& issues, const QString& where) {
    if (!object.contains(key)) return true;
    const auto value = object.value(key);
    if (!value.isArray()) { issues << where + ": " + key + " must be an array of strings"; return false; }
    out.clear();
    for (const auto& item : value.toArray()) {
        if (!item.isString()) { issues << where + ": " + key + " must contain only strings"; return false; }
        out.push_back(utf8(item.toString()));
    }
    return true;
}

bool readString(const QJsonObject& object, const QString& key, std::string& out, QStringList& issues, const QString& where) {
    if (!object.contains(key)) return true;
    if (!object.value(key).isString()) { issues << where + ": " + key + " must be a string"; return false; }
    out = utf8(object.value(key).toString());
    return true;
}

bool sameFile(const QString& a, const QString& b) {
#ifdef Q_OS_WIN
    constexpr auto kCase = Qt::CaseInsensitive;
#else
    constexpr auto kCase = Qt::CaseSensitive;
#endif
    return !a.isEmpty() && !b.isEmpty() && QDir::cleanPath(a).compare(QDir::cleanPath(b), kCase) == 0;
}

// Resolves a template to existing folders. Wildcard segments match direct
// sub-folders that are not links or cloud placeholders.
QStringList resolveFolders(const cleanup::Template& expanded, QStringList& linked) {
    QStringList current{QString::fromStdString(expanded.variable)};
    std::vector<DirItem> listing;
    for (const auto& segment : expanded.segments) {
        QStringList next;
        const auto name = QString::fromStdString(segment);
        for (const auto& base : current) {
            if (!cleanup::has_wildcard(segment)) { next << joinPath(base, name); continue; }
            if (listDirectory(base, listing, false, nullptr) == ListResult::unreadable) continue;
            for (const auto& item : listing) {
                if (!item.directory || !cleanup::glob_match(segment, item.name.toStdString())) continue;
                if (item.link || item.cloud) { linked << joinPath(base, item.name); continue; }
                next << joinPath(base, item.name);
            }
        }
        current = next;
    }
    QStringList existing;
    for (const auto& folder : current) {
        const QFileInfo info(folder);
        if (!info.exists() && !info.isSymLink()) continue;
        if (!localPathProblem(folder).isEmpty() || !info.isDir()) { linked << folder; continue; }
        existing << folder;
    }
    return existing;
}

struct Walker {
    const cleanup::Rule& rule;
    const CleanupEnvironment& env;
    const std::atomic_bool& cancel;
    CleanupRuleResult& result;
    QList<CleanupItem>* items = nullptr;
    quint64* truncated = nullptr;
    bool rootDenied = false;
    bool rootUnreadable = false;
    QString firstProblem;

    void addFile(const QString& folder, const QString& relativeFolder, const DirItem& item) {
        const auto name = item.name.toStdString();
        if (cleanup::is_protected_name(name)) { ++result.protectedFiles; return; }
        if (!cleanup::rule_matches(rule, name)) return;
        const qint64 modifiedSecs = item.modifiedMs / kMsPerSecond;
        if (!cleanup::old_enough(modifiedSecs, env.nowSecs, rule.min_age_days)) {
            ++result.recentFiles;
            result.recentBytes += item.size;
            return;
        }
        ++result.files;
        result.bytes += item.size;
        result.onDisk += item.allocation;
        if (!result.oldestMs || item.modifiedMs < result.oldestMs) result.oldestMs = item.modifiedMs;
        result.newestMs = std::max(result.newestMs, item.modifiedMs);
        if (!items) return;
        if (items->size() >= env.maxItemsPerView) { ++*truncated; return; }
        CleanupItem row;
        row.ruleId = fromUtf8(rule.id);
        row.app = fromUtf8(rule.app);
        row.group = fromUtf8(rule.group);
        row.tier = rule.tier;
        row.path = QDir::toNativeSeparators(joinPath(folder, item.name));
        row.folder = QDir::toNativeSeparators(relativeFolder);
        row.size = item.size;
        row.onDisk = item.allocation;
        row.modifiedMs = item.modifiedMs;
        row.createdMs = item.createdMs;
        row.currentLog = sameFile(joinPath(folder, item.name), env.currentLog);
        row.appRunning = !result.runningOwners.isEmpty();
        items->append(row);
    }

    void walk(const QString& root) {
        std::vector<std::pair<QString, QString>> stack{{root, QString()}};
        std::vector<DirItem> listing;
        while (!stack.empty() && !cancel) {
            const auto [folder, relative] = stack.back();
            stack.pop_back();
            std::string reason;
            const auto listed = listDirectory(folder, listing, false, &reason);
            if (listed != ListResult::ok) {
                ++result.unreadableFolders;
                if (firstProblem.isEmpty()) firstProblem = QDir::toNativeSeparators(folder) + QStringLiteral(": ") + QString::fromStdString(reason);
                if (folder == root && listed == ListResult::unreadable) {
                    rootUnreadable = true;
                    rootDenied = reason == "Access denied";
                }
                if (listed == ListResult::unreadable) continue;
            }
            for (const auto& item : listing) {
                if (item.link) { ++result.linksSkipped; continue; }
                if (item.cloud || item.recallOnOpen || item.offline) { ++result.placeholders; continue; }
                if (item.directory) {
                    if (rule.recursive) stack.emplace_back(joinPath(folder, item.name), relative.isEmpty() ? item.name : relative + u'/' + item.name);
                    continue;
                }
                addFile(folder, relative, item);
            }
        }
    }
};

CleanupRuleResult scanRule(const cleanup::Rule& rule, const CleanupEnvironment& env, const std::atomic_bool& cancel,
                           CleanupScanResult& scan) {
    CleanupRuleResult result;
    result.rule = rule;
    for (const auto& owner : cleanup::running_owners(rule, [&env] {
             std::vector<std::string> names;
             for (const auto& name : env.running) names.push_back(name.toStdString());
             return names;
         }()))
        result.runningOwners << fromUtf8(owner);
    if (!cleanup::measured(rule)) {
        result.state = CleanupRuleState::guidance_only;
        result.reason = fromUtf8(rule.guidance);
        return result;
    }
    if (rule.source == cleanup::Source::recycle_bin) {
        const auto info = env.recycleBin ? env.recycleBin() : std::nullopt;
        if (!info) { result.state = CleanupRuleState::unavailable; result.reason = QObject::tr("The Recycle Bin size could not be read."); return result; }
        result.files = info->items;
        result.bytes = result.onDisk = info->bytes;
        result.state = CleanupRuleState::measured;
        return result;
    }
    cleanup::Variables variables;
    for (auto it = env.variables.cbegin(); it != env.variables.cend(); ++it) variables[it.key().toStdString()] = it.value().toStdString();
    QStringList linked;
    for (const auto& path : rule.paths) {
        if (const auto expanded = cleanup::expand(path, variables)) result.roots << resolveFolders(*expanded, linked);
    }
    result.roots.removeDuplicates();
    result.linksSkipped += static_cast<quint64>(linked.size());
    if (result.roots.isEmpty()) {
        result.state = CleanupRuleState::not_found;
        result.reason = linked.isEmpty() ? QObject::tr("Not present on this PC.") : QObject::tr("Only links or junctions were found; they are not followed.");
        return result;
    }
    Walker walker{rule, env, cancel, result};
    if (rule.view == cleanup::View::history) { walker.items = &scan.history; walker.truncated = &scan.historyTruncated; }
    if (rule.view == cleanup::View::logs) { walker.items = &scan.logs; walker.truncated = &scan.logsTruncated; }
    int unreadableRoots = 0;
    bool denied = false;
    for (const auto& root : result.roots) {
        walker.rootUnreadable = walker.rootDenied = false;
        walker.walk(root);
        if (walker.rootUnreadable) { ++unreadableRoots; denied = denied || walker.rootDenied; }
    }
    // Caches of a running app are measured and can be cleaned (owner's decision, 2026-12-11):
    // removal skips each file the app has open and reports it as in use. History and logs
    // are listed, with their items marked as in use.
    if (cancel) {
        result.state = CleanupRuleState::cancelled;
        result.reason = QObject::tr("Stopped before this rule finished; totals are incomplete.");
    } else if (unreadableRoots == result.roots.size()) {
        result.state = denied && !env.elevated ? CleanupRuleState::needs_admin : CleanupRuleState::unreadable;
        result.reason = denied && !env.elevated ? QObject::tr("Needs administrator mode to list.") : walker.firstProblem;
    } else if (result.unreadableFolders) {
        result.state = CleanupRuleState::partial;
        result.reason = QObject::tr("%1 folders could not be read and are not counted: %2").arg(result.unreadableFolders).arg(walker.firstProblem);
    } else {
        result.state = CleanupRuleState::measured;
    }
    if (!cancel && rule.view == cleanup::View::caches && !result.runningOwners.isEmpty() && cleanup::actionable(rule.tier)) {
        const auto note = QObject::tr("%1 is running: files it has open are skipped when cleaning.")
                              .arg(result.runningOwners.join(QStringLiteral(", ")));
        result.reason = result.reason.isEmpty() ? note : note + QStringLiteral(" ") + result.reason;
    }
    return result;
}

} // namespace

QString cleanupStateName(CleanupRuleState state) {
    switch (state) {
    case CleanupRuleState::measured: return QStringLiteral("measured");
    case CleanupRuleState::partial: return QStringLiteral("partial");
    case CleanupRuleState::not_found: return QStringLiteral("not_found");
    case CleanupRuleState::skipped_running: return QStringLiteral("skipped_running");
    case CleanupRuleState::needs_admin: return QStringLiteral("needs_admin");
    case CleanupRuleState::unreadable: return QStringLiteral("unreadable");
    case CleanupRuleState::guidance_only: return QStringLiteral("guidance_only");
    case CleanupRuleState::unavailable: return QStringLiteral("unavailable");
    case CleanupRuleState::cancelled: return QStringLiteral("cancelled");
    }
    return QStringLiteral("unavailable");
}

CleanupCatalogLoad parseCleanupCatalog(const QByteArray& json) {
    CleanupCatalogLoad load;
    QJsonParseError error{};
    const auto document = QJsonDocument::fromJson(json, &error);
    if (error.error != QJsonParseError::NoError || !document.isObject()) {
        load.issues << QStringLiteral("catalog is not a JSON object: %1").arg(error.errorString());
        return load;
    }
    const auto root = document.object();
    for (const auto& key : root.keys())
        if (!kCatalogKeys.contains(key)) load.issues << QStringLiteral("catalog: unknown field '%1'").arg(key);
    readString(root, "schema", load.catalog.schema, load.issues, "catalog");
    readString(root, "updated", load.catalog.updated, load.issues, "catalog");
    readString(root, "provenance", load.catalog.provenance, load.issues, "catalog");
    if (!root.value("version").isDouble()) load.issues << QStringLiteral("catalog: version must be a number");
    else load.catalog.version = root.value("version").toInt();
    if (!root.value("rules").isArray()) load.issues << QStringLiteral("catalog: rules must be an array");
    int index = 0;
    for (const auto& value : root.value("rules").toArray()) {
        const auto where = QStringLiteral("rule %1").arg(index++);
        if (!value.isObject()) { load.issues << where + ": must be an object"; continue; }
        const auto object = value.toObject();
        cleanup::Rule rule;
        for (const auto& key : object.keys())
            if (!kRuleKeys.contains(key)) load.issues << where + QStringLiteral(": unknown field '%1'").arg(key);
        readString(object, "id", rule.id, load.issues, where);
        readString(object, "app", rule.app, load.issues, where);
        readString(object, "group", rule.group, load.issues, where);
        readString(object, "provenance", rule.provenance, load.issues, where);
        readString(object, "guidance", rule.guidance, load.issues, where);
        std::string text;
        if (readString(object, "view", text, load.issues, where)) {
            if (const auto view = cleanup::parse_view(text)) rule.view = *view;
            else load.issues << where + QStringLiteral(": unknown view '%1'").arg(fromUtf8(text));
        }
        text.clear();
        if (readString(object, "tier", text, load.issues, where)) {
            if (const auto tier = cleanup::parse_tier(text)) rule.tier = *tier;
            else load.issues << where + QStringLiteral(": unknown tier '%1'").arg(fromUtf8(text));
        }
        text.clear();
        if (readString(object, "source", text, load.issues, where)) {
            if (const auto source = cleanup::parse_source(text)) rule.source = *source;
            else load.issues << where + QStringLiteral(": unknown source '%1'").arg(fromUtf8(text));
        }
        readStrings(object, "paths", rule.paths, load.issues, where);
        readStrings(object, "include", rule.include, load.issues, where);
        readStrings(object, "exclude", rule.exclude, load.issues, where);
        readStrings(object, "processes", rule.processes, load.issues, where);
        if (object.contains("recursive")) {
            if (object.value("recursive").isBool()) rule.recursive = object.value("recursive").toBool();
            else load.issues << where + QStringLiteral(": recursive must be true or false");
        }
        if (object.contains("measure")) {
            if (object.value("measure").isBool()) rule.measure = object.value("measure").toBool();
            else load.issues << where + QStringLiteral(": measure must be true or false");
        }
        if (object.contains("verified")) {
            if (object.value("verified").isBool()) rule.verified = object.value("verified").toBool();
            else load.issues << where + QStringLiteral(": verified must be true or false");
        }
        if (object.contains("min_age_days")) {
            const auto age = object.value("min_age_days");
            if (age.isDouble() && age.toDouble() == static_cast<double>(age.toInt())) rule.min_age_days = age.toInt();
            else load.issues << where + QStringLiteral(": min_age_days must be a whole number");
        }
        load.catalog.rules.push_back(std::move(rule));
    }
    for (const auto& issue : cleanup::validate(load.catalog))
        load.issues << (issue.rule_id.empty() ? QStringLiteral("catalog") : fromUtf8(issue.rule_id)) + QStringLiteral(": ") + fromUtf8(issue.message);
    if (!load.ok()) load.catalog.rules.clear();
    return load;
}

CleanupCatalogLoad loadBuiltInCleanupCatalog() {
    QFile file(QStringLiteral(":/cleanup/rules.json"));
    if (!file.open(QIODevice::ReadOnly)) {
        CleanupCatalogLoad load;
        load.issues << QStringLiteral("The built-in cleanup catalog is missing.");
        return load;
    }
    return parseCleanupCatalog(file.readAll());
}

CleanupEnvironment systemCleanupEnvironment(const QString& appDataFolder, bool elevated) {
    CleanupEnvironment env;
    env.variables = cleanupVariables(appDataFolder);
    env.running = runningProcessNames();
    env.recycleBin = [] { return queryRecycleBin(); };
    if (!appDataFolder.isEmpty()) env.currentLog = QDir(appDataFolder).filePath(QStringLiteral("logs/zeroday.log"));
    env.nowSecs = QDateTime::currentSecsSinceEpoch();
    env.elevated = elevated;
    return env;
}

CleanupScanResult runCleanupScan(const cleanup::Catalog& catalog, const CleanupEnvironment& environment,
                                 const std::atomic_bool& cancel, const std::function<void(const QString&)>& progress) {
    QElapsedTimer clock;
    clock.start();
    CleanupScanResult scan;
    scan.nowSecs = environment.nowSecs ? environment.nowSecs : QDateTime::currentSecsSinceEpoch();
    auto env = environment;
    env.nowSecs = scan.nowSecs;
    for (const auto& rule : catalog.rules) {
        if (cancel) {
            CleanupRuleResult skipped;
            skipped.rule = rule;
            skipped.state = CleanupRuleState::cancelled;
            skipped.reason = QObject::tr("Not measured: the scan was stopped.");
            scan.rules.append(skipped);
            continue;
        }
        if (progress) progress(fromUtf8(rule.app));
        scan.rules.append(scanRule(rule, env, cancel, scan));
    }
    scan.cancelled = cancel;
    scan.elapsedMs = clock.elapsed();
    return scan;
}

} // namespace zeroday
