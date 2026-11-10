#include "app/package_scan.hpp"
#include "core/dependency_folders.hpp"
#include "platform/bounded_read.hpp"
#include "platform/dir_listing.hpp"

#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <algorithm>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#ifdef Q_OS_WIN
#define NOMINMAX
#include <windows.h>
#endif

namespace zeroday {
namespace {

constexpr int kMaxProblems = 500;
constexpr qint64 kProgressIntervalMs = 200;
constexpr int kMaxNestedDepth = 6;
constexpr int kMaxFindingFilesPerPackage = 10;
constexpr qint64 kMaxManifestBytes = 1024 * 1024;

QString fromStd(const std::string& text) { return QString::fromUtf8(text.data(), static_cast<qsizetype>(text.size())); }
std::string toStd(const QString& text) { return text.toStdString(); }
std::string_view view(const QByteArray& bytes) { return {bytes.constData(), static_cast<std::size_t>(bytes.size())}; }
QString native(const QString& path) { return QDir::toNativeSeparators(path); }

bool isDriveRoot(const QString& path) { return path.size() == 3 && path[1] == u':' && path[2] == u'/'; }

bool isEditorHome(const QString& name) {
    static const QStringList homes = {QStringLiteral(".vscode"), QStringLiteral(".vscode-insiders"), QStringLiteral(".vscode-oss"),
                                      QStringLiteral(".vscode-server"), QStringLiteral(".cursor"), QStringLiteral(".windsurf")};
    for (const auto& home : homes) if (name.compare(home, Qt::CaseInsensitive) == 0) return true;
    return false;
}

// "publisher.name-1.2.3" or "publisher.name-1.2.3-win32-x64" -> name, version.
void splitExtensionFolder(const QString& folder, QString& name, QString& version) {
    for (qsizetype i = 1; i + 1 < folder.size(); ++i) {
        if (folder[i] == u'-' && folder[i + 1].isDigit()) { name = folder.left(i).toLower(); version = folder.mid(i + 1); return; }
    }
    name = folder.toLower();
    version.clear();
}

// "name-1.2.3.dist-info" -> name, version.
void splitDistInfo(const QString& folder, QString& name, QString& version) {
    auto stem = folder;
    stem.chop(10);  // ".dist-info"
    const auto dash = stem.lastIndexOf(u'-');
    if (dash > 0) { name = stem.left(dash); version = stem.mid(dash + 1); }
    else { name = stem; version.clear(); }
}

QString normaliseDist(QString name) {
    name = name.toLower();
    name.replace(u'_', u'-');
    return name;
}

struct FileEntry {
    QString path, relative;
    DirItem item;
};

class Scanner {
public:
    Scanner(const PackageScanOptions& options, const std::atomic_bool& cancel, const PackageProgress& progress, PackageScanResult& result)
        : options_(options), cancel_(cancel), progress_(progress), result_(result) {
        throttle_.start();
    }

