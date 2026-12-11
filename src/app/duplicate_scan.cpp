#include "app/duplicate_scan.hpp"
#include "core/resource_policy.hpp"
#include "platform/content_hash.hpp"
#include "platform/dir_listing.hpp"
#include "platform/system_profile.hpp"

#include <QDir>
#include <QElapsedTimer>
#include <QHash>
#include <QSet>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QUuid>
#include <algorithm>
#include <chrono>
#include <map>
#include <optional>
#include <thread>
#include <vector>

#ifdef Q_OS_WIN
#define NOMINMAX
#include <windows.h>
#endif

namespace zeroday {
namespace {

constexpr int kMaxProblems = 500;
constexpr qint64 kProgressIntervalMs = 200;
constexpr auto kPollInterval = std::chrono::milliseconds(50);
constexpr int kIdHighShift = 32;
constexpr std::uint64_t kLowMask = 0xFFFFFFFFULL;

struct Candidate {
    std::uint32_t folder = 0;
    QString name;
    quint64 size = 0;
    qint64 modifiedMs = 0;
    qint64 createdMs = 0;
    quint64 fileId = 0;
    quint32 serial = 0;
    int links = 0;  // other names of the same file that were collapsed into this one
    QString key;    // quick-check key, then full SHA-256
};

struct Pending {
    QString path;
    bool driveRoot;
};

bool isDriveRoot(const QString& path) { return path.size() == 3 && path[1] == u':' && path[2] == u'/'; }

class CacheDb {
public:
    explicit CacheDb(const QString& path) {
        if (path.isEmpty()) return;
        db_ = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), name_);
        db_.setDatabaseName(path);
        db_.setConnectOptions(QStringLiteral("QSQLITE_BUSY_TIMEOUT=5000"));
        if (!db_.open()) return;
        lookup_.emplace(db_);
        store_.emplace(db_);
        ready_ = lookup_->prepare(QStringLiteral(
                     "SELECT sha256 FROM hash_cache WHERE identity=? AND size_bytes=? AND modified_ms=? AND created_ms=?")) &&
                 store_->prepare(QStringLiteral(
                     "INSERT OR REPLACE INTO hash_cache(identity,size_bytes,modified_ms,created_ms,sha256,cached_utc) VALUES(?,?,?,?,?,datetime('now'))"));
    }
    ~CacheDb() {
        if (!db_.isValid()) return;
        lookup_.reset();
        store_.reset();
        db_.close();
        db_ = {};
        QSqlDatabase::removeDatabase(name_);
    }
    bool ready() const { return ready_; }
    QString find(const QString& identity, const Candidate& c) {
        lookup_->bindValue(0, identity);
        lookup_->bindValue(1, static_cast<qlonglong>(c.size));
        lookup_->bindValue(2, c.modifiedMs);
        lookup_->bindValue(3, c.createdMs);
        QString sha;
        if (lookup_->exec() && lookup_->next()) sha = lookup_->value(0).toString();
        lookup_->finish();
        return sha;
    }
    void save(const QString& identity, const Candidate& c) {
        store_->bindValue(0, identity);
        store_->bindValue(1, static_cast<qlonglong>(c.size));
        store_->bindValue(2, c.modifiedMs);
        store_->bindValue(3, c.createdMs);
        store_->bindValue(4, c.key);
        store_->exec();
        store_->finish();
    }
    // Content that still has a finding to review: not ignored and not marked as safe.
    QSet<QString> openFindings() {
        QSet<QString> out;
        if (!db_.isOpen()) return out;
        QSqlQuery query(db_);
        if (query.exec(QStringLiteral(
                "SELECT DISTINCT o.sha256 FROM findings f JOIN file_observations o ON o.id=f.file_observation_id "
                "WHERE o.sha256 IS NOT NULL AND NOT EXISTS (SELECT 1 FROM ignore_rules i WHERE i.finding_id=f.id AND i.revoked_utc IS NULL) "
                "AND NOT EXISTS (SELECT 1 FROM trusted_content t WHERE t.sha256=o.sha256 AND t.revoked_utc IS NULL)")))
            while (query.next()) out.insert(query.value(0).toString());
        return out;
    }

private:
    QString name_ = QUuid::createUuid().toString(QUuid::WithoutBraces);
    QSqlDatabase db_;
    std::optional<QSqlQuery> lookup_, store_;
    bool ready_ = false;
};

