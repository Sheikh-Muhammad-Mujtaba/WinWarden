#include "app/package_controller.hpp"
#include "app/package_findings.hpp"
#include "platform/explorer.hpp"
#include "platform/local_paths.hpp"

#include <QDir>
#include <QFileInfo>
#include <algorithm>
#include <utility>

namespace zeroday {
namespace {

constexpr qint64 kMsPerSecond = 1000;

QVariant big(quint64 value) { return QVariant::fromValue<qulonglong>(value); }
QString fromStd(std::string_view text) { return QString::fromUtf8(text.data(), static_cast<qsizetype>(text.size())); }

QString ecosystemKey(pkg::Ecosystem ecosystem) {
    return ecosystem == pkg::Ecosystem::npm ? QStringLiteral("npm") : ecosystem == pkg::Ecosystem::python ? QStringLiteral("python") : QStringLiteral("editor");
}

} // namespace

// ---- PackageModel ---------------------------------------------------------------------

int PackageModel::rowCount(const QModelIndex& parent) const { return parent.isValid() ? 0 : static_cast<int>(visible_.size()); }

QHash<int, QByteArray> PackageModel::roleNames() const {
    return {{PathRole, "path"}, {NameRole, "packageName"}, {VersionRole, "version"}, {EcosystemRole, "ecosystem"}, {OwnerRole, "owner"},
            {SeverityRole, "severity"}, {VerdictRole, "verdict"}, {RuleRole, "rule"}, {SummaryRole, "summary"}, {SignalsRole, "signalList"},
            {InstallScriptsRole, "installScripts"}, {FilesScannedRole, "filesScanned"}, {SkippedRole, "skipped"}, {PartialRole, "partial"},
            {IocRole, "ioc"}, {IocReferenceRole, "iocReference"}, {FindingIdsRole, "findingIds"}, {ProjectRole, "project"}, {ProjectNoteRole, "note"}};
}

QVariant PackageModel::data(const QModelIndex& index, int role) const {
    if (!index.isValid() || index.row() >= static_cast<int>(visible_.size())) return {};
    const auto& p = packages_[visible_[static_cast<std::size_t>(index.row())]];
    switch (role) {
    case PathRole: return p.path;
    case NameRole: return p.name;
    case VersionRole: return p.version;
    case EcosystemRole: return ecosystemKey(p.ecosystem);
    case OwnerRole: return p.owner;
    case SeverityRole: return fromStd(pkg::severity_name(p.severity));
    case VerdictRole: return p.verdict == pkg::Verdict::known_malicious ? QStringLiteral("known_malicious") : QStringLiteral("needs_review");
    case RuleRole: return p.rule;
    case SummaryRole: return p.summary;
    case SignalsRole: {
        QVariantList list;
        for (const auto& s : p.signalList)
            list.append(QVariantMap{{"rule", s.rule}, {"strength", s.strength}, {"file", s.file}, {"offset", big(s.offset)}, {"excerpt", s.excerpt},
                                    {"detail", s.detail}, {"description", s.description}});
        return list;
    }
    case InstallScriptsRole: return p.installScripts;
    case FilesScannedRole: return big(p.filesScanned);
    case SkippedRole: return big(p.skippedOversized + p.skippedUnreadable + p.skippedCloud + p.skippedLimit);
    case PartialRole: return p.partial;
    case IocRole: return p.iocMatch;
    case IocReferenceRole: return p.iocReference;
    case FindingIdsRole: return p.findingIds;
    case ProjectRole: return p.project;
    case ProjectNoteRole:
        return p.severity < pkg::Severity::medium ? tr("Listed here only. Weak signals do not create a finding.")
             : p.findingIds.isEmpty() ? tr("No file finding was saved for this package.")
                                      : tr("%n finding(s) in the Findings page.", "", static_cast<int>(p.findingIds.size()));
    default: return {};
    }
}

void PackageModel::replace(QList<PackageInfo> packages) {
    packages_ = std::move(packages);
    rebuild();
}

bool PackageModel::matches(const PackageInfo& p) const {
    if (!ecosystem_.isEmpty() && ecosystemKey(p.ecosystem) != ecosystem_) return false;
    if (level_ == QStringLiteral("ioc") && !p.iocMatch) return false;
    if (level_ == QStringLiteral("review") && p.severity < pkg::Severity::medium) return false;
    if (level_ == QStringLiteral("low") && p.severity != pkg::Severity::low) return false;
    if (install_only_ && p.installScripts.isEmpty()) return false;
    return text_.isEmpty() || p.name.contains(text_, Qt::CaseInsensitive) || p.path.contains(text_, Qt::CaseInsensitive) || p.owner.contains(text_, Qt::CaseInsensitive);
}

void PackageModel::rebuild() {
    beginResetModel();
    visible_.clear();
    for (int i = 0; i < packages_.size(); ++i) if (matches(packages_[i])) visible_.push_back(i);
    endResetModel();
    emit summaryChanged();
}

void PackageModel::setFilter(const QString& ecosystem, const QString& level, const QString& text, bool installScriptsOnly) {
    ecosystem_ = ecosystem;
    level_ = level;
    text_ = text.trimmed();
    install_only_ = installScriptsOnly;
    rebuild();
}

// ---- PackageController -----------------------------------------------------------------

PackageController::PackageController(QString database, QObject* parent) : QObject(parent), database_(std::move(database)) {
    status_ = tr("Choose where to look, then select Start. Package files are read as text only; nothing is run, installed or removed, and no registry is contacted.");
    iocs_ = loadPackageIocs();
    showIoc(iocs_);
}

PackageController::~PackageController() {
    cancel_ = true;
    waitForIdle();
}

void PackageController::waitForIdle() {
    if (thread_) thread_->wait();
}

void PackageController::showIoc(const pkg::IocList& list) {
    ioc_ = {{"entries", static_cast<int>(list.entries.size())}, {"asOf", fromStd(list.as_of)}, {"source", fromStd(list.source)},
            {"license", fromStd(list.license)}, {"synthetic", list.synthetic}, {"error", fromStd(list.error)}};
}

void PackageController::setIocList(pkg::IocList list) {
    iocs_ = std::move(list);
    showIoc(iocs_);
    emit resultChanged();
}

QString PackageController::progressText() const {
    if (!busy()) return {};
    return tr("Scanning: %1 folders checked, %2 packages read, %3 flagged").arg(searched_).arg(scanned_).arg(flagged_);
}

QString PackageController::asOf() const {
    return finished_at_.isValid() ? finished_at_.toLocalTime().toString(QStringLiteral("yyyy-MM-dd HH:mm")) : QString();
}

void PackageController::setIncludeNpm(bool value) { if (npm_ != value) { npm_ = value; emit optionsChanged(); } }
void PackageController::setIncludePython(bool value) { if (python_ != value) { python_ = value; emit optionsChanged(); } }
void PackageController::setIncludeEditors(bool value) { if (editors_ != value) { editors_ = value; emit optionsChanged(); } }

bool PackageController::start(const QStringList& requested) {
    if (thread_) return false;
    QStringList roots;
    for (const auto& input : requested) {
        auto root = QDir::cleanPath(QDir::fromNativeSeparators(input.trimmed()));
        if (root.size() == 2 && root[1] == u':') root += u'/';
        if (root.isEmpty() || !QFileInfo(root).isAbsolute() || !QFileInfo(root).isDir()) continue;
        if (!localPathProblem(root).isEmpty()) continue;
        if (!roots.contains(root, Qt::CaseInsensitive)) roots.append(root);
    }
    if (roots.isEmpty()) { status_ = tr("Choose an existing local folder or drive."); emit changed(); return false; }
    if (!npm_ && !python_ && !editors_) { status_ = tr("Choose at least one kind of package to scan."); emit changed(); return false; }
    cancel_ = false;
    searched_ = scanned_ = flagged_ = 0;
    status_ = tr("Scanning packages…");
    PackageScanOptions options;
    options.roots = roots;
    options.npm = npm_; options.python = python_; options.editors = editors_;
    options.iocs = iocs_;
    const auto database = database_;
    auto* worker = QThread::create([this, options, database] {
        auto result = runPackageScan(options, cancel_, [this](quint64 searched, quint64 scanned, quint64 flagged) {
            QMetaObject::invokeMethod(this, [this, searched, scanned, flagged] {
                searched_ = searched; scanned_ = scanned; flagged_ = flagged;
                emit progressChanged();
            }, Qt::QueuedConnection);
        });
        // Findings are saved on this thread, with its own connection, before the page shows them.
        auto saved = persistPackageFindings(database, result);
        QMetaObject::invokeMethod(this, [this, result = std::move(result), saved = std::move(saved)]() mutable {
            adoptResult(std::move(result));
            if (!saved.error.isEmpty()) { status_ += tr(" Findings could not be saved: %1").arg(saved.error); emit changed(); }
            if (!saved.rows.isEmpty()) emit findingsReady(saved.rows);
        }, Qt::QueuedConnection);
    });
    thread_ = worker;
    connect(worker, &QThread::finished, this, [this, worker] { thread_ = nullptr; worker->deleteLater(); emit changed(); emit progressChanged(); });
    emit changed();
    emit progressChanged();
    worker->start(QThread::LowPriority);
    return true;
}

void PackageController::adoptResult(PackageScanResult result) {
    quint64 high = 0, review = 0, low = 0, withFindings = 0;
    for (const auto& p : result.packages) {
        if (p.severity == pkg::Severity::high) ++high;
        else if (p.severity == pkg::Severity::medium) ++review;
        else ++low;
        withFindings += p.findingIds.size();
    }
    coverage_.clear();
    const auto row = [&](const QString& label, quint64 count, const QString& unit, const QString& kind) {
        if (count) coverage_.append(QVariantMap{{"label", label}, {"count", big(count)}, {"unit", unit}, {"kind", kind}});
    };
    row(tr("Folders that could not be searched"), result.unreadableFolders, tr("folders"), QStringLiteral("gap"));
    row(tr("Source files over the size limit, not read"), result.skippedOversized, tr("files"), QStringLiteral("gap"));
    row(tr("Files that could not be read or changed while scanning"), result.skippedUnreadable, tr("files"), QStringLiteral("gap"));
    row(tr("Cloud-only files, not downloaded"), result.skippedCloud, tr("files"), QStringLiteral("gap"));
    row(tr("Files beyond the per-package or total read limits"), result.skippedLimit, tr("files"), QStringLiteral("gap"));
    row(tr("Packages only partly scanned"), result.partialPackages, tr("packages"), QStringLiteral("gap"));
    row(tr("Flagged packages beyond the list limit"), result.notListed, tr("packages"), QStringLiteral("gap"));
    row(tr("Links and junctions not followed"), result.linksSkipped, tr("items"), QStringLiteral("info"));
    row(tr("System and version-control folders not searched (Windows, Recycle Bin, .git…)"), result.excludedFolders, tr("folders"), QStringLiteral("excluded"));
    problems_.clear();
    for (const auto& line : result.problems) problems_.append(line);
    summary_ = {{"scanned", big(result.packagesScanned())}, {"npm", big(result.npmPackages)}, {"python", big(result.pythonPackages)},
                {"editors", big(result.editorExtensions)}, {"projects", big(result.projectsChecked)}, {"flagged", big(static_cast<quint64>(result.packages.size()))},
                {"high", big(high)}, {"review", big(review)}, {"low", big(low)}, {"findings", big(withFindings)},
                {"installScripts", big(result.installScriptPackages)}, {"files", big(result.filesScanned)}, {"bytes", big(result.bytesRead)},
                {"partial", big(result.partialPackages)}, {"gaps", big(result.skippedOversized + result.skippedUnreadable + result.skippedCloud + result.skippedLimit + result.unreadableFolders + result.notListed)},
                {"cancelled", result.cancelled}, {"totalLimitHit", result.totalLimitHit}, {"elapsedMs", result.elapsedMs},
                {"npmOn", result.npm}, {"pythonOn", result.python}, {"editorsOn", result.editors}};
    ioc_ = {{"entries", result.iocEntries}, {"asOf", result.iocAsOf}, {"source", result.iocSource}, {"license", result.iocLicense},
            {"synthetic", result.iocSynthetic}, {"error", result.iocError}};
    const auto flagged = result.packages.size();
    const bool complete = !result.cancelled && !result.unreadableFolders && !result.partialPackages && !result.notListed && !result.totalLimitHit &&
                          !result.skippedOversized && !result.skippedUnreadable;
    const auto seconds = QString::number(static_cast<double>(result.elapsedMs) / static_cast<double>(kMsPerSecond), 'f', 1);
    if (result.cancelled) status_ = tr("Stopped after %1 s. Packages read so far are listed; the rest was not scanned.").arg(seconds);
    else status_ = tr("Finished in %1 s: %2 packages read, %3 flagged for review or listed.").arg(seconds).arg(result.packagesScanned()).arg(flagged);
    const auto notice = tr("%1 packages scanned; %2 need review, %3 match the offline list.").arg(result.packagesScanned()).arg(review).arg(high);
    model_.replace(std::move(result.packages));
    has_result_ = true;
    finished_at_ = QDateTime::currentDateTimeUtc();
    emit resultChanged();
    emit changed();
    // Notification text carries counts only, never paths or package names.
    emit finished(complete, notice);
}

bool PackageController::reveal(const QString& path) {
    if (revealInFileManager(path)) return true;
    status_ = tr("This package is no longer available.");
    emit changed();
    return false;
}

} // namespace zeroday