    void searchRoot(const QString& rootInput) {
        auto root = QDir::cleanPath(QDir::fromNativeSeparators(rootInput));
        if (root.size() == 2 && root[1] == u':') root += u'/';
        const QFileInfo rootInfo(root);
        const auto name = rootInfo.fileName();
        const auto parentName = QFileInfo(rootInfo.absolutePath()).fileName();
        if (!isDriveRoot(root)) {
            if (options_.npm && deps::match_folder(name.toStdString(), false) == deps::Kind::node_modules) { scanNodeModules(root, rootInfo.absolutePath(), 0); return; }
            if (options_.python && name.compare(QStringLiteral("site-packages"), Qt::CaseInsensitive) == 0) { scanSitePackages(root); return; }
            if (options_.editors && name.compare(QStringLiteral("extensions"), Qt::CaseInsensitive) == 0 && isEditorHome(parentName)) { scanExtensions(root); return; }
        }
        std::vector<std::pair<QString, bool>> stack{{root, isDriveRoot(root)}};
        std::vector<DirItem> items;
        while (!stack.empty()) {
            if (stopped()) return;
            const auto [current, atRoot] = std::move(stack.back());
            stack.pop_back();
            ++result_.foldersSearched;
            report();
            std::string reason;
            const auto listed = listDirectory(current, items, false, &reason);
            if (listed == ListResult::unreadable) {
                ++result_.unreadableFolders;
                problem(current, QString::fromStdString(reason) + QStringLiteral(": not searched"));
                continue;
            }
            if (listed == ListResult::partial) {
                ++result_.unreadableFolders;
                problem(current, QString::fromStdString(reason) + QStringLiteral(": partly searched"));
            }
            const auto currentName = QFileInfo(current).fileName();
            // A project folder: only its own install scripts are checked, not its source.
            if (options_.npm) {
                for (const auto& item : items) {
                    if (!item.directory && !item.link && item.name.compare(QStringLiteral("package.json"), Qt::CaseInsensitive) == 0) {
                        analyzePackage(current, pkg::Ecosystem::npm, current, QFileInfo(current).fileName(), {}, true);
                        break;
                    }
                }
            }
            for (const auto& item : items) {
                if (!item.directory) continue;
                if (item.link || (item.cloud && item.recallOnOpen)) { ++result_.linksSkipped; continue; }
                const auto child = joinPath(current, item.name);
                if (options_.npm && deps::match_folder(item.name.toStdString(), false) == deps::Kind::node_modules) { scanNodeModules(child, current, 0); if (stopped()) return; continue; }
                if (options_.python && item.name.compare(QStringLiteral("site-packages"), Qt::CaseInsensitive) == 0) { scanSitePackages(child); if (stopped()) return; continue; }
                if (options_.editors && item.name.compare(QStringLiteral("extensions"), Qt::CaseInsensitive) == 0 && isEditorHome(currentName)) { scanExtensions(child); if (stopped()) return; continue; }
                if (deps::skip_during_discovery(item.name.toStdString(), atRoot)) { ++result_.excludedFolders; continue; }
                stack.emplace_back(child, false);
            }
        }
    }

private:
    bool stopped() {
        if (cancel_) result_.cancelled = true;
        return result_.cancelled;
    }

    void report(bool force = false) {
        if (progress_ && (force || throttle_.elapsed() >= kProgressIntervalMs)) {
            progress_(result_.foldersSearched, result_.packagesScanned(), static_cast<quint64>(result_.packages.size()));
            throttle_.restart();
        }
    }

    void problem(const QString& path, const QString& reason) {
        if (result_.problems.size() < kMaxProblems) result_.problems.append(native(path) + QStringLiteral(" — ") + reason);
    }

    // ---- Locations ---------------------------------------------------------------------------

    void scanNodeModules(const QString& folder, const QString& owner, int depth) {
        if (stopped()) return;
        ++result_.foldersSearched;
        std::vector<DirItem> items;
        std::string reason;
        const auto listed = listDirectory(folder, items, false, &reason);
        if (listed != ListResult::ok) { ++result_.unreadableFolders; problem(folder, QString::fromStdString(reason) + (listed == ListResult::unreadable ? QStringLiteral(": not scanned") : QStringLiteral(": partly scanned"))); }
        if (listed == ListResult::unreadable) return;
        for (const auto& item : items) {
            if (stopped()) return;
            if (!item.directory) continue;
            if (item.link || (item.cloud && item.recallOnOpen)) { ++result_.linksSkipped; continue; }
            const auto path = joinPath(folder, item.name);
            if (item.name == QStringLiteral(".pnpm")) { scanPnpmStore(path, owner, depth); continue; }
            if (item.name.startsWith(u'.')) continue;  // .bin, .cache and similar are not packages
            if (item.name.startsWith(u'@')) { scanScope(path, owner, depth); continue; }
            analyzePackage(path, pkg::Ecosystem::npm, owner, item.name, {}, false, depth);
        }
    }

    void scanScope(const QString& scope, const QString& owner, int depth) {
        std::vector<DirItem> items;
        std::string reason;
        const auto listed = listDirectory(scope, items, false, &reason);
        if (listed != ListResult::ok) { ++result_.unreadableFolders; problem(scope, QString::fromStdString(reason)); }
        if (listed == ListResult::unreadable) return;
        const auto scopeName = QFileInfo(scope).fileName();
        for (const auto& item : items) {
            if (stopped()) return;
            if (!item.directory) continue;
            if (item.link || (item.cloud && item.recallOnOpen)) { ++result_.linksSkipped; continue; }
            analyzePackage(joinPath(scope, item.name), pkg::Ecosystem::npm, owner, scopeName + u'/' + item.name, {}, false, depth);
        }
    }

