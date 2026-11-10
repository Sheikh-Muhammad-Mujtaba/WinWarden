#pragma once
#include "core/package_rules.hpp"
#include <QList>
#include <QString>
#include <QStringList>
#include <atomic>
#include <functional>

// Malicious / obfuscated package scanner (PLAN.md section 10). Statically reads installed
// packages (npm node_modules, Python site-packages, editor extensions) and project
// manifests. Files are read only within size caps, through reparse-safe handles; nothing
// is executed, required, imported, installed or contacted, and nothing is changed.
namespace zeroday {

struct PackageScanOptions {
    QStringList roots;  // folders or drive roots, already validated as local
    bool npm = true;
    bool python = true;
    bool editors = true;
    pkg::IocList iocs;
    int maxPackages = 20000;           // flagged packages listed; more are counted
    int maxFilesPerPackage = 300;      // source files read per package
    int maxListedPerPackage = 6000;    // files listed per package (more are counted as not read)
    quint64 maxFileBytes = 1024ULL * 1024ULL;
    quint64 maxPackageBytes = 12ULL * 1024ULL * 1024ULL;
    quint64 maxTotalBytes = 2048ULL * 1024ULL * 1024ULL;
};

struct PackageSignal {
    QString rule, strength, file, excerpt, detail, description;
    quint64 offset = 0;
};

// A file that carries signals (or the manifest of an IOC match): what a finding attaches to.
struct PackageFileHit {
    QString path;        // absolute, native separators
    QString relative;    // inside the package, forward slashes
    quint64 size = 0;
    QString sha256;      // of the bytes that were analysed
    QList<int> signalIndexes;
    QString findingId;   // set when persisted
};

struct PackageInfo {
    QString path;   // the package folder (or file), native separators
    QString name, version, owner;  // owner: the project or environment that holds it
    pkg::Ecosystem ecosystem = pkg::Ecosystem::npm;
    bool project = false;  // a project's own manifest, not an installed package
    QStringList installScripts;
    QList<PackageSignal> signalList;
    QList<PackageFileHit> files;
    pkg::Verdict verdict = pkg::Verdict::none;
    pkg::Severity severity = pkg::Severity::none;
    QString rule, summary;
    bool iocMatch = false;
    QString iocReference, iocNote;
    quint64 filesListed = 0, filesScanned = 0, bytesRead = 0;
    quint64 skippedOversized = 0, skippedUnreadable = 0, skippedCloud = 0, skippedLimit = 0, linksSkipped = 0;
    bool partial = false;
    QStringList findingIds;
};

struct PackageScanResult {
    QList<PackageInfo> packages;      // packages with at least one signal, worst first
    quint64 notListed = 0;            // flagged beyond maxPackages
    quint64 npmPackages = 0, pythonPackages = 0, editorExtensions = 0, projectsChecked = 0;
    quint64 installScriptPackages = 0;
    quint64 filesScanned = 0, bytesRead = 0;
    quint64 skippedOversized = 0, skippedUnreadable = 0, skippedCloud = 0, skippedLimit = 0;
    quint64 partialPackages = 0;
    quint64 foldersSearched = 0, unreadableFolders = 0, linksSkipped = 0, excludedFolders = 0;
    bool totalLimitHit = false;
    QStringList problems;
    int iocEntries = 0;
    QString iocAsOf, iocSource, iocLicense, iocError;
    bool iocSynthetic = true;
    bool npm = true, python = true, editors = true;
    bool cancelled = false;
    qint64 nowSecs = 0;
    qint64 elapsedMs = 0;
    [[nodiscard]] quint64 packagesScanned() const { return npmPackages + pythonPackages + editorExtensions; }
};

using PackageProgress = std::function<void(quint64 foldersSearched, quint64 packagesScanned, quint64 flagged)>;

// Read-only scan on the caller's thread. Junctions, symbolic links and cloud-only files are
// never followed or downloaded.
PackageScanResult runPackageScan(const PackageScanOptions& options, const std::atomic_bool& cancel,
                                 const PackageProgress& progress = {});

// Loads the bundled (or a given) offline IOC list. `error` is set when the file is missing or malformed.
pkg::IocList loadPackageIocs(const QString& path = QStringLiteral(":/indicators/package_iocs.txt"));

} // namespace zeroday