QString identityOf(const Candidate& c) {
    if (!c.fileId) return {};
    return QStringLiteral("win:%1:%2:%3").arg(c.serial).arg(c.fileId >> kIdHighShift).arg(c.fileId & kLowMask);
}

// Runs fn(i) for i in [0, count) on `workers` threads; reports progress from this thread.
template <typename Fn>
void parallelFor(std::size_t count, unsigned workers, const std::atomic_bool& cancel,
                 const std::function<void(quint64)>& tick, Fn fn) {
    std::atomic_size_t next{0}, done{0};
    {
        std::vector<std::jthread> pool;
        const auto threads = std::max(1u, std::min<unsigned>(workers, static_cast<unsigned>(std::max<std::size_t>(count, 1))));
        for (unsigned w = 0; w < threads; ++w)
            pool.emplace_back([&] {
                for (;;) {
                    const auto index = next.fetch_add(1);
                    if (index >= count || cancel) break;
                    fn(index);
                    done.fetch_add(1);
                }
            });
        while (done.load() < count && !cancel) {
            std::this_thread::sleep_for(kPollInterval);
            tick(done.load());
        }
    }
    tick(done.load());
}

} // namespace

DuplicateScanResult runDuplicateScan(const DuplicateScanOptions& options, const std::atomic_bool& cancel,
                                     const DuplicateProgress& progress) {
    DuplicateScanResult result;
    QElapsedTimer clock;
    clock.start();
    QElapsedTimer throttle;
    throttle.start();
    const auto report = [&](const QString& phase, quint64 done, quint64 total, bool force = false) {
        if (progress && (force || throttle.elapsed() >= kProgressIntervalMs)) { progress(phase, done, total); throttle.restart(); }
    };
    const auto problem = [&](const QString& path, const QString& reason) {
        if (result.problems.size() < kMaxProblems) result.problems.append(QDir::toNativeSeparators(path) + QStringLiteral(" — ") + reason);
    };
    const auto& rules = options.rules;
    std::vector<QString> folders;
    std::vector<Candidate> candidates;
    std::vector<DirItem> items;
#ifdef Q_OS_WIN
    DWORD oldMode = 0;
    SetThreadErrorMode(SEM_FAILCRITICALERRORS, &oldMode);
#endif
    QStringList neverProject;
    for (const auto& folder : options.neverProjectFolders) neverProject << QDir::cleanPath(QDir::fromNativeSeparators(folder));
    // 1. List metadata. Excluded folders are never entered.
    for (const auto& rootInput : options.roots) {
        auto cleanRoot = QDir::cleanPath(QDir::fromNativeSeparators(rootInput));
        if (cleanRoot.size() == 2 && cleanRoot[1] == u':') cleanRoot += u'/';
        const bool useIds = hasStableFileIds(cleanRoot);
        const auto serial = volumeSerial(cleanRoot);
        if (options.protectedLocations.folder_reason(cleanRoot.toStdString())) {
            ++result.excluded[static_cast<std::size_t>(dupes::Reason::installed_program)];
            problem(cleanRoot, QStringLiteral("Windows or an installed program's folder: never checked for duplicates"));
            continue;
        }
        std::vector<Pending> stack{{cleanRoot, isDriveRoot(cleanRoot)}};
        while (!stack.empty() && !cancel) {
            const auto current = std::move(stack.back());
            stack.pop_back();
            report(QStringLiteral("Listing"), result.filesListed, 0);
            std::string reason;
            const auto listed = listDirectory(current.path, items, useIds, &reason);
            if (listed == ListResult::unreadable) {
                ++result.unreadableFolders;
                problem(current.path, QString::fromStdString(reason) + QStringLiteral(": not checked"));
                continue;
            }
            if (listed == ListResult::partial) {
                ++result.unreadableFolders;
                problem(current.path, QString::fromStdString(reason) + QStringLiteral(": partly checked"));
            }
            // A stray package.json in the home folder (left by `npm install` there) must not turn the
            // whole profile into one "code project": drive roots, Users and the profile never are.
            const bool canBeProject = !current.driveRoot && !neverProject.contains(QDir::cleanPath(current.path), Qt::CaseInsensitive);
            if (rules.code_projects && canBeProject && std::any_of(items.begin(), items.end(), [](const DirItem& item) {
                    return dupes::is_project_marker(item.name.toStdString(), item.directory);
                })) {
                ++result.excluded[static_cast<std::size_t>(dupes::Reason::code_project)];
                if (current.path == cleanRoot)
                    problem(current.path, QStringLiteral("The chosen folder is a code project; turn off the code project rule to include it"));
                continue;
            }
            const auto folderIndex = static_cast<std::uint32_t>(folders.size());
            folders.push_back(current.path);
            for (const auto& item : items) {
                if (item.directory) {
                    if (item.link || (item.cloud && item.recallOnOpen)) { ++result.linksSkipped; continue; }
                    const auto childPath = joinPath(current.path, item.name);
                    if (options.protectedLocations.folder_reason(QDir::fromNativeSeparators(childPath).toStdString())) {
                        ++result.excluded[static_cast<std::size_t>(dupes::Reason::installed_program)];
                        continue;
                    }
                    // Hidden folders in the profile (.cache, .local, .claude, .gemini, ...) are app and tool
                    // data, like AppData: their copies are what those apps expect, not waste.
                    if (rules.tool_data && item.name.startsWith(u'.') &&
                        options.neverProjectFolders.contains(QDir::cleanPath(QDir::fromNativeSeparators(current.path)), Qt::CaseInsensitive)) {
                        ++result.excluded[static_cast<std::size_t>(dupes::Reason::tool_data)];
                        continue;
                    }
                    const auto excluded = dupes::exclude_folder(item.name.toStdString(), current.driveRoot, rules);
                    if (excluded != dupes::Reason::none) { ++result.excluded[static_cast<std::size_t>(excluded)]; continue; }
                    stack.push_back({childPath, false});
                    continue;
                }
                if (current.driveRoot && protect::drive_root_system_file(item.name.toStdString())) {
                    ++result.excluded[static_cast<std::size_t>(dupes::Reason::installed_program)];
                    continue;
                }
                ++result.filesListed;
                if (item.link) { ++result.linksSkipped; continue; }
                // Cloud placeholders and offline files are never opened, so their content is never downloaded.
                if (item.cloud || item.offline || item.recallOnOpen) { ++result.placeholders; continue; }
                const auto excluded = dupes::exclude_file(item.name.toStdString(), item.size, rules);
                if (excluded != dupes::Reason::none) { ++result.excluded[static_cast<std::size_t>(excluded)]; continue; }
                if (dupes::is_program_file(item.name.toStdString()) &&
                    !dupes::is_disposable_path(QDir::fromNativeSeparators(joinPath(current.path, item.name)).toStdString())) {
                    ++result.excluded[static_cast<std::size_t>(dupes::Reason::program_file)];
                    continue;
                }
                candidates.push_back({folderIndex, item.name, item.size, item.modifiedMs, item.createdMs, item.fileId, serial, 0, {}});
            }
        }
    }
#ifdef Q_OS_WIN
    SetThreadErrorMode(oldMode, nullptr);
#endif
    result.candidates = candidates.size();
    report(QStringLiteral("Listing"), result.filesListed, 0, true);
    const auto pathOf = [&](const Candidate& c) { return joinPath(folders[c.folder], c.name); };

    // 2. Same size, then 3. collapse hard links (same volume and file ID are one file).
    std::vector<std::size_t> order(candidates.size());
    for (std::size_t i = 0; i < order.size(); ++i) order[i] = i;
    std::sort(order.begin(), order.end(), [&](auto a, auto b) { return candidates[a].size < candidates[b].size; });
    std::vector<std::vector<std::size_t>> sameSize;
    for (std::size_t start = 0; start < order.size();) {
        auto end = start + 1;
        while (end < order.size() && candidates[order[end]].size == candidates[order[start]].size) ++end;
        if (end - start > 1) {
            std::map<std::pair<quint32, quint64>, std::size_t> seen;
            std::vector<std::size_t> group;
            for (auto i = start; i < end; ++i) {
                auto& c = candidates[order[i]];
                if (c.fileId) {
                    const auto [it, inserted] = seen.emplace(std::make_pair(c.serial, c.fileId), order[i]);
                    if (!inserted) { ++candidates[it->second].links; ++result.hardLinkNames; continue; }
                }
                group.push_back(order[i]);
            }
            if (group.size() > 1) sameSize.push_back(std::move(group));
        }
        start = end;
    }

    SystemProfile profile = detectSystemProfile(options.roots.isEmpty() ? QString() : options.roots.first());
    result.workers = plan_resources(profile, WorkPriority::foreground, {options.maxWorkers}).hash_workers;
    std::atomic<quint64> failed{0}, changed{0};
    std::vector<QString> failures(candidates.size());
    const auto hashStep = [&](const std::vector<std::size_t>& tasks, bool edges, const QString& phase) {
        parallelFor(tasks.size(), result.workers, cancel, [&](quint64 done) { report(phase, done, tasks.size()); }, [&](std::size_t t) {
            auto& c = candidates[tasks[t]];
            const auto hash = hashContent(pathOf(c), c.size, c.fileId, edges, cancel);
            if (hash.state == ContentHash::State::complete) { c.key = hash.sha256; return; }
            c.key.clear();
            if (hash.state == ContentHash::State::changed) changed.fetch_add(1);
            else if (hash.state == ContentHash::State::failed) failed.fetch_add(1);
            failures[tasks[t]] = hash.reason;
        });
    };

    // 4. Quick check: the first and last 64 KiB of larger files.
    std::vector<std::size_t> quick;
    for (const auto& group : sameSize)
        if (candidates[group.front()].size > 2 * kEdgeBytes) quick.insert(quick.end(), group.begin(), group.end());
    if (!cancel) hashStep(quick, true, QStringLiteral("Quick check"));
    result.quickChecked = quick.size();
    std::vector<std::vector<std::size_t>> survivors;
    for (const auto& group : sameSize) {
        if (candidates[group.front()].size <= 2 * kEdgeBytes) { survivors.push_back(group); continue; }
        QHash<QString, std::vector<std::size_t>> byKey;
        for (const auto index : group)
            if (!candidates[index].key.isEmpty()) byKey[candidates[index].key].push_back(index);
        for (auto& subgroup : byKey)
            if (subgroup.size() > 1) survivors.push_back(std::move(subgroup));
    }

    // 5. Full SHA-256, reusing a cached hash when the file ID, size and times still match.
    CacheDb cache(options.database);
    std::vector<std::size_t> full;
    for (const auto& group : survivors) {
        for (const auto index : group) {
            auto& c = candidates[index];
            c.key.clear();
            const auto identity = identityOf(c);
            if (options.reuseHashes && cache.ready() && !identity.isEmpty()) {
                c.key = cache.find(identity, c);
                if (!c.key.isEmpty()) { ++result.reused; continue; }
            }
            full.push_back(index);
        }
    }
    if (!cancel) hashStep(full, false, QStringLiteral("Full check"));
    for (const auto index : full) {
        const auto& c = candidates[index];
        if (c.key.isEmpty()) continue;
        ++result.hashed;
        const auto identity = identityOf(c);
        if (cache.ready() && !identity.isEmpty()) cache.save(identity, c);
    }
    for (std::size_t i = 0; i < failures.size(); ++i)
        if (!failures[i].isEmpty()) problem(pathOf(candidates[i]), failures[i]);
    result.hashFailed = failed.load();
    result.changed = changed.load();

    // Group by content.
    const auto open = cache.openFindings();
    for (const auto& group : survivors) {
        QHash<QString, std::vector<std::size_t>> bySha;
        for (const auto index : group)
            if (!candidates[index].key.isEmpty()) bySha[candidates[index].key].push_back(index);
        for (auto it = bySha.cbegin(); it != bySha.cend(); ++it) {
            if (it->size() < 2) continue;
            DuplicateGroupInfo info;
            info.sha256 = it.key();
            info.size = candidates[it->front()].size;
            info.openFinding = open.contains(info.sha256);
            for (const auto index : *it) {
                const auto& c = candidates[index];
                const auto native = QDir::toNativeSeparators(pathOf(c));
                const auto text = native.toStdString();
                info.copies.append({native, c.modifiedMs, c.createdMs, dupes::is_protected_path(text), dupes::is_disposable_path(text), c.links});
            }
            result.groups.append(std::move(info));
        }
    }
    std::sort(result.groups.begin(), result.groups.end(), [](const DuplicateGroupInfo& a, const DuplicateGroupInfo& b) {
        const auto wa = dupes::wasted_bytes(a.size, static_cast<std::size_t>(a.copies.size()));
        const auto wb = dupes::wasted_bytes(b.size, static_cast<std::size_t>(b.copies.size()));
        return wa != wb ? wa > wb : a.sha256 < b.sha256;
    });
    result.cancelled = cancel;
    result.elapsedMs = clock.elapsed();
    return result;
}

} // namespace zeroday