    // node_modules/.pnpm/<name@version_hash>/node_modules/<name>: the real folders pnpm links to.
    void scanPnpmStore(const QString& store, const QString& owner, int depth) {
        std::vector<DirItem> entries;
        std::string reason;
        if (listDirectory(store, entries, false, &reason) == ListResult::unreadable) { ++result_.unreadableFolders; problem(store, QString::fromStdString(reason) + QStringLiteral(": not scanned")); return; }
        for (const auto& entry : entries) {
            if (stopped()) return;
            if (!entry.directory || entry.link || entry.name.startsWith(u'.') || entry.name == QStringLiteral("node_modules")) continue;
            const auto inner = joinPath(joinPath(store, entry.name), QStringLiteral("node_modules"));
            std::vector<DirItem> packages;
            if (listDirectory(inner, packages, false, &reason) == ListResult::unreadable) continue;
            for (const auto& package : packages) {
                if (!package.directory || package.link || package.name.startsWith(u'.')) continue;
                const auto path = joinPath(inner, package.name);
                if (package.name.startsWith(u'@')) scanScope(path, owner, depth);
                else analyzePackage(path, pkg::Ecosystem::npm, owner, package.name, {}, false, depth);
            }
        }
    }

    void scanSitePackages(const QString& folder) {
        if (stopped()) return;
        ++result_.foldersSearched;
        std::vector<DirItem> items;
        std::string reason;
        const auto listed = listDirectory(folder, items, false, &reason);
        if (listed != ListResult::ok) { ++result_.unreadableFolders; problem(folder, QString::fromStdString(reason) + (listed == ListResult::unreadable ? QStringLiteral(": not scanned") : QStringLiteral(": partly scanned"))); }
        if (listed == ListResult::unreadable) return;
        // Installed distribution names and versions from the *.dist-info folder names.
        QHash<QString, QString> versions;
        for (const auto& item : items) {
            if (!item.directory || item.link || !item.name.endsWith(QStringLiteral(".dist-info"), Qt::CaseInsensitive)) continue;
            QString name, version;
            splitDistInfo(item.name, name, version);
            versions.insert(normaliseDist(name), version);
            if (const auto* entry = options_.iocs.match(pkg::Ecosystem::python, toStd(name), toStd(version))) analyzeDistInfoIoc(joinPath(folder, item.name), name, version, *entry, folder);
        }
        for (const auto& item : items) {
            if (stopped()) return;
            const auto path = joinPath(folder, item.name);
            if (item.directory) {
                if (item.link || (item.cloud && item.recallOnOpen)) { ++result_.linksSkipped; continue; }
                const auto lowerName = item.name.toLower();
                if (lowerName.endsWith(QStringLiteral(".dist-info")) || lowerName.endsWith(QStringLiteral(".egg-info")) || lowerName == QStringLiteral("__pycache__") || lowerName == QStringLiteral("bin")) continue;
                analyzePackage(path, pkg::Ecosystem::python, folder, item.name, versions.value(normaliseDist(item.name)), false);
            } else if (!item.link && (item.name.endsWith(QStringLiteral(".pth"), Qt::CaseInsensitive) || item.name.endsWith(QStringLiteral(".py"), Qt::CaseInsensitive))) {
                analyzeLooseFile(path, item, folder);
            }
        }
    }

    void scanExtensions(const QString& folder) {
        if (stopped()) return;
        ++result_.foldersSearched;
        std::vector<DirItem> items;
        std::string reason;
        const auto listed = listDirectory(folder, items, false, &reason);
        if (listed != ListResult::ok) { ++result_.unreadableFolders; problem(folder, QString::fromStdString(reason)); }
        if (listed == ListResult::unreadable) return;
        for (const auto& item : items) {
            if (stopped()) return;
            if (!item.directory) continue;
            if (item.link || (item.cloud && item.recallOnOpen)) { ++result_.linksSkipped; continue; }
            QString name, version;
            splitExtensionFolder(item.name, name, version);
            analyzePackage(joinPath(folder, item.name), pkg::Ecosystem::editor_extension, folder, name, version, false);
        }
    }

    // ---- One package -----------------------------------------------------------------------------

    void addSignals(PackageInfo& info, const std::vector<pkg::Signal>& found) {
        for (const auto& s : found) {
            PackageSignal out;
            out.rule = fromStd(s.rule);
            out.strength = fromStd(std::string(pkg::strength_name(s.strength)));
            out.file = fromStd(s.file);
            out.excerpt = fromStd(s.excerpt);
            out.detail = fromStd(s.detail);
            out.description = fromStd(std::string(pkg::rule_description(s.rule)));
            out.offset = s.offset;
            info.signalList.append(std::move(out));
        }
    }

    // Records the file a signal came from (with the hash of the analysed bytes) once per file.
    void noteFile(PackageInfo& info, const QString& path, const QString& relative, quint64 size, const QByteArray& data, int firstSignal, int lastSignal) {
        PackageFileHit* hit = nullptr;
        for (auto& existing : info.files) if (existing.relative == relative) hit = &existing;
        if (!hit) {
            PackageFileHit created;
            created.path = native(path);
            created.relative = relative;
            created.size = size;
            created.sha256 = QString::fromLatin1(QCryptographicHash::hash(data, QCryptographicHash::Sha256).toHex());
            info.files.append(std::move(created));
            hit = &info.files.last();
        }
        for (int i = firstSignal; i < lastSignal; ++i) hit->signalIndexes.append(i);
    }

    void finish(PackageInfo& info, const std::vector<pkg::Signal>& all) {
        const auto assessment = pkg::assess(all, info.iocMatch);
        info.verdict = assessment.verdict;
        info.severity = assessment.severity;
        info.rule = fromStd(assessment.rule);
        info.summary = fromStd(assessment.summary);
        // Files that carry a medium or strong signal (or the IOC manifest) become findings; weak-only files do not.
        QList<PackageFileHit> keep;
        for (auto& hit : info.files) {
            bool relevant = info.iocMatch && hit.relative == QStringLiteral("package.json");
            if (info.iocMatch && info.ecosystem == pkg::Ecosystem::python) relevant = true;
            for (const int index : hit.signalIndexes) if (info.signalList.at(index).strength != QStringLiteral("weak")) relevant = true;
            if (relevant && keep.size() < kMaxFindingFilesPerPackage) keep.append(hit);
        }
        info.files = keep;
        if (info.partial) ++result_.partialPackages;
        result_.filesScanned += info.filesScanned;
        result_.bytesRead += info.bytesRead;
        result_.skippedOversized += info.skippedOversized;
        result_.skippedUnreadable += info.skippedUnreadable;
        result_.skippedCloud += info.skippedCloud;
        result_.skippedLimit += info.skippedLimit;
        result_.linksSkipped += info.linksSkipped;
        if (!info.installScripts.isEmpty()) ++result_.installScriptPackages;
        if (info.severity == pkg::Severity::none) return;
        if (result_.packages.size() >= options_.maxPackages) { ++result_.notListed; return; }
        result_.packages.append(std::move(info));
    }

    void count(pkg::Ecosystem ecosystem, bool project) {
        if (project) ++result_.projectsChecked;
        else if (ecosystem == pkg::Ecosystem::npm) ++result_.npmPackages;
        else if (ecosystem == pkg::Ecosystem::python) ++result_.pythonPackages;
        else ++result_.editorExtensions;
        report();
    }

    // `projectOnly`: a project folder, where only package.json and the files its install scripts run are read.
    void analyzePackage(const QString& dir, pkg::Ecosystem ecosystem, const QString& owner, const QString& hintName, const QString& hintVersion,
                        bool projectOnly, int depth = 0) {
        if (stopped()) return;
        count(ecosystem, projectOnly);
        PackageInfo info;
        info.path = native(dir);
        info.owner = native(owner);
        info.ecosystem = ecosystem;
        info.project = projectOnly;
        info.name = hintName;
        info.version = hintVersion;
        std::vector<pkg::Signal> all;

        // List the package (not following links); nested node_modules are separate packages.
        std::vector<FileEntry> files;
        std::vector<QString> nested;
        {
            std::vector<std::pair<QString, QString>> stack{{dir, QString()}};
            std::vector<DirItem> items;
            while (!stack.empty()) {
                const auto [current, rel] = std::move(stack.back());
                stack.pop_back();
                std::string reason;
                const auto listed = listDirectory(current, items, false, &reason);
                if (listed != ListResult::ok) {
                    ++result_.unreadableFolders;
                    info.partial = true;
                    problem(current, QString::fromStdString(reason) + (listed == ListResult::unreadable ? QStringLiteral(": not scanned") : QStringLiteral(": partly scanned")));
                    if (listed == ListResult::unreadable) continue;
                }
                for (const auto& item : items) {
                    const auto itemRel = rel.isEmpty() ? item.name : rel + u'/' + item.name;
                    if (item.directory) {
                        if (item.link || (item.cloud && item.recallOnOpen)) { ++info.linksSkipped; continue; }
                        if (projectOnly) continue;
                        if (item.name == QStringLiteral("node_modules")) { if (options_.npm && depth < kMaxNestedDepth) nested.push_back(joinPath(current, item.name)); continue; }
                        if (item.name == QStringLiteral(".git") || item.name == QStringLiteral("__pycache__")) continue;
                        stack.emplace_back(joinPath(current, item.name), itemRel);
                        continue;
                    }
                    if (item.link) { ++info.linksSkipped; continue; }
                    ++info.filesListed;
                    if (static_cast<int>(files.size()) >= options_.maxListedPerPackage) { info.partial = true; ++info.skippedLimit; continue; }
                    files.push_back({joinPath(current, item.name), itemRel, item});
                }
                if (projectOnly) break;
            }
        }

        // Manifest: name, version and install-time scripts.
        std::set<std::string> installTargets;
        const FileEntry* manifestFile = nullptr;
        for (const auto& file : files) if (file.relative == QStringLiteral("package.json")) manifestFile = &file;
        if (manifestFile && ecosystem != pkg::Ecosystem::python) {
            const auto read = readBounded(manifestFile->path, manifestFile->item.size, kMaxManifestBytes);
            if (read.state == BoundedRead::State::ok) {
                const auto manifest = pkg::parse_package_json(view(read.data));
                if (!manifest.name.empty() && ecosystem == pkg::Ecosystem::npm) info.name = fromStd(manifest.name);
                if (!manifest.version.empty() && ecosystem != pkg::Ecosystem::python) info.version = fromStd(manifest.version);
                ++info.filesScanned;
                info.bytesRead += static_cast<quint64>(read.data.size());
                for (const auto& [script, command] : manifest.install_scripts) {
                    info.installScripts << fromStd(script + ": " + command.substr(0, 160));
                    const auto before = static_cast<int>(info.signalList.size());
                    auto found = pkg::scan_install_command(script, command, "package.json");
                    addSignals(info, found);
                    all.insert(all.end(), found.begin(), found.end());
                    if (static_cast<int>(info.signalList.size()) > before)
                        noteFile(info, manifestFile->path, QStringLiteral("package.json"), manifestFile->item.size, read.data, before, static_cast<int>(info.signalList.size()));
                    if (const auto target = pkg::install_script_target(command)) installTargets.insert(*target);
                }
            } else {
                ++info.skippedUnreadable;
                info.partial = true;
            }
        }
        if (ecosystem == pkg::Ecosystem::python) installTargets.insert("setup.py");

        // Offline IOC list: exact name and version only.
        if (const auto* entry = options_.iocs.match(ecosystem, toStd(info.name), toStd(info.version))) {
            info.iocMatch = true;
            info.iocReference = fromStd(entry->reference);
            info.iocNote = fromStd(entry->note);
            if (manifestFile && info.files.isEmpty()) {
                const auto read = readBounded(manifestFile->path, manifestFile->item.size, kMaxManifestBytes);
                if (read.state == BoundedRead::State::ok) noteFile(info, manifestFile->path, QStringLiteral("package.json"), manifestFile->item.size, read.data, 0, 0);
            }
        }

        // Source files: install-time targets first, then by path, within the file and byte caps.
        std::vector<const FileEntry*> candidates;
        for (const auto& file : files) {
            if (&file == manifestFile) continue;
            if (projectOnly) {
                if (!installTargets.count(toStd(file.relative.toLower())) && !installTargets.count(toStd(file.relative))) continue;
            } else if (!pkg::is_scannable(toStd(file.relative))) continue;
            candidates.push_back(&file);
        }
        // A project install target inside a sub-folder is not in the top-level listing; read it directly.
        std::vector<FileEntry> extra;
        if (projectOnly) {
            for (const auto& target : installTargets) {
                const auto rel = fromStd(target);
                if (!rel.contains(u'/')) continue;
                const auto abs = joinPath(dir, rel.left(rel.lastIndexOf(u'/')));
                std::vector<DirItem> items;
                std::string reason;
                if (listDirectory(abs, items, false, &reason) == ListResult::unreadable) continue;
                for (const auto& item : items)
                    if (!item.directory && !item.link && item.name == rel.mid(rel.lastIndexOf(u'/') + 1)) extra.push_back({joinPath(abs, item.name), rel, item});
            }
            for (const auto& file : extra) candidates.push_back(&file);
        }
        std::stable_sort(candidates.begin(), candidates.end(), [&](const FileEntry* a, const FileEntry* b) {
            const bool ta = installTargets.count(toStd(a->relative)) > 0, tb = installTargets.count(toStd(b->relative)) > 0;
            if (ta != tb) return ta;
            return a->relative < b->relative;
        });
        int read = 0;
        quint64 packageBytes = 0;
        for (const auto* file : candidates) {
            if (stopped()) { info.partial = true; break; }
            if (file->item.cloud || file->item.offline || file->item.recallOnOpen) { ++info.skippedCloud; continue; }
            if (file->item.size > options_.maxFileBytes) { ++info.skippedOversized; info.partial = true; continue; }
            if (read >= options_.maxFilesPerPackage || packageBytes + file->item.size > options_.maxPackageBytes || result_.bytesRead + info.bytesRead + file->item.size > options_.maxTotalBytes) {
                ++info.skippedLimit;
                info.partial = true;
                if (result_.bytesRead + info.bytesRead + file->item.size > options_.maxTotalBytes) result_.totalLimitHit = true;
                continue;
            }
            const auto content = readBounded(file->path, file->item.size, options_.maxFileBytes);
            if (content.state != BoundedRead::State::ok) {
                ++info.skippedUnreadable;
                info.partial = true;
                if (content.state != BoundedRead::State::too_large) problem(file->path, content.reason);
                continue;
            }
            ++read;
            ++info.filesScanned;
            packageBytes += static_cast<quint64>(content.data.size());
            info.bytesRead += static_cast<quint64>(content.data.size());
            const bool installTime = installTargets.count(toStd(file->relative)) > 0;
            auto found = pkg::scan_text(toStd(file->relative), view(content.data), installTime);
            if (found.empty()) continue;
            const auto before = static_cast<int>(info.signalList.size());
            addSignals(info, found);
            all.insert(all.end(), found.begin(), found.end());
            noteFile(info, file->path, file->relative, file->item.size, content.data, before, static_cast<int>(info.signalList.size()));
        }

        if (!projectOnly)
            if (const auto similar = pkg::typosquat_of(ecosystem, toStd(info.name))) {
                pkg::Signal s{std::string(pkg::rule::typosquat), pkg::Strength::weak, "", 0, toStd(info.name),
                              "The name \"" + toStd(info.name) + "\" is one edit away from the popular package \"" + *similar + "\""};
                addSignals(info, {s});
                all.push_back(s);
            }
        finish(info, all);
        // Nested node_modules hold their own packages, owned by this package's project.
        for (const auto& folder : nested) { scanNodeModules(folder, owner, depth + 1); if (stopped()) return; }
    }

    void analyzeLooseFile(const QString& path, const DirItem& item, const QString& owner) {
        count(pkg::Ecosystem::python, false);
        PackageInfo info;
        info.path = native(path);
        info.owner = native(owner);
        info.ecosystem = pkg::Ecosystem::python;
        info.name = QFileInfo(path).completeBaseName();
        ++info.filesListed;
        std::vector<pkg::Signal> all;
        if (item.cloud || item.offline || item.recallOnOpen) { ++info.skippedCloud; finish(info, all); return; }
        if (item.size > options_.maxFileBytes) { ++info.skippedOversized; info.partial = true; finish(info, all); return; }
        const auto content = readBounded(path, item.size, options_.maxFileBytes);
        if (content.state != BoundedRead::State::ok) { ++info.skippedUnreadable; info.partial = true; problem(path, content.reason); finish(info, all); return; }
        ++info.filesScanned;
        info.bytesRead += static_cast<quint64>(content.data.size());
        auto found = pkg::scan_text(toStd(item.name), view(content.data), false);
        if (!found.empty()) {
            addSignals(info, found);
            all.insert(all.end(), found.begin(), found.end());
            noteFile(info, path, item.name, item.size, content.data, 0, static_cast<int>(info.signalList.size()));
        }
        finish(info, all);
    }

    // An installed distribution whose name and version match the IOC list: the finding attaches to its METADATA file.
    void analyzeDistInfoIoc(const QString& dist, const QString& name, const QString& version, const pkg::IocEntry& entry, const QString& owner) {
        PackageInfo info;
        info.path = native(dist);
        info.owner = native(owner);
        info.ecosystem = pkg::Ecosystem::python;
        info.name = normaliseDist(name);
        info.version = version;
        info.iocMatch = true;
        info.iocReference = fromStd(entry.reference);
        info.iocNote = fromStd(entry.note);
        std::vector<DirItem> items;
        std::string reason;
        if (listDirectory(dist, items, false, &reason) != ListResult::unreadable) {
            for (const auto& item : items) {
                if (item.directory || item.link || item.name != QStringLiteral("METADATA") || item.size > kMaxManifestBytes) continue;
                const auto content = readBounded(joinPath(dist, item.name), item.size, kMaxManifestBytes);
                if (content.state == BoundedRead::State::ok) noteFile(info, joinPath(dist, item.name), item.name, item.size, content.data, 0, 0);
            }
        }
        finish(info, {});
    }

    const PackageScanOptions& options_;
    const std::atomic_bool& cancel_;
    const PackageProgress& progress_;
    PackageScanResult& result_;
    QElapsedTimer throttle_;
};

int severityRank(pkg::Severity severity) { return static_cast<int>(severity); }

} // namespace

pkg::IocList loadPackageIocs(const QString& path) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        pkg::IocList list;
        list.error = "The offline package list could not be opened";
        return list;
    }
    const auto bytes = file.readAll();
    return pkg::parse_ioc_list(std::string_view(bytes.constData(), static_cast<std::size_t>(bytes.size())));
}

PackageScanResult runPackageScan(const PackageScanOptions& options, const std::atomic_bool& cancel, const PackageProgress& progress) {
    PackageScanResult result;
    result.npm = options.npm;
    result.python = options.python;
    result.editors = options.editors;
    result.nowSecs = QDateTime::currentSecsSinceEpoch();
    result.iocEntries = static_cast<int>(options.iocs.entries.size());
    result.iocAsOf = fromStd(options.iocs.as_of);
    result.iocSource = fromStd(options.iocs.source);
    result.iocLicense = fromStd(options.iocs.license);
    result.iocSynthetic = options.iocs.synthetic;
    result.iocError = fromStd(options.iocs.error);
    QElapsedTimer clock;
    clock.start();
#ifdef Q_OS_WIN
    DWORD oldMode = 0;
    SetThreadErrorMode(SEM_FAILCRITICALERRORS, &oldMode);
#endif
    Scanner scanner(options, cancel, progress, result);
    for (const auto& root : options.roots) {
        if (cancel) { result.cancelled = true; break; }
        scanner.searchRoot(root);
        if (result.cancelled) break;
    }
#ifdef Q_OS_WIN
    SetThreadErrorMode(oldMode, nullptr);
#endif
    std::stable_sort(result.packages.begin(), result.packages.end(), [](const PackageInfo& a, const PackageInfo& b) {
        if (a.severity != b.severity) return severityRank(a.severity) > severityRank(b.severity);
        return a.name.compare(b.name, Qt::CaseInsensitive) < 0;
    });
    result.elapsedMs = clock.elapsed();
    return result;
}

} // namespace zeroday
